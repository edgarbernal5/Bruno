#pragma once

#include <string>
#include <Bruno/Content/Asset.h>

#include "Bruno/Content/AssetHandle.h"

namespace Bruno
{
	class CookedCache;
	struct AssetCookVersions;
	class EditorAssetManager;
	class ShaderIncludeContext;

	class AssetImporterContext
	{
	public:
		AssetImporterContext(EditorAssetManager& assetManager, const AssetHandle& currentAssetHandle);
		AssetImporterContext(EditorAssetManager& assetManager, CookedCache& cookedCache, const AssetHandle& currentAssetHandle);
		
		[[nodiscard]] std::wstring GetAbsolutePath(const std::wstring& path) const;
		AssetHandle ImportAsset(const std::wstring& filename) const;
		
		AssetHandle RegisterSubAsset(std::string_view subAssetKey, const std::shared_ptr<Asset>& asset);
		
		bool StoreCookedPayload(
			const AssetHandle& handle,
			AssetType assetType,
			uint32_t cookVersion,
			uint64_t sourceHash,
			bool preferCompression,
			const std::vector<uint8_t>& payload);
		
		void UpdateAssetSourceHash(uint64_t sourceHash) const;
		
		[[nodiscard]] AssetHandle GetCurrentAssetHandle() const noexcept { return m_currentAssetHandle; }
		[[nodiscard]] CookedCache* GetCookedCache() const noexcept { return m_cookedCache; }
		[[nodiscard]] ShaderIncludeContext GetShaderIncludeContext() const;
	private:
		EditorAssetManager& m_assetManager;
		CookedCache* m_cookedCache{ nullptr };
		AssetHandle m_currentAssetHandle{ 0 };
	};
}