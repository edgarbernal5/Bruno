#include "brpch.h"
#include "RuntimeAssetManager.h"

#include "RuntimeShaderProvider.h"
#include "Bruno/Core/BinaryStream.h"
#include "Bruno/Core/JobSystem.h"
#include "Bruno/Platform/DirectX/Shader.h"
#include "Bruno/Scene/Scene.h"
#include "Packaging/PakBase.h"
#include "Packaging/PakReader.h"
#include "Packaging/ZlibAPI.h"
#include "Serialization/SceneSerialization.h"
#include "Serialization/ShaderSerialization.h"

namespace Bruno
{
    BR_RTTI_DEFINITIONS(RuntimeAssetManager);

    namespace
    {
        constexpr char kExpectedMagic[8] = { 'B', 'R', 'P', 'A', 'K', '\0', '\0', '\0' };
        constexpr uint32_t kSupportedPakVersion = 1;
        
        std::string PathToUtf8Safe(const std::filesystem::path& path)
        {
            try
            {
                const std::u8string u8 = path.u8string();
                return std::string(reinterpret_cast<const char*>(u8.data()), u8.size());
            }
            catch (...)
            {
                return "<invalid-unicode-path>";
            }
        }
    }
        
    RuntimeAssetManager::RuntimeAssetManager(const std::wstring& pakFilePath, std::shared_ptr<IPakCompressor> compressor) : 
        m_pakPath(pakFilePath)
    {
        if (!m_pakPath.empty())
        {
            MountPak(m_pakPath, /*autoRegisterShaders=*/false);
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

            if (m_pakReader)
            {
                if (const PakEntryInfo* entry = m_pakReader->FindEntry(assetHandle))
                {
                    isScene = (entry->Type == AssetType::Scene);
                }
            }
        }

        if (isScene)
        {
            return LoadScene(assetHandle, nullptr);
        }

        return LoadFromPakArchive(assetHandle);
    }

    void RuntimeAssetManager::SetCompressor(std::shared_ptr<IPakCompressor> compressor)
    {
        std::unique_lock<std::shared_mutex> lock(m_assetMutex);
        m_compressor = std::move(compressor);
    }

    void RuntimeAssetManager::SetShaderProvider(std::shared_ptr<RuntimeShaderProvider> provider)
    {
        std::unique_lock<std::shared_mutex> lock(m_assetMutex);
        m_shaderProvider = std::move(provider);
    }

    bool RuntimeAssetManager::MountPak(const std::filesystem::path& pakPath, bool autoRegisterShaders, TargetPlatform expectedPlatform)
    {
        std::shared_ptr<IPakCompressor> compressorCopy;
        {
            std::shared_lock<std::shared_mutex> lock(m_assetMutex);
            compressorCopy = m_compressor;
        }

        // Construir y validar el nuevo PakReader FUERA de m_assetMutex
        auto newReader = std::make_shared<PakReader>(std::move(compressorCopy));
        if (!newReader->Mount(pakPath, expectedPlatform))
        {
            BR_CORE_ERROR("RuntimeAssetManager::MountPak: No se pudo montar '{}'.", PathToUtf8Safe(pakPath));
            return false;
        }

        bool hadPreviousMount = false;
        std::shared_ptr<RuntimeShaderProvider> providerCopy;
        {
            std::unique_lock<std::shared_mutex> lock(m_assetMutex);
            hadPreviousMount = (m_pakReader != nullptr);
            m_pakPath = pakPath;
            m_pakReader = std::move(newReader);
            ++m_mountEpoch;
            m_isMounted.store(true, std::memory_order_release);

            if (hadPreviousMount)
            {
                // Evita servir assets cacheados del .pak anterior si se reutilizan handles
                m_loadedAssets.clear();
            }
            providerCopy = m_shaderProvider;
        }

        if (hadPreviousMount && providerCopy)
        {
            providerCopy->ClearIndex();
        }

        // Lock hoja separado (nunca anidado dentro de m_assetMutex)
        ClearScenePayloadCache();

        if (autoRegisterShaders)
        {
            const size_t registeredCount = RegisterShadersFromPak();
            BR_CORE_INFO(
                "RuntimeAssetManager::MountPak: {} etapa(s) de shader registradas desde '{}'.",
                registeredCount,
                PathToUtf8Safe(pakPath));
        }

        return true;
    }

