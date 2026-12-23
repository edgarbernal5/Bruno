#pragma once

#include "Content/AssetImporter.h"
#include "Content/AssetImporterContext.h"

namespace Bruno
{
	class TextureImporter final : public AbstractAssetImporter
	{
	public:
		TextureImporter() = default;
		
		AssetType GetAssetType() const override { return AssetType::Texture2D; }
		
		std::span<const std::wstring_view> GetSupportedExtensions() const override;
		
		bool TryImport(const AssetMetadata& metadata, AssetImporterContext& context, std::shared_ptr<Asset>& outputAsset) override;

	private:
		
	};
}

