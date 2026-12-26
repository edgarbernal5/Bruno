#include "brepch.h"
#include "ShaderImporter.h"

#include "Bruno/Content/AssetHasher.h"
#include "Bruno/Content/Serialization/ShaderSerialization.h"
#include "Bruno/Platform/DirectX/Shader.h"
#include "Bruno/Platform/DirectX/ShaderCompiler.h"
#include "Content/EditorAssetManager.h"

namespace Bruno
{
    namespace
    {
        constexpr std::array<std::wstring_view, 2> kShaderExtensions = {
            L".hlsl", L".bshader"
        };

        std::wstring ToLowerAscii(std::wstring_view text)
        {
            std::wstring out;
            out.reserve(text.size());
            for (wchar_t ch : text)
            {
                out.push_back((ch >= L'A' && ch <= L'Z')
                    ? static_cast<wchar_t>(ch - L'A' + L'a')
                    : ch);
            }
            return out;
        }

        std::string_view Trim(std::string_view sv)
        {
            while (!sv.empty() && (sv.front() == ' ' || sv.front() == '\t' || sv.front() == '\r'))
            {
                sv.remove_prefix(1);
            }
            while (!sv.empty() && (sv.back() == ' ' || sv.back() == '\t' || sv.back() == '\r'))
            {
                sv.remove_suffix(1);
            }
            return sv;
        }

        std::wstring AsciiToWide(std::string_view text)
        {
            return std::wstring(text.begin(), text.end());
        }

        std::string WideToAscii(std::wstring_view text)
        {
            std::string out;
            out.reserve(text.size());
            for (wchar_t ch : text)
            {
                out.push_back(static_cast<char>(ch & 0x7Fu));
            }
            return out;
        }

        bool ParseStageName(std::string_view raw, ShaderStage& outStage)
        {
            if (raw == "vertex" || raw == "vs")  { outStage = ShaderStage::Vertex;  return true; }
            if (raw == "pixel" || raw == "ps")   { outStage = ShaderStage::Pixel;   return true; }
            if (raw == "compute" || raw == "cs") { outStage = ShaderStage::Compute; return true; }
            return false;
        }

        // Formato minimalista de .bshader:
        //   source=Shaders/ForwardOpaque.hlsl
        //   stage=vertex,VSMain,vs_6_0
        //   stage=pixel,PSMain,ps_6_0
        bool ParseShaderManifest(
            const std::filesystem::path& manifestPath,
            std::filesystem::path& outHlslPath,
            std::vector<ShaderStageImportDesc>& outStages)
        {
            outStages.clear();
            std::ifstream file(manifestPath);
            if (!file.is_open())
            {
                return false;
            }

            std::string sourceRel;
            std::string line;
            while (std::getline(file, line))
            {
                const std::string_view trimmed = Trim(line);
                if (trimmed.empty() || trimmed.front() == '#')
                {
                    continue;
                }

                if (trimmed.starts_with("source="))
                {
                    sourceRel = std::string(Trim(trimmed.substr(7)));
                }
                else if (trimmed.starts_with("stage="))
                {
                    const std::string_view spec = Trim(trimmed.substr(6));
                    const size_t firstComma = spec.find(',');
                    const size_t secondComma = (firstComma != std::string_view::npos)
                        ? spec.find(',', firstComma + 1)
                        : std::string_view::npos;

                    if (firstComma == std::string_view::npos || secondComma == std::string_view::npos)
                    {
                        return false;
                    }

                    ShaderStage stage{};
                    if (!ParseStageName(Trim(spec.substr(0, firstComma)), stage))
                    {
                        return false;
                    }

                    const std::string_view entry = Trim(spec.substr(firstComma + 1, secondComma - firstComma - 1));
                    const std::string_view profile = Trim(spec.substr(secondComma + 1));
                    if (entry.empty() || profile.empty())
                    {
                        return false;
                    }

                    outStages.push_back({ stage, AsciiToWide(entry), AsciiToWide(profile) });
                }
            }

            if (sourceRel.empty() || outStages.empty())
            {
                return false;
            }

            std::filesystem::path srcPath(sourceRel);
            outHlslPath = srcPath.is_relative()
                ? (manifestPath.parent_path() / srcPath).lexically_normal()
                : srcPath;
            return true;
        }
    }
    
    std::span<const std::wstring_view> ShaderImporter::GetSupportedExtensions() const
    {
        return kShaderExtensions;
    }

    bool ShaderImporter::TryImport(const AssetMetadata& metadata, AssetImporterContext& context, std::shared_ptr<Asset>& outputAsset)
    {
        outputAsset.reset();

        const std::filesystem::path absolutePath = context.GetAbsolutePath(metadata.Filename);
        const std::wstring ext = ToLowerAscii(absolutePath.extension().wstring());
        const std::string shaderName = absolutePath.stem().string();

        std::filesystem::path mainHlslPath = absolutePath;
        std::vector<ShaderStageImportDesc> stages;

        if (ext == L".bshader")
        {
            if (!ParseShaderManifest(absolutePath, mainHlslPath, stages))
            {
                BR_CORE_ERROR("ShaderImporter: Manifiesto .bshader invalido '{}'.", absolutePath.string());
                return false;
            }
        }
        else
        {
            std::filesystem::path companionManifest = absolutePath;
            companionManifest.replace_extension(L".bshader");

            std::error_code ec;
            if (std::filesystem::exists(companionManifest, ec) && !ec)
            {
                if (!ParseShaderManifest(companionManifest, mainHlslPath, stages))
                {
                    BR_CORE_ERROR("ShaderImporter: Manifiesto compañero invalido '{}'.", companionManifest.string());
                    return false;
                }
            }
            else
            {
                // Convención por defecto para .hlsl gráficos sin manifiesto (ajusta si usas VS/PS)
                stages = {
                    { ShaderStage::Vertex, L"VSMain", L"vs_6_0" },
                    { ShaderStage::Pixel,  L"PSMain", L"ps_6_0" }
                };
            }
        }

        return ImportShaderPrograms(metadata, mainHlslPath, shaderName, stages, context, outputAsset);
    }
    
