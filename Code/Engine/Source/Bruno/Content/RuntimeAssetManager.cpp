#include "brpch.h"
#include "RuntimeAssetManager.h"

#include "Bruno/Core/JobSystem.h"
#include "Packaging/PakBase.h"
#include "Packaging/ZlibAPI.h"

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
        MountPak(m_pakPath);
    }

    /*void RuntimeAssetManager::AddMemoryOnlyAssetRaw(std::shared_ptr<Asset> asset)
    {
        if (!asset)
        {
            return;
        }
        
        std::unique_lock<std::shared_mutex> lock(m_assetMutex);
        AssetHandle handle = asset->GetHandle();
        m_memoryAssets[handle] = asset;
    }*/

    std::shared_ptr<Asset> RuntimeAssetManager::GetAssetRaw(const AssetHandle& assetHandle)
    {
        {
            std::shared_lock<std::shared_mutex> lock(m_assetMutex);

            auto memIt = m_memoryAssets.find(assetHandle);
            if (memIt != m_memoryAssets.end())
            {
                return memIt->second;
            }

            auto loadedIt = m_loadedAssets.find(assetHandle);
            if (loadedIt != m_loadedAssets.end())
            {
                return loadedIt->second;
            }
        }

        return LoadFromPakArchive(assetHandle);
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

    bool RuntimeAssetManager::MountPak(const std::filesystem::path& pakPath)
    {
        std::ifstream file(pakPath, std::ios::binary);
        if (!file.is_open())
        {
            return false;
        }

        const uint64_t fileSize = static_cast<uint64_t>(file.tellg());
        if (fileSize < sizeof(PakHeader))
        {
            return false;
        }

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

        const uint64_t expectedTableBytes = header.EntryCount * sizeof(PakEntry);
        if (header.EntryTableSizeBytes != expectedTableBytes ||
            header.EntryTableOffset + expectedTableBytes > fileSize)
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

        std::unique_lock<std::shared_mutex> lock(m_assetMutex);
        m_pakEntries.clear();
        m_pakEntries.reserve(entries.size());

        for (const auto& entry : entries)
        {
            if (entry.Offset + entry.CompressedSize > fileSize)
            {
                m_pakEntries.clear();
                return false;
            }
            m_pakEntries[entry.Handle] = entry;
        }

        return true;
    }

    std::shared_ptr<Asset> RuntimeAssetManager::LoadFromPakArchive(const AssetHandle& assetHandle)
    {
        PakEntry entry{};
        {
            std::shared_lock<std::shared_mutex> lock(m_assetMutex);
            auto it = m_pakEntries.find(assetHandle);
            if (it == m_pakEntries.end())
            {
                return nullptr;
            }
            entry = it->second;
        }

        std::ifstream stream(m_pakPath, std::ios::binary);
        if (!stream.is_open())
        {
            return nullptr;
        }

        std::vector<uint8_t> diskBytes(static_cast<size_t>(entry.CompressedSize));
        if (entry.CompressedSize > 0)
        {
            stream.seekg(static_cast<std::streamoff>(entry.Offset), std::ios::beg);
            if (!stream.read(
                reinterpret_cast<char*>(diskBytes.data()),
                static_cast<std::streamsize>(entry.CompressedSize)))
            {
                return nullptr;
            }
        }

        std::vector<uint8_t> payloadBytes;
        if (entry.Compression == PakCompressionType::Zlib)
        {
            if (!DecompressZlib(
                diskBytes.data(),
                diskBytes.size(),
                payloadBytes,
                static_cast<size_t>(entry.UncompressedSize)))
            {
                return nullptr;
            }
        }
        else if (entry.Compression == PakCompressionType::None)
        {
            payloadBytes = std::move(diskBytes);
        }
        else
        {
            return nullptr;
        }

        // Validación de integridad sobre los bytes descomprimidos/crudos del asset
        if (entry.ChecksumCRC32 != 0)
        {
            const uint32_t actualCrc = ComputeCRC32(payloadBytes.data(), payloadBytes.size());
            if (actualCrc != entry.ChecksumCRC32)
            {
                return nullptr;
            }
        }

        std::shared_ptr<Asset> asset = DeserializePayload(static_cast<AssetType>(entry.AssetTypeId), payloadBytes);
        if (!asset)
        {
            return nullptr;
        }

        std::unique_lock<std::shared_mutex> writeLock(m_assetMutex);
        auto existingIt = m_loadedAssets.find(assetHandle);
        if (existingIt != m_loadedAssets.end())
        {
            return existingIt->second;
        }

        m_loadedAssets[assetHandle] = asset;
        return asset;
    }

    std::shared_ptr<Asset> RuntimeAssetManager::DeserializePayload(AssetType type, const std::vector<uint8_t>& payload)
    {
        auto it = m_deserializers.find(type);
        if (it == m_deserializers.end() || !it->second)
        {
            return nullptr;
        }
        return it->second(payload, *this);
    }
}
