#pragma once

#include <filesystem>
#include <future>

#include "AssetManager.h"
#include "Bruno/Content/Packaging/PakFormat.h"

#include <unordered_map>

namespace Bruno
{
    class IPakCompressor;
    class PakReader;
    class RuntimeShaderProvider;
    class Scene;
    class Shader;
    
    class RuntimeAssetManager : public AbstractAssetManager
    {
        BR_RTTI_DECLARATION(RuntimeAssetManager, AbstractAssetManager);
        
    public:
        using AssetLoadedCallback = std::function<void(std::shared_ptr<Asset>)>;
        using AssetDeserializerFn = std::function<std::shared_ptr<Asset>(
            const std::vector<uint8_t>& payload,
            RuntimeAssetManager& manager)>;
        
        // Nota de inicialización recomendada en Player.exe:
        //   1. Construir con pakFilePath = L"" y el IPakCompressor (ej. Lz4PakCompressor).
        //   2. Configurar SetShaderProvider, RegisterDeserializer y SetLoadBatchCallbacks.
        //   3. Llamar MountPak(path, /*autoRegisterShaders=*/true).
        // Si se pasa pakFilePath en el constructor, se monta el .pak con autoRegisterShaders=false
        // para evitar precargar shaders antes de registrar el RuntimeShaderProvider.
        explicit RuntimeAssetManager(
            const std::wstring& pakFilePath = L"",
            std::shared_ptr<IPakCompressor> compressor = nullptr);
        ~RuntimeAssetManager() override = default;
        
        std::shared_ptr<Asset> GetAssetRaw(const AssetHandle& assetHandle) override;
        
        void SetCompressor(std::shared_ptr<IPakCompressor> compressor);
        void SetShaderProvider(std::shared_ptr<RuntimeShaderProvider> provider);
        
        bool MountPak(
            const std::filesystem::path& pakPath,
            bool autoRegisterShaders = true,
            TargetPlatform expectedPlatform = GetHostTargetPlatform());

        [[nodiscard]] bool IsMounted() const noexcept
        {
            return m_isMounted.load(std::memory_order_acquire);
        }
        
        size_t RegisterShadersFromPak();
        void RegisterDeserializer(AssetType type, AssetDeserializerFn fn);
        
        std::shared_ptr<Shader> DeserializeShader(const std::vector<uint8_t>& payloadBytes);
        
        // Puente opcional hacia UploadContext (Reset al abrir batch, Finish(true) al cerrar si hubo subidas)
        void SetLoadBatchCallbacks(
            std::function<void()> onBeginBatch,
            std::function<void(bool hasPendingUploads)> onEndBatch);
        void MarkPendingUpload();
        
        // Utilidades para bootstrap en Player.exe sin hardcodear AssetHandles de escena
        [[nodiscard]] std::vector<AssetHandle> GetAssetsByType(AssetType type) const;
        std::shared_ptr<Scene> LoadFirstScene(std::vector<AssetHandle>* outPipelineShaderHandles = nullptr);
        std::shared_ptr<Scene> LoadSceneFromPak(
            std::string_view virtualPath,
            std::vector<AssetHandle>* outPipelineShaderHandles = nullptr);
        
        void GarbageCollect(size_t maxToFree) override;
        
        void RequestAssetAsync(const AssetHandle& assetHandle, std::function<void(std::shared_ptr<Asset>)> onLoadedCallback) override;
        void UnloadAsset(const AssetHandle& assetHandle) override;
        
    protected:
        ScenePayloadPtr LoadScenePayloadFromStorage(const AssetHandle& handle) override;
        AssetType GetAssetType(const AssetHandle& handle) const override;
        
        void BeginLoadBatch() override;
        void EndLoadBatch() override;
        void OnSceneInstantiated(Scene& scene) override;
		
    private:
        std::shared_ptr<Asset> LoadFromPakArchive(const AssetHandle& assetHandle);
        std::shared_ptr<Asset> LoadAndDeserializeEntry(
            const std::shared_ptr<const PakReader>& reader,
            const PakEntryInfo& entry);
        std::shared_ptr<Asset> CompletePendingLoad(
            const AssetHandle& assetHandle,
            std::shared_ptr<Asset> loadedAsset,
            uint64_t loadEpoch,
            const std::shared_ptr<std::promise<std::shared_ptr<Asset>>>& promise);
        std::shared_ptr<Asset> DeserializePayload(
            AssetType type,
            const std::vector<uint8_t>& payload);
        
        std::filesystem::path m_pakPath;
        std::atomic<bool> m_isMounted{ false };
        uint64_t m_mountEpoch{ 0u }; // Protegido por m_assetMutex; invalida inserciones stale tras remount
        
        std::shared_ptr<IPakCompressor> m_compressor;
        std::shared_ptr<PakReader> m_pakReader;
        std::shared_ptr<RuntimeShaderProvider> m_shaderProvider;
        
        std::unordered_map<AssetType, AssetDeserializerFn> m_deserializers;
        // Cola de callbacks para RequestAssetAsync sobre m_pendingAssets (evita bloquear hilos worker en .get())
        std::unordered_map<AssetHandle, std::vector<AssetLoadedCallback>> m_pendingCallbacks;
        
        std::mutex m_batchMutex;
        uint32_t m_activeBatchDepth{ 0u };
        bool m_hasPendingUploads{ false };
        std::function<void()> m_onBeginBatch;
        std::function<void(bool hasPendingUploads)> m_onEndBatch;
    };
}
