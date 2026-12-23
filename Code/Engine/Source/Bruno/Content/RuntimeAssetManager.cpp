#include "brpch.h"
#include "RuntimeAssetManager.h"

#include "Bruno/Core/BinaryStream.h"
#include "Bruno/Core/JobSystem.h"
#include "Bruno/Scene/Scene.h"
#include "Packaging/PakBase.h"
#include "Packaging/ZlibAPI.h"
#include "Serialization/SceneSerialization.h"

namespace Bruno
{
    BR_RTTI_DEFINITIONS(RuntimeAssetManager)

    namespace
    {
        constexpr char kExpectedMagic[8] = { 'B', 'R', 'P', 'A', 'K', '\0', '\0', '\0' };
        constexpr uint32_t kSupportedPakVersion = 1;
    }
    
    RuntimeAssetManager::RuntimeAssetManager(const std::wstring& pakFilePath) : 
        m_pakPath(pakFilePath)
    {
        if (!m_pakPath.empty())
        {
            MountPak(m_pakPath);
        }
    }

    std::shared_ptr<Asset> RuntimeAssetManager::GetAssetRaw(const AssetHandle& assetHandle)
    {
        if (assetHandle == 0)
        {
            return nullptr;
        }

        bool isScene = false;
        {
            std::shared_lock<std::shared_mutex> lock(m_assetMutex);

            if (auto memIt = m_memoryAssets.find(assetHandle); memIt != m_memoryAssets.end())
            {
                return memIt->second;
            }

            if (auto loadedIt = m_loadedAssets.find(assetHandle); loadedIt != m_loadedAssets.end())
            {
                return loadedIt->second;
            }

            if (auto entryIt = m_pakEntries.find(assetHandle); entryIt != m_pakEntries.end())
            {
                isScene = (static_cast<AssetType>(entryIt->second.AssetTypeId) == AssetType::Scene);
            }
        }

        if (isScene)
        {
            return LoadScene(assetHandle, nullptr);
        }

        return LoadFromPakArchive(assetHandle);
    }

    bool RuntimeAssetManager::MountPak(const std::filesystem::path& pakPath)
    {
        // std::ios::ate es obligatorio para que tellg() devuelva el tamaño real del archivo
		std::ifstream file(pakPath, std::ios::binary | std::ios::ate);
		if (!file.is_open())
		{
			BR_CORE_ERROR("RuntimeAssetManager::MountPak: No se pudo abrir '{}'.", pakPath.string());
			return false;
		}

		const std::streampos endPos = file.tellg();
		if (endPos < static_cast<std::streampos>(sizeof(PakHeader)))
		{
			return false;
		}

		const uint64_t fileSize = static_cast<uint64_t>(endPos);

		file.seekg(0, std::ios::beg);
		PakHeader header{};
		if (!file.read(reinterpret_cast<char*>(&header), sizeof(PakHeader)))
		{
			return false;
		}

		if (std::memcmp(header.Magic, kExpectedMagic, sizeof(kExpectedMagic)) != 0 ||
			header.Version != kSupportedPakVersion)
		{
			return false;
		}

		if (header.EntryCount > fileSize / sizeof(PakEntry))
		{
			return false;
		}

		const uint64_t expectedTableBytes = header.EntryCount * sizeof(PakEntry);
		if (header.EntryTableSizeBytes != expectedTableBytes ||
			header.EntryTableOffset > fileSize ||
			expectedTableBytes > fileSize - header.EntryTableOffset)
		{
			return false;
		}

		std::vector<PakEntry> entries(static_cast<size_t>(header.EntryCount));
		if (header.EntryCount > 0)
		{
			file.seekg(static_cast<std::streamoff>(header.EntryTableOffset), std::ios::beg);
			if (!file.read(
				reinterpret_cast<char*>(entries.data()),
				static_cast<std::streamsize>(expectedTableBytes)))
			{
				return false;
			}
		}

		std::unordered_map<AssetHandle, PakEntry> newEntries;
		newEntries.reserve(entries.size());

		for (const auto& entry : entries)
		{
			if (entry.Offset > fileSize || entry.CompressedSize > fileSize - entry.Offset)
			{
				return false;
			}
			newEntries[entry.Handle] = entry;
		}

		{
			std::unique_lock<std::shared_mutex> lock(m_assetMutex);
			m_pakPath = pakPath;
			m_pakEntries = std::move(newEntries);
			m_isMounted = true;
		}

		// Evita servir snapshots SCN1 de un .pak montado anteriormente
		ClearScenePayloadCache();
		return true;
    }

