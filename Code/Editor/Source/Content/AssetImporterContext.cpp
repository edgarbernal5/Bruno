#include "brepch.h"
#include "AssetImporterContext.h"

#include <utility>

#include "EditorAssetManager.h"
#include "Bruno/Content/CookedCache.h"

namespace Bruno
{
	AssetImporterContext::AssetImporterContext(EditorAssetManager& assetManager, const AssetHandle& currentAssetHandle) :
		m_assetManager(assetManager),
		m_currentAssetHandle(currentAssetHandle)
	{
	}

	std::wstring AssetImporterContext::GetAbsolutePath(const std::wstring& path) const
	{
		return m_assetManager.GetAbsolutePath(path);
	}

	AssetHandle AssetImporterContext::ImportAsset(const std::wstring& filename) const
	{
		return m_assetManager.ImportAsset(filename);
	}

	AssetHandle AssetImporterContext::RegisterSubAsset(std::string_view subAssetKey, const std::shared_ptr<Asset>& asset)
	{
		m_assetManager.RegisterSubAssetInstance(m_currentAssetHandle, subAssetKey, asset);
		return asset->GetHandle();
	}

	bool AssetImporterContext::StoreCookedPayload(const AssetHandle& handle, AssetType assetType, uint32_t cookVersions, uint64_t sourceHash, bool preferCompression, std::vector<uint8_t>& payload)
	{
		return false;
	}

	void AssetImporterContext::UpdateAssetSourceHash(uint64_t sourceHash) const
	{
		m_assetManager.UpdateSourceHash(m_currentAssetHandle, sourceHash);
	}
}
