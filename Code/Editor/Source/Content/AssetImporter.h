#pragma once

#include "Bruno/Content/AssetMetadata.h"
#include "AssetImporterContext.h"
#include <memory>
#include <span>

namespace Bruno
{
	class AbstractAssetImporter
	{
	public:
		virtual ~AbstractAssetImporter() = default;

		virtual AssetType GetAssetType() const = 0;
		
		virtual std::span<const std::wstring_view> GetSupportedExtensions() const = 0;
		
		virtual bool TryImport(const AssetMetadata& metadata, AssetImporterContext& context, std::shared_ptr<Asset>& outputAsset) = 0;
	};
}

