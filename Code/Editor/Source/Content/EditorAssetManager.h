#pragma once

#include <string>
#include "Bruno/Content/AssetMetadata.h"
#include "Bruno/Content/AssetManager.h"
#include "ImporterManager.h"

#include <future>
#include <shared_mutex>

#include "Bruno/Content/AssetRegistry.h"
#include "Bruno/Content/CookedCache.h"

namespace Bruno
{
	class Scene;

	class EditorAssetManager : public AbstractAssetManager
	{
		BR_RTTI_DECLARATION(EditorAssetManager, AbstractAssetManager);

	public:
		EditorAssetManager(const std::wstring& projectPath);

		std::shared_ptr<Asset> GetAssetRaw(const AssetHandle& assetHandle) override;
		
		std::wstring GetAbsolutePath(const std::wstring& path) const;

		const AssetMetadata& GetMetadata(const AssetHandle& handle);
		const AssetMetadata& GetMetadata(const std::wstring& filename);
		AssetHandle ImportAsset(const std::wstring& filename);
		
		void RegisterSubAssetInstance(AssetHandle parentHandle, std::string_view subAssetKey, const std::shared_ptr<Asset>& asset);
		
		void UpdateSourceHash(const AssetHandle& assetHandle, uint64_t sourceHash);
		
		std::shared_ptr<Scene> LoadSceneFromDisk(const std::wstring& scenePathInAssets, std::vector<AssetHandle>* outPipelineShaderHandles = nullptr);
		bool SaveSceneToDisk(Scene& scene, std::span<const AssetHandle> pipelineShaderHandles, const std::wstring& targetPathInAssets);
		
		void GarbageCollect(size_t maxToFree) override;
		
		void RequestAssetAsync(const AssetHandle& assetHandle, std::function<void(std::shared_ptr<Asset>)> onLoadedCallback) override;
		void UnloadAsset(const AssetHandle& assetHandle) override;
		
	private:
		void GetAssetsDirectory(const std::wstring& directoryPath);
		void ProcessDirectory(const std::wstring& directoryPath);
		
		std::shared_mutex m_assetMutex;
		std::wstring m_projectPath;
		
		AssetRegistry m_registry;
		CookedCache m_cookedCache;
		ImporterManager m_importerManager;

		static AssetMetadata g_nullMetadata;
	};
}

