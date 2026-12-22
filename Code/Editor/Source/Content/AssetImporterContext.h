#pragma once

#include <string>
#include <Bruno/Content/Asset.h>

namespace Bruno
{
	struct AssetCookVersions;
	class EditorAssetManager;

	class AssetImporterContext
	{
	public:
		AssetImporterContext(EditorAssetManager& assetManager, const AssetHandle& currentAssetHandle);

		std::wstring GetAbsolutePath(const std::wstring& path) const;
		AssetHandle ImportAsset(const std::wstring& filename) const;
		
		AssetHandle RegisterSubAsset(std::string_view subAssetKey, const std::shared_ptr<Asset>& asset);
		
		bool StoreCookedPayload(const AssetHandle& handle, AssetType assetType, uint32_t cookVersions, uint64_t sourceHash, bool preferCompression, std::vector<uint8_t>& payload);
		void UpdateAssetSourceHash(uint64_t sourceHash) const;
	private:
		EditorAssetManager& m_assetManager;
		AssetHandle m_currentAssetHandle;
	};
}