    bool ShaderImporter::ImportShaderPrograms(
        const AssetMetadata& metadata,
        const std::filesystem::path& mainHlslPath,
        const std::string& shaderName,
        std::span<const ShaderStageImportDesc> stages,
        AssetImporterContext& context,
        std::shared_ptr<Asset>& outputAsset) const
    {
        outputAsset.reset();
        if (stages.empty())
        {
            return false;
        }

        struct CompiledStage
        {
            ShaderStage Stage;
            std::string EntryPointUtf8;
            std::wstring Profile;
            std::wstring SourcePath;
            uint64_t StageDescHash = 0;
            Microsoft::WRL::ComPtr<IDxcBlob> Bytecode;
        };

        ShaderCompiler compiler;
        std::vector<CompiledStage> compiledStages;
        compiledStages.reserve(stages.size());

        std::vector<std::filesystem::path> allIncludedFiles;
        const std::wstring mainHlslWStr = mainHlslPath.wstring();
        const ShaderIncludeContext includeCtx = context.GetShaderIncludeContext();
        
        for (const auto& stageDesc : stages)
        {
            ShaderCompileResult result = compiler.CompileFromFileWithDependencies(
                mainHlslPath,
                stageDesc.EntryPoint,
                stageDesc.Profile);

            if (!result.Success || !result.Bytecode)
            {
                BR_CORE_ERROR("ShaderImporter: Fallo compilacion de etapa {} en '{}'.", static_cast<uint32_t>(stageDesc.Stage), mainHlslPath.string());
                return false;
            }

            allIncludedFiles.insert(
                allIncludedFiles.end(),
                result.IncludedFiles.begin(),
                result.IncludedFiles.end());

            // Reutiliza ShaderCompileDesc::ComputeHash() para firmar EntryPoint + Profile + FilePath
            ShaderCompileDesc descHashInput{ mainHlslWStr, stageDesc.EntryPoint, stageDesc.Profile };

            CompiledStage entry{};
            entry.Stage = stageDesc.Stage;
            entry.EntryPointUtf8 = WideToAscii(stageDesc.EntryPoint);
            entry.Profile = stageDesc.Profile;
            entry.SourcePath = mainHlslWStr;
            entry.StageDescHash = static_cast<uint64_t>(descHashInput.ComputeHash());
            entry.Bytecode = std::move(result.Bytecode);
            compiledStages.push_back(std::move(entry));
        }

        // Ordenar y deduplicar #includes para garantizar un hash determinístico
        std::sort(allIncludedFiles.begin(), allIncludedFiles.end(),
            [](const std::filesystem::path& a, const std::filesystem::path& b)
            {
                return a.wstring() < b.wstring();
            });
        allIncludedFiles.erase(
            std::unique(allIncludedFiles.begin(), allIncludedFiles.end()),
            allIncludedFiles.end());

        // Hash combinado del archivo principal + todos sus #include resueltos por DXC
        const uint64_t dependencyHash = ComputeShaderDependencyHash(mainHlslPath, allIncludedFiles);

        // 1. Cocinar SHD1 directo desde los IDxcBlob locales sin copiar bytecode a otro vector
        std::vector<ShaderProgramPayloadView> payloadViews;
        payloadViews.reserve(compiledStages.size());

        for (auto& cs : compiledStages)
        {
            const std::span<const uint8_t> descHashBytes(
                reinterpret_cast<const uint8_t*>(&cs.StageDescHash),
                sizeof(cs.StageDescHash));
            const uint64_t programCompileHash = HashBytesFNV1a64(descHashBytes, dependencyHash);
            cs.StageDescHash = programCompileHash;

            ShaderProgramPayloadView view{};
            view.Stage = cs.Stage;
            view.EntryPoint = cs.EntryPointUtf8;
            view.Profile = cs.Profile;
            view.SourcePath = cs.SourcePath;
            view.CompileHash = programCompileHash;
            view.Bytecode = std::span<const uint8_t>(
                static_cast<const uint8_t*>(cs.Bytecode->GetBufferPointer()),
                cs.Bytecode->GetBufferSize());
            payloadViews.push_back(view);
        }

        std::vector<uint8_t> shdPayload;
        if (SerializeShaderPayloadViews(shaderName, payloadViews, shdPayload))
        {
            if (!context.StoreCookedPayload(
                metadata.Handle,
                AssetType::Shader,
                AssetCookVersions::Shader,
                dependencyHash,
                /*preferCompression=*/true,
                shdPayload))
            {
                BR_CORE_WARN("ShaderImporter: No se pudo guardar CookedCache para '{}'.", mainHlslPath.string());
            }
        }

        context.UpdateAssetSourceHash(dependencyHash);

        // 2. Construir el Shader de editor transfiriendo ownership del IDxcBlob (0 copias)
        auto shader = std::make_shared<Shader>(shaderName);
        for (auto& cs : compiledStages)
        {
            auto program = std::make_unique<ShaderProgram>(
                cs.Stage,
                std::move(cs.Bytecode),
                std::move(cs.EntryPointUtf8),
                std::move(cs.Profile),
                std::move(cs.SourcePath),
                cs.StageDescHash);
            shader->SetProgram(cs.Stage, std::move(program));
        }

        outputAsset = std::move(shader);
        return true;
    }
}
