#pragma once

#include <filesystem>

#include "Content/AssetImporter.h"
#include "Content/AssetImporterContext.h"

namespace Bruno
{
	using ScenePayload = std::vector<uint8_t>;
	using ScenePayloadPtr = std::shared_ptr<const ScenePayload>;
	
	class SceneImporter : public AbstractAssetImporter
	{
	public:
		SceneImporter() = default;
		
		AssetType GetAssetType() const override { return AssetType::Scene; }
		
		std::span<const std::wstring_view> GetSupportedExtensions() const override;
		
		bool TryImport(const AssetMetadata& metadata, AssetImporterContext& context, std::shared_ptr<Asset>& outputAsset) override;

		ScenePayloadPtr ImportPayload(const AssetMetadata& metadata, AssetImporterContext& context) const;
	private:
		static bool ReadBinaryFile(const std::filesystem::path& absolutePath, ScenePayload& outBytes);
	};
}

