#pragma once

#include <string>
#include "Bruno/Content/AssetMetadata.h"
#include "Bruno/Content/AssetManager.h"
#include "ImporterManager.h"

#include <future>
#include <shared_mutex>

#include "Bruno/Content/AssetRegistry.h"
#include "Bruno/Content/CookedCache.h"

#include "Bruno/Content/AssetHandle.h"
namespace Bruno
{
	class Scene;

	class EditorAssetManager : public AbstractAssetManager
	{
		BR_RTTI_DECLARATION(EditorAssetManager, AbstractAssetManager);

	public:
		explicit EditorAssetManager(const std::wstring& projectPath);

		std::shared_ptr<Asset> GetAssetRaw(const AssetHandle& assetHandle) override;
		
		[[nodiscard]]std::wstring GetAbsolutePath(const std::wstring& path) const;

		const AssetMetadata& GetMetadata(const AssetHandle& handle) const;
		const AssetMetadata& GetMetadata(const std::wstring& filename);
		AssetHandle ImportAsset(const std::wstring& filename);
		
		bool ExportSceneToPak(
			const Scene& activeScene,
			AssetHandle sceneHandle,
			std::span<const AssetHandle> pipelineShaderHandles,
			const std::filesystem::path& outputPakPath);
		
		void RegisterSubAssetInstance(const AssetHandle& parentHandle, std::string_view subAssetKey, const std::shared_ptr<Asset>& asset);
		
		void UpdateSourceHash(const AssetHandle& assetHandle, uint64_t sourceHash);
		
		std::shared_ptr<Scene> LoadSceneFromDisk(
			const std::wstring& scenePathInAssets,
			std::vector<AssetHandle>* outPipelineShaderHandles = nullptr);

		bool SaveSceneToDisk(
			Scene& scene,
			std::span<const AssetHandle> pipelineShaderHandles,
			const std::wstring& targetPathInAssets = L"");

		// Fuerza relectura de .bcook / disco y reemplaza el snapshot cacheado en RAM
		bool ReloadScenePayload(AssetHandle handle);
		
		void GarbageCollect(size_t maxToFree) override;
		
		void RequestAssetAsync(const AssetHandle& assetHandle, std::function<void(std::shared_ptr<Asset>)> onLoadedCallback) override;
		void UnloadAsset(const AssetHandle& assetHandle) override;
		
		[[nodiscard]] std::filesystem::path NormalizeToAssetsRelativePath(const std::filesystem::path& path) const;

		[[nodiscard]] CookedCache& GetCookedCache() noexcept { return m_cookedCache; }
		[[nodiscard]] const CookedCache& GetCookedCache() const noexcept { return m_cookedCache; }
		[[nodiscard]] AssetRegistry& GetRegistry() noexcept { return m_registry; }
	protected:
		ScenePayloadPtr LoadScenePayloadFromStorage(const AssetHandle& handle) override;
		AssetType GetAssetType(const AssetHandle& handle) const override;
		
	private:
		uint64_t ResolveCurrentSourceHash(AssetMetadata& meta);
		bool EnsureCookedPayload(
			AssetHandle handle,
			AssetMetadata& meta,
			CookedEntryHeader& outHeader,
			std::vector<uint8_t>& outPayload);
		
		void GetAssetsDirectory(const std::wstring& directoryPath);
		void ProcessDirectory(const std::wstring& directoryPath);
		
		std::wstring m_projectPath;

		AssetRegistry m_registry;
		CookedCache m_cookedCache;
		ImporterManager m_importerManager;

		static AssetMetadata g_nullMetadata;
	};
}

