#pragma once

#include <future>

#include "AssetManager.h"
#include "Bruno/Content/Packaging/EnumTypes.h"

#include <unordered_map>

namespace Bruno
{
    class RuntimeAssetManager : public AbstractAssetManager
    {
        BR_RTTI_DECLARATION(RuntimeAssetManager, AbstractAssetManager);
        
    public:
        using AssetDeserializerFn = std::function<std::shared_ptr<Asset>(
            const std::vector<uint8_t>& payload,
            RuntimeAssetManager& manager)>;
        
        explicit RuntimeAssetManager(const std::wstring& pakFilePath);
        ~RuntimeAssetManager() override = default;
        
        std::shared_ptr<Asset> GetAssetRaw(const AssetHandle& assetHandle) override;
       
        bool MountPak(const std::filesystem::path& pakPath);
        [[nodiscard]] bool IsMounted() const noexcept { return m_isMounted; }
        
        void RegisterDeserializer(AssetType type, AssetDeserializerFn fn);
        
        // Puente opcional hacia UploadContext (Reset al abrir batch, Finish(true) al cerrar si hubo subidas)
        void SetLoadBatchCallbacks(
            std::function<void()> onBeginBatch,
            std::function<void(bool hasPendingUploads)> onEndBatch);
        void MarkPendingUpload();
        
        // Utilidades para bootstrap en Player.exe sin hardcodear AssetHandles de escena
        [[nodiscard]] std::vector<AssetHandle> GetAssetsByType(AssetType type) const;
        std::shared_ptr<Scene> LoadFirstScene(std::vector<AssetHandle>* outPipelineShaderHandles = nullptr);
        
        void GarbageCollect(size_t maxToFree) override;
        
        void RequestAssetAsync(const AssetHandle& assetHandle, std::function<void(std::shared_ptr<Asset>)> onLoadedCallback) override;
        void UnloadAsset(const AssetHandle& assetHandle) override;
        
    protected:
        ScenePayloadPtr LoadScenePayloadFromStorage(AssetHandle handle) override;
        AssetType GetAssetType(AssetHandle handle) const override;
        void BeginLoadBatch() override;
        void EndLoadBatch() override;
        void OnSceneInstantiated(Scene& scene) override;
		
    private:
        bool ReadEntryPayload(
            const std::filesystem::path& pakPath,
            const PakEntry& entry,
            std::vector<uint8_t>& outPayload) const;

        std::shared_ptr<Asset> LoadFromPakArchive(const AssetHandle& assetHandle);
        std::shared_ptr<Asset> DeserializePayload(AssetType type, const std::vector<uint8_t>& payload);
        
        std::filesystem::path m_pakPath;
        bool m_isMounted{ false };
        
        std::unordered_map<AssetHandle, PakEntry> m_pakEntries;
        std::unordered_map<AssetType, AssetDeserializerFn> m_deserializers;
        
        std::recursive_mutex m_batchMutex;
        uint32_t m_activeBatchDepth{ 0 };
        bool m_hasPendingUploads{ false };
        std::function<void()> m_onBeginBatch;
        std::function<void(bool hasPendingUploads)> m_onEndBatch;
    };
}
