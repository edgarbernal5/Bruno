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

	AssetImporterContext::AssetImporterContext(EditorAssetManager& assetManager, CookedCache& cookedCache, const AssetHandle& currentAssetHandle) :
	m_assetManager(assetManager),
	m_cookedCache(&cookedCache),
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
		if (!asset)
		{
			return AssetHandle::None;
		}

		m_assetManager.RegisterSubAssetInstance(m_currentAssetHandle, subAssetKey, asset);
		return asset->GetHandle();
	}

	bool AssetImporterContext::StoreCookedPayload(const AssetHandle& handle,
			AssetType assetType,
			uint32_t cookVersion,
			uint64_t sourceHash,
			bool preferCompression,
			const std::vector<uint8_t>& payload)
	{
		if (!m_cookedCache || handle == 0 || payload.empty())
		{
			return false;
		}

		return m_cookedCache->StorePayload(
			handle,
			assetType,
			cookVersion,
			sourceHash,
			preferCompression,
			payload);
	}

	void AssetImporterContext::UpdateAssetSourceHash(uint64_t sourceHash) const
	{
		if (m_currentAssetHandle == 0)
		{
			return;
		}

		m_assetManager.UpdateSourceHash(m_currentAssetHandle, sourceHash);
	}

	ShaderIncludeContext AssetImporterContext::GetShaderIncludeContext() const
	{
		return m_assetManager.GetShaderIncludeContext();
	}
}