    size_t RuntimeAssetManager::RegisterShadersFromPak()
    {
        std::shared_ptr<const PakReader> readerCopy;
        std::shared_ptr<RuntimeShaderProvider> providerCopy;
        uint64_t mountEpochCopy = 0u;
        {
            std::shared_lock<std::shared_mutex> lock(m_assetMutex);
            readerCopy = m_pakReader;
            providerCopy = m_shaderProvider;
            mountEpochCopy = m_mountEpoch;
        }

        if (!readerCopy || !readerCopy->IsMounted())
        {
            return 0u;
        }

        if (!providerCopy)
        {
            BR_CORE_WARN(
                "RuntimeAssetManager::RegisterShadersFromPak: RuntimeShaderProvider no configurado; "
                "solo se precargará ShaderLibrary sin índice de recarga por miss.");
        }

        std::vector<PakEntryInfo> shaderEntries;
        readerCopy->CollectEntriesByType(AssetType::Shader, shaderEntries);

        size_t totalProgramsRegistered = 0u;

        for (const PakEntryInfo& entry : shaderEntries)
        {
            std::shared_ptr<Shader> shader;
            {
                std::shared_lock<std::shared_mutex> readLock(m_assetMutex);
                if (auto it = m_loadedAssets.find(entry.Handle); it != m_loadedAssets.end())
                {
                    shader = std::dynamic_pointer_cast<Shader>(it->second);
                }
            }

            // I/O y deserialización fuera de m_assetMutex (sin abrir LoadBatchScope GPU)
            if (!shader)
            {
                std::vector<uint8_t> payload;
                if (!readerCopy->ReadEntryPayload(entry, payload))
                {
                    BR_CORE_ERROR("RuntimeAssetManager::RegisterShadersFromPak: Falló lectura SHD1 (handle {}).", static_cast<uint64_t>(entry.Handle));
                    continue;
                }

                shader = DeserializeShader(payload);
                if (!shader)
                {
                    continue;
                }

                shader->SetHandle(entry.Handle);

                std::unique_lock<std::shared_mutex> writeLock(m_assetMutex);
                if (m_mountEpoch == mountEpochCopy)
                {
                    auto [it, inserted] = m_loadedAssets.try_emplace(entry.Handle, shader);
                    if (!inserted)
                    {
                        shader = std::dynamic_pointer_cast<Shader>(it->second);
                    }
                }
            }

            if (!shader)
            {
                continue;
            }

            // Registro en RuntimeShaderProvider / ShaderLibrary siempre FUERA de m_assetMutex
            if (providerCopy)
            {
                totalProgramsRegistered += providerCopy->RegisterShaderAsset(entry.Handle, shader, true);
            }
            else
            {
                RuntimeShaderProvider tempProvider(*this);
                totalProgramsRegistered += tempProvider.RegisterShaderAsset(entry.Handle, shader, true);
            }
        }

        return totalProgramsRegistered;
    }

    void RuntimeAssetManager::RegisterDeserializer(AssetType type, AssetDeserializerFn fn)
    {
        std::unique_lock<std::shared_mutex> lock(m_assetMutex);
        m_deserializers[type] = std::move(fn);
    }

    std::shared_ptr<Shader> RuntimeAssetManager::DeserializeShader(const std::vector<uint8_t>& payloadBytes)
    {
        ShaderPayloadReadView parsedView{};
        if (!ParseShaderPayloadView(payloadBytes, parsedView))
        {
            BR_CORE_ERROR("RuntimeAssetManager::DeserializeShader: Payload SHD1 v2 inválido.");
            return nullptr;
        }

        auto shader = std::make_shared<Shader>(std::string(parsedView.Name));
        for (auto& progView : parsedView.Programs)
        {
            if (progView.Bytecode.empty())
            {
                BR_CORE_ERROR(
                    "RuntimeAssetManager::DeserializeShader: Bytecode vacío en shader '{}' (stage {}).",
                    shader->GetName(),
                    static_cast<uint32_t>(progView.Stage));
                return nullptr;
            }

            std::vector<uint8_t> bytecode(progView.Bytecode.begin(), progView.Bytecode.end());
            auto program = std::make_shared<ShaderProgram>(
                progView.Stage,
                std::move(bytecode),
                std::string(progView.EntryPoint),
                std::wstring(progView.Profile),
                std::wstring(progView.SourcePath),
                progView.CompileHash);

            shader->SetProgram(progView.Stage, std::move(program));
        }

        return shader;
    }

