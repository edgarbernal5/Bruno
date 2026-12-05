#pragma once

#include <string>
#include "Bruno/Content/AssetMetadata.h"
#include "Bruno/Content/AssetManager.h"
#include "Bruno/Content/AssetTable.h"
#include "Bruno/Content/AssetExtensions.h"
#include "ImporterManager.h"

#include <future>
#include <shared_mutex>

namespace Bruno
{
	class EditorAssetManager : public AbstractAssetManager
	{
		BR_RTTI_DECLARATION(EditorAssetManager, AbstractAssetManager);

	public:
		EditorAssetManager(const std::wstring& projectPath);

		void AddMemoryOnlyAsset(std::shared_ptr<Asset> asset) override;
		std::shared_ptr<Asset> GetAssetRaw(const AssetHandle& assetHandle) override;
		
		std::wstring GetAbsolutePath(const std::wstring& path);

		AssetMetadata& GetMetadata(const AssetHandle& handle);
		const AssetMetadata& GetMetadata(const std::wstring& filename);
		AssetHandle ImportAsset(const std::wstring& filename);

		bool BakePak(const std::wstring& outputPakPath);
		
		void GarbageCollect(size_t maxToFree) override;
		
		void RequestAssetAsync(const AssetHandle& assetHandle, std::function<void(std::shared_ptr<Asset>)> onLoadedCallback) override;
		void UnloadAsset(const AssetHandle& assetHandle) override;
		
	private:
		void GetAssetsDirectory(const std::wstring& directoryPath);
		void ProcessDirectory(const std::wstring& directoryPath);
		AssetType GetAssetTypeByExtension(const std::string& fileExtension);
		
		std::shared_mutex m_assetMutex;
		std::wstring m_projectPath;
		
		AssetTable m_assetTable;
		ImporterManager m_importerManager;

		static AssetMetadata g_nullMetadata;
	};
}