    void RuntimeAssetManager::RegisterDeserializer(AssetType type, AssetDeserializerFn fn)
    {
        std::unique_lock<std::shared_mutex> lock(m_assetMutex);
        m_deserializers[type] = std::move(fn);
    }

    void RuntimeAssetManager::SetLoadBatchCallbacks(std::function<void()> onBeginBatch,
        std::function<void(bool hasPendingUploads)> onEndBatch)
    {
        std::scoped_lock lock(m_batchMutex);
        m_onBeginBatch = std::move(onBeginBatch);
        m_onEndBatch = std::move(onEndBatch);
    }

    void RuntimeAssetManager::MarkPendingUpload()
    {
        std::scoped_lock lock(m_batchMutex);
        m_hasPendingUploads = true;
    }

    std::vector<AssetHandle> RuntimeAssetManager::GetAssetsByType(AssetType type) const
    {
        std::vector<AssetHandle> result;
        {
            std::shared_lock<std::shared_mutex> lock(m_assetMutex);
            for (const auto& [handle, entry] : m_pakEntries)
            {
                if (static_cast<AssetType>(entry.AssetTypeId) == type)
                {
                    result.push_back(handle);
                }
            }
        }

        std::sort(result.begin(), result.end(),
            [](AssetHandle a, AssetHandle b)
            {
                return static_cast<uint64_t>(a) < static_cast<uint64_t>(b);
            });
        return result;
    }

    std::shared_ptr<Scene> RuntimeAssetManager::LoadFirstScene(std::vector<AssetHandle>* outPipelineShaderHandles)
    {
        const std::vector<AssetHandle> scenes = GetAssetsByType(AssetType::Scene);
        if (scenes.empty())
        {
            BR_CORE_WARN("RuntimeAssetManager::LoadFirstScene: El .pak no contiene ningún AssetType::Scene.");
            return nullptr;
        }

        return LoadScene(scenes.front(), outPipelineShaderHandles);
    }

    void RuntimeAssetManager::GarbageCollect(size_t maxToFree)
    {
        std::unique_lock<std::shared_mutex> lock(m_assetMutex);
        size_t freed = 0;

        for (auto it = m_loadedAssets.begin(); it != m_loadedAssets.end(); )
        {
            if (it->second.use_count() == 1)
            {
                it = m_loadedAssets.erase(it);
                if (++freed >= maxToFree)
                {
                    break;
                }
            }
            else
            {
                ++it;
            }
        }
    }