    void RuntimeAssetManager::SetLoadBatchCallbacks(std::function<void()> onBeginBatch, std::function<void(bool hasPendingUploads)> onEndBatch)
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
        std::shared_ptr<const PakReader> readerCopy;
        {
            std::shared_lock<std::shared_mutex> lock(m_assetMutex);
            readerCopy = m_pakReader;
        }

        std::vector<AssetHandle> result;
        if (!readerCopy || !readerCopy->IsMounted())
        {
            return result;
        }

        std::vector<PakEntryInfo> entries;
        readerCopy->CollectEntriesByType(type, entries);
        result.reserve(entries.size());

        for (const PakEntryInfo& entry : entries)
        {
            result.push_back(entry.Handle);
        }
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

    std::shared_ptr<Scene> RuntimeAssetManager::LoadSceneFromPak(std::string_view virtualPath,
        std::vector<AssetHandle>* outPipelineShaderHandles)
    {
        std::shared_ptr<const PakReader> readerCopy;
        {
            std::shared_lock<std::shared_mutex> lock(m_assetMutex);
            readerCopy = m_pakReader;
        }

        if (!readerCopy || !readerCopy->IsMounted())
        {
            BR_CORE_WARN("RuntimeAssetManager::LoadSceneFromPak: No hay ningún .pak montado.");
            return nullptr;
        }

        const PakEntryInfo* entry = readerCopy->FindEntryByPath(virtualPath);
        if (!entry)
        {
            BR_CORE_WARN("RuntimeAssetManager::LoadSceneFromPak: Escena '{}' no encontrada.", virtualPath);
            return nullptr;
        }

        if (entry->Type != AssetType::Scene)
        {
            BR_CORE_WARN(
                "RuntimeAssetManager::LoadSceneFromPak: '{}' no es AssetType::Scene (handle {}).",
                virtualPath,
                static_cast<uint64_t>(entry->Handle));
            return nullptr;
        }

        return LoadScene(entry->Handle, outPipelineShaderHandles);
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
		 if (assetHandle == 0)
        {
            if (onLoadedCallback)
            {
                onLoadedCallback(nullptr);
            }
            return;
        }

        bool hasImmediateResult = false;
        std::shared_ptr<Asset> immediateResult;
        bool isScene = false;
        bool shouldDispatchJob = false;

        std::shared_ptr<const PakReader> readerCopy;
        PakEntryInfo entryCopy{};
        uint64_t loadEpoch = 0u;
        std::shared_ptr<std::promise<std::shared_ptr<Asset>>> promise;

        {
            std::unique_lock<std::shared_mutex> lock(m_assetMutex);

            if (auto memIt = m_memoryAssets.find(assetHandle); memIt != m_memoryAssets.end())
            {
                immediateResult = memIt->second;
                hasImmediateResult = true;
            }
            else if (auto loadedIt = m_loadedAssets.find(assetHandle); loadedIt != m_loadedAssets.end())
            {
                immediateResult = loadedIt->second;
                hasImmediateResult = true;
            }
            else
            {
                readerCopy = m_pakReader;
                const PakEntryInfo* entry = readerCopy ? readerCopy->FindEntry(assetHandle) : nullptr;
                if (!entry)
                {
                    hasImmediateResult = true;
                }
                else if (entry->Type == AssetType::Scene)
                {
                    // Scene nunca se comparte en m_pendingAssets: cada solicitud instancia su propio registry
                    isScene = true;
                }
                else if (m_pendingAssets.find(assetHandle) != m_pendingAssets.end())
                {
                    if (onLoadedCallback)
                    {
                        m_pendingCallbacks[assetHandle].push_back(std::move(onLoadedCallback));
                    }
                    return;
                }
                else
                {
                    entryCopy = *entry;
                    loadEpoch = m_mountEpoch;
                    promise = std::make_shared<std::promise<std::shared_ptr<Asset>>>();
                    m_pendingAssets[assetHandle] = promise->get_future().share();
                    if (onLoadedCallback)
                    {
                        m_pendingCallbacks[assetHandle].push_back(std::move(onLoadedCallback));
                    }
                    shouldDispatchJob = true;
                }
            }
        }

        // Callbacks siempre fuera de m_assetMutex
        if (hasImmediateResult)
        {
            if (onLoadedCallback)
            {
                onLoadedCallback(std::move(immediateResult));
            }
            return;
        }

        if (isScene)
        {
            JobSystem::Get().Execute([this, assetHandle, cb = std::move(onLoadedCallback)]() mutable
            {
                std::shared_ptr<Scene> scene = LoadScene(assetHandle, nullptr);
                if (cb)
                {
                    cb(std::move(scene));
                }
            }, nullptr, JobPriority::Low);
            return;
        }

        if (shouldDispatchJob)
        {
            JobSystem::Get().Execute(
                [this, assetHandle, readerCopy = std::move(readerCopy), entryCopy = std::move(entryCopy),
                 loadEpoch, p = std::move(promise)]() mutable
                {
                    std::shared_ptr<Asset> loaded = LoadAndDeserializeEntry(readerCopy, entryCopy);
                    (void)CompletePendingLoad(assetHandle, std::move(loaded), loadEpoch, p);
                },
                nullptr,
                JobPriority::Low);
        }
    }

