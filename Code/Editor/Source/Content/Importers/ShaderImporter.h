#pragma once

#include <filesystem>

#include "Content/AssetImporter.h"
#include "Content/AssetImporterContext.h"


namespace Bruno
{
    enum class ShaderStage : uint32_t;

    struct ShaderStageImportDesc
    {
        ShaderStage Stage = static_cast<ShaderStage>(0);
        std::wstring EntryPoint; // Ej. L"VSMain", L"PSMain", L"CSMain"
        std::wstring Profile;    // Ej. L"vs_6_0", L"ps_6_0", L"cs_6_0"
    };
    
    class ShaderImporter final : public AbstractAssetImporter
    {
    public:
        ShaderImporter() = default;

        AssetType GetAssetType() const override { return AssetType::Shader; }
        
        std::span<const std::wstring_view> GetSupportedExtensions() const override;

        bool TryImport(
            const AssetMetadata& metadata,
            AssetImporterContext& context,
            std::shared_ptr<Asset>& outputAsset) const override;

        // Reutilizable cuando el motor conoce explícitamente las etapas (p. ej. ShaderCompileDesc)
        bool ImportShaderPrograms(
            const AssetMetadata& metadata,
            const std::filesystem::path& mainHlslPath,
            const std::string& shaderName,
            std::span<const ShaderStageImportDesc> stages,
            AssetImporterContext& context,
            std::shared_ptr<Asset>& outputAsset) const;
    };
}