    void RuntimeAssetManager::RequestAssetAsync(const AssetHandle& assetHandle, std::function<void(std::shared_ptr<Asset>)> onLoadedCallback)
    {
		std::shared_future<std::shared_ptr<Asset>> futureAsset;

        {
            std::unique_lock<std::shared_mutex> lock(m_assetMutex);

            auto memIt = m_memoryAssets.find(assetHandle);
            if (memIt != m_memoryAssets.end())
            {
                if (onLoadedCallback)
                {
                    onLoadedCallback(memIt->second);
                }
                return;
            }

            auto loadedIt = m_loadedAssets.find(assetHandle);
            if (loadedIt != m_loadedAssets.end())
            {
                if (onLoadedCallback)
                {
                    onLoadedCallback(loadedIt->second);
                }
                return;
            }

            auto pendingIt = m_pendingAssets.find(assetHandle);
            if (pendingIt != m_pendingAssets.end())
            {
                futureAsset = pendingIt->second;
            }
            else
            {
                if (m_pakEntries.find(assetHandle) == m_pakEntries.end())
                {
                    if (onLoadedCallback)
                    {
                        onLoadedCallback(nullptr);
                    }
                    return;
                }

                auto promise = std::make_shared<std::promise<std::shared_ptr<Asset>>>();
                futureAsset = promise->get_future().share();
                
                m_pendingAssets[assetHandle] = futureAsset;

                JobSystem::Get().Execute([this, assetHandle, p = std::move(promise)]() mutable
                {
                    std::shared_ptr<Asset> loaded = LoadFromPakArchive(assetHandle);
                    {
                        std::unique_lock<std::shared_mutex> writeLock(m_assetMutex);
                        m_pendingAssets.erase(assetHandle);
                    }
                    p->set_value(loaded);
                }, nullptr, JobPriority::Low);
            }
        }

        if (onLoadedCallback)
        {
            JobSystem::Get().Execute([futureAsset, onLoadedCallback]()
            {
                onLoadedCallback(futureAsset.get());
            }, nullptr, JobPriority::Low);
        }
    }

    void RuntimeAssetManager::UnloadAsset(const AssetHandle& assetHandle)
    {
        std::unique_lock<std::shared_mutex> lock(m_assetMutex);
        m_loadedAssets.erase(assetHandle);
    }

    ScenePayloadPtr RuntimeAssetManager::LoadScenePayloadFromStorage(AssetHandle handle)
    {
        return nullptr;
        /*if (!m_pakReader)
        {
            return nullptr;
        }

        const PakEntryInfo* entry = m_pakReader->FindEntry(handle);
        if (!entry || entry->Type != AssetType::Scene)
        {
            BT_CORE_WARN(
                "RuntimeAssetManager::LoadScenePayloadFromStorage: Escena {} no encontrada en .pak.",
                static_cast<uint64_t>(handle));
            return nullptr;
        }

        auto bytes = std::make_shared<ScenePayload>();
        if (!m_pakReader->ReadEntryPayload(*entry, *bytes) || bytes->empty())
        {
            return nullptr;
        }

        BinaryReader reader(*bytes);
        if (!reader.ValidateHeader(kScenePayloadMagic, kScenePayloadVersion))
        {
            BT_CORE_ERROR(
                "RuntimeAssetManager: Payload SCN1 inválido o versión incompatible en escena {}.",
                static_cast<uint64_t>(handle));
            return nullptr;
        }

        return bytes;*/
    }

    AssetType RuntimeAssetManager::GetAssetType(AssetHandle handle) const
    {
        return AbstractAssetManager::GetAssetType(handle);
    }

    void RuntimeAssetManager::BeginLoadBatch()
    {
        std::function<void()> beginCallback;
        {
            std::scoped_lock lock(m_batchMutex);
            if (m_activeBatchDepth == 0)
            {
                m_hasPendingUploads = false;
                beginCallback = m_onBeginBatch;
            }
            ++m_activeBatchDepth;
        }

        if (beginCallback)
        {
            beginCallback();
        }
    }

    void RuntimeAssetManager::EndLoadBatch()
    {
        std::function<void(bool)> endCallback;
        bool hadPendingUploads = false;
        {
            std::scoped_lock lock(m_batchMutex);
            if (m_activeBatchDepth == 0)
            {
                return;
            }

            --m_activeBatchDepth;
            if (m_activeBatchDepth == 0)
            {
                hadPendingUploads = m_hasPendingUploads;
                m_hasPendingUploads = false;
                endCallback = m_onEndBatch;
            }
        }

        if (endCallback)
        {
            endCallback(hadPendingUploads);
        }
    }

    void RuntimeAssetManager::OnSceneInstantiated(Scene& scene)
    {
        scene.UpdateTransforms();
        //scene.PrepareRenderData(this); //TODO
    }

