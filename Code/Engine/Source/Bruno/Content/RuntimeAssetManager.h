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
        using AssetDeserializerFn = std::function<std::shared_ptr<Asset>(const std::vector<uint8_t>& payload, RuntimeAssetManager& manager)>;
        
        RuntimeAssetManager(const std::wstring& pakFilePath);
        ~RuntimeAssetManager() override = default;
        
        void AddMemoryOnlyAssetRaw(std::shared_ptr<Asset> asset) override;
        std::shared_ptr<Asset> GetAssetRaw(const AssetHandle& assetHandle) override;
        
        void RegisterDeserializer(AssetType type, AssetDeserializerFn fn)
        {
            m_deserializers[type] = std::move(fn);
        }
        
        void GarbageCollect(size_t maxToFree) override;
        
        void RequestAssetAsync(const AssetHandle& assetHandle, std::function<void(std::shared_ptr<Asset>)> onLoadedCallback) override;
        void UnloadAsset(const AssetHandle& assetHandle) override;
        
    private:
        bool MountPak(const std::filesystem::path& pakPath);
        std::shared_ptr<Asset> LoadFromPakArchive(const AssetHandle& assetHandle);

        std::shared_ptr<Asset> DeserializePayload(AssetType type, const std::vector<uint8_t>& payload);
        
        std::filesystem::path m_pakPath;
        std::unordered_map<AssetHandle, PakEntry> m_pakEntries;
        std::unordered_map<AssetHandle, std::shared_future<std::shared_ptr<Asset>>> m_pendingAssets;
        std::unordered_map<AssetType, AssetDeserializerFn> m_deserializers;
    };
}