    void RuntimeAssetManager::UnloadAsset(const AssetHandle& assetHandle)
    {
        std::unique_lock<std::shared_mutex> lock(m_assetMutex);
        m_loadedAssets.erase(assetHandle);
    }

    ScenePayloadPtr RuntimeAssetManager::LoadScenePayloadFromStorage(const AssetHandle& handle)
    {
        std::shared_ptr<const PakReader> readerCopy;
        {
            std::shared_lock<std::shared_mutex> lock(m_assetMutex);
            readerCopy = m_pakReader;
        }

        if (!readerCopy || !readerCopy->IsMounted())
        {
            BR_CORE_WARN("RuntimeAssetManager::LoadScenePayloadFromStorage: No hay .pak montado.");
            return nullptr;
        }

        const PakEntryInfo* entry = readerCopy->FindEntry(handle);
        if (!entry)
        {
            BR_CORE_WARN(
                "RuntimeAssetManager::LoadScenePayloadFromStorage: Escena {} no encontrada en .pak.",
                static_cast<uint64_t>(handle));
            return nullptr;
        }

        if (entry->Type != AssetType::Scene)
        {
            BR_CORE_WARN(
                "RuntimeAssetManager::LoadScenePayloadFromStorage: Handle {} no es AssetType::Scene (tipo {}).",
                static_cast<uint64_t>(handle),
                static_cast<uint32_t>(entry->Type));
            return nullptr;
        }

        auto bytes = std::make_shared<ScenePayload>();
        if (!readerCopy->ReadEntryPayload(*entry, *bytes) || bytes->empty())
        {
            return nullptr;
        }

        BinaryReader reader(*bytes);
        if (!reader.ValidateHeader(kScenePayloadMagic, kScenePayloadVersion))
        {
            BR_CORE_ERROR(
                "RuntimeAssetManager: Payload SCN1 inválido o versión incompatible en escena {}.",
                static_cast<uint64_t>(handle));
            return nullptr;
        }

        return bytes;
    }

    AssetType RuntimeAssetManager::GetAssetType(const AssetHandle& handle) const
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

    std::shared_ptr<Asset> RuntimeAssetManager::LoadFromPakArchive(const AssetHandle& assetHandle)
    {
        bool isScene = false;
        std::shared_future<std::shared_ptr<Asset>> waitFuture;
        std::shared_ptr<const PakReader> readerCopy;
        PakEntryInfo entryCopy{};
        uint64_t loadEpoch = 0u;
        std::shared_ptr<std::promise<std::shared_ptr<Asset>>> promise;

        {
            std::unique_lock<std::shared_mutex> lock(m_assetMutex);

            if (auto memIt = m_memoryAssets.find(assetHandle); memIt != m_memoryAssets.end())
            {
                return memIt->second;
            }

            if (auto loadedIt = m_loadedAssets.find(assetHandle); loadedIt != m_loadedAssets.end())
            {
                return loadedIt->second;
            }

            readerCopy = m_pakReader;
            const PakEntryInfo* entry = readerCopy ? readerCopy->FindEntry(assetHandle) : nullptr;
            if (!entry)
            {
                return nullptr;
            }

            if (entry->Type == AssetType::Scene)
            {
                isScene = true;
            }
            else if (auto pendingIt = m_pendingAssets.find(assetHandle); pendingIt != m_pendingAssets.end())
            {
                waitFuture = pendingIt->second;
            }
            else
            {
                entryCopy = *entry;
                loadEpoch = m_mountEpoch;
                promise = std::make_shared<std::promise<std::shared_ptr<Asset>>>();
                m_pendingAssets[assetHandle] = promise->get_future().share();
            }
        }

        if (isScene)
        {
            return LoadScene(assetHandle, nullptr);
        }

        if (waitFuture.valid())
        {
            return waitFuture.get();
        }

        std::shared_ptr<Asset> loaded = LoadAndDeserializeEntry(readerCopy, entryCopy);
        return CompletePendingLoad(assetHandle, std::move(loaded), loadEpoch, promise);
    }