    bool RuntimeAssetManager::ReadEntryPayload(const std::filesystem::path& pakPath, const PakEntry& entry,
        std::vector<uint8_t>& outPayload) const
    {
        outPayload.clear();

        // Stream local por llamada: lecturas concurrentes seguras desde JobSystem
        std::ifstream stream(pakPath, std::ios::binary);
        if (!stream.is_open())
        {
            return false;
        }

        std::vector<uint8_t> diskBytes(static_cast<size_t>(entry.CompressedSize));
        if (entry.CompressedSize > 0)
        {
            stream.seekg(static_cast<std::streamoff>(entry.Offset), std::ios::beg);
            if (!stream.read(
                reinterpret_cast<char*>(diskBytes.data()),
                static_cast<std::streamsize>(entry.CompressedSize)))
            {
                return false;
            }
        }

        if (entry.Compression == PakCompressionType::Zlib)
        {
            if (entry.UncompressedSize == 0 && entry.CompressedSize == 0)
            {
                return entry.ChecksumCRC32 == 0;
            }

            if (!DecompressZlib(
                diskBytes.data(),
                diskBytes.size(),
                outPayload,
                static_cast<size_t>(entry.UncompressedSize)))
            {
                outPayload.clear();
                return false;
            }
        }
        else if (entry.Compression == PakCompressionType::None)
        {
            outPayload = std::move(diskBytes);
        }
        else
        {
            return false;
        }

        if (entry.ChecksumCRC32 != 0)
        {
            const uint32_t actualCrc = ComputeCRC32(outPayload.data(), outPayload.size());
            if (actualCrc != entry.ChecksumCRC32)
            {
                BR_CORE_ERROR("RuntimeAssetManager: CRC32 inválido para AssetHandle {}.",
                    static_cast<uint64_t>(entry.Handle));
                outPayload.clear();
                return false;
            }
        }

        return true;
    }

    std::shared_ptr<Asset> RuntimeAssetManager::LoadFromPakArchive(const AssetHandle& assetHandle)
    {
        PakEntry entry{};
        std::filesystem::path pakPath;
        {
            std::shared_lock<std::shared_mutex> lock(m_assetMutex);
            auto it = m_pakEntries.find(assetHandle);
            if (it == m_pakEntries.end())
            {
                return nullptr;
            }
            entry = it->second;
            pakPath = m_pakPath;
        }

        // Defensa en profundidad: Scene nunca se instancia ni cachea en m_loadedAssets
        if (static_cast<AssetType>(entry.AssetTypeId) == AssetType::Scene)
        {
            return LoadScene(assetHandle, nullptr);
        }

        std::vector<uint8_t> payloadBytes;
        if (!ReadEntryPayload(pakPath, entry, payloadBytes))
        {
            return nullptr;
        }

        struct LoadBatchScope
        {
            RuntimeAssetManager& Manager;
            explicit LoadBatchScope(RuntimeAssetManager& mgr) : Manager(mgr) { Manager.BeginLoadBatch(); }
            ~LoadBatchScope() { Manager.EndLoadBatch(); }
        };

        std::shared_ptr<Asset> asset = nullptr;
        {
            LoadBatchScope batch(*this);
            asset = DeserializePayload(static_cast<AssetType>(entry.AssetTypeId), payloadBytes);
        }

        if (!asset)
        {
            return nullptr;
        }

        asset->SetHandle(assetHandle);

        std::unique_lock<std::shared_mutex> writeLock(m_assetMutex);
        auto [it, inserted] = m_loadedAssets.try_emplace(assetHandle, std::move(asset));
        return it->second;
    }

    std::shared_ptr<Asset> RuntimeAssetManager::DeserializePayload(AssetType type, const std::vector<uint8_t>& payload)
    {
        AssetDeserializerFn fn;
        {
            std::shared_lock<std::shared_mutex> lock(m_assetMutex);
            auto it = m_deserializers.find(type);
            if (it == m_deserializers.end() || !it->second)
            {
                return nullptr;
            }
            fn = it->second;
        }

        // Ejecutar el deserializador fuera del lock porque puede invocar GetAsset<T> recursivamente
        return fn(payload, *this);
    }
}