    std::shared_ptr<Asset> RuntimeAssetManager::LoadAndDeserializeEntry(const std::shared_ptr<const PakReader>& reader, const PakEntryInfo& entry)
    {
        if (!reader)
        {
            return nullptr;
        }

        try
        {
            std::vector<uint8_t> payloadBytes;
            if (!reader->ReadEntryPayload(entry, payloadBytes))
            {
                return nullptr;
            }

            struct LoadBatchScope
            {
                RuntimeAssetManager& Manager;
                explicit LoadBatchScope(RuntimeAssetManager& mgr) : Manager(mgr) { Manager.BeginLoadBatch(); }
                ~LoadBatchScope() { Manager.EndLoadBatch(); }
            };

            std::shared_ptr<Asset> asset;
            {
                LoadBatchScope batch(*this);
                asset = DeserializePayload(entry.Type, payloadBytes);
            }

            if (asset)
            {
                asset->SetHandle(entry.Handle);
            }
            return asset;
        }
        catch (const std::exception& e)
        {
            BR_CORE_ERROR(
                "RuntimeAssetManager: Excepción cargando AssetHandle {}: {}",
                static_cast<uint64_t>(entry.Handle),
                e.what());
            return nullptr;
        }
        catch (...)
        {
            BR_CORE_ERROR(
                "RuntimeAssetManager: Excepción desconocida cargando AssetHandle {}.",
                static_cast<uint64_t>(entry.Handle));
            return nullptr;
        }
    }

    std::shared_ptr<Asset> RuntimeAssetManager::CompletePendingLoad(const AssetHandle& assetHandle, std::shared_ptr<Asset> loadedAsset, uint64_t loadEpoch, const std::shared_ptr<std::promise<std::shared_ptr<Asset>>>& promise)
    {
        std::shared_ptr<Asset> finalAsset = std::move(loadedAsset);
        std::vector<AssetLoadedCallback> callbacks;

        {
            std::unique_lock<std::shared_mutex> writeLock(m_assetMutex);
            if (finalAsset && m_mountEpoch == loadEpoch)
            {
                auto [it, inserted] = m_loadedAssets.try_emplace(assetHandle, finalAsset);
                finalAsset = it->second;
            }

            m_pendingAssets.erase(assetHandle);

            if (auto cbIt = m_pendingCallbacks.find(assetHandle); cbIt != m_pendingCallbacks.end())
            {
                callbacks = std::move(cbIt->second);
                m_pendingCallbacks.erase(cbIt);
            }
        }

        // Desbloquear waiters y disparar callbacks siempre FUERA de m_assetMutex
        promise->set_value(finalAsset);
        for (const auto& cb : callbacks)
        {
            if (cb)
            {
                cb(finalAsset);
            }
        }

        return finalAsset;
    }

    std::shared_ptr<Asset> RuntimeAssetManager::DeserializePayload(AssetType type, const std::vector<uint8_t>& payload)
    {
        AssetDeserializerFn fn;
        {
            std::shared_lock<std::shared_mutex> lock(m_assetMutex);
            if (auto it = m_deserializers.find(type); it != m_deserializers.end() && it->second)
            {
                fn = it->second;
            }
        }

        if (fn)
        {
            return fn(payload, *this);
        }

        if (type == AssetType::Shader)
        {
            return DeserializeShader(payload);
        }

        return nullptr;
    }
}
