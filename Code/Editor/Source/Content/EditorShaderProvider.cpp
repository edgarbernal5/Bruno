#include "brepch.h"
#include "EditorShaderProvider.h"

#include "Berta/Core/Base.h"
#include "Bruno/Core/StringHelpers.h"
#include "Bruno/Platform/DirectX/Shader.h"
#include "Bruno/Platform/DirectX/ShaderCompiler.h"
#include "Bruno/Renderer/ShaderCompileDesc.h"
namespace Bruno
{
    namespace
    {
        uint64_t HashWStringFNV1a64(uint64_t hash, std::wstring_view str)
        {
            constexpr uint64_t kPrime = 1099511628211ULL;
            for (wchar_t ch : str)
            {
                const uint64_t v = static_cast<uint64_t>(ch);
                hash ^= (v & 0xFFULL);
                hash *= kPrime;
                hash ^= ((v >> 8) & 0xFFULL);
                hash *= kPrime;
            }
            // Separador de campo para evitar colisiones como ("ab","c") vs ("a","bc")
            hash ^= 0xFFULL;
            hash *= kPrime;
            return hash;
        }
        
        
        // Shader.h (añadir helper y corregir getters)
        inline ShaderStage DeduceShaderStageFromProfile(std::wstring_view profile)
        {
            if (profile.starts_with(L"vs_")) return ShaderStage::Vertex;
            if (profile.starts_with(L"ps_")) return ShaderStage::Pixel;
            if (profile.starts_with(L"cs_")) return ShaderStage::Compute;
            return ShaderStage::Unknown;
        }
    }

    EditorShaderProvider::EditorShaderProvider(EditorAssetManager& assetManager) :
        m_assetManager(assetManager)
    {
    }

    std::shared_ptr<ShaderProgram> EditorShaderProvider::LoadOrCompile(const ShaderCompileDesc& desc, uint64_t keyHash)
    {
        // 1. Validar etapa (idealmente DeduceShaderStageFromProfile vive en Shader.h)
        const ShaderStage stage = DeduceShaderStageFromProfile(desc.Profile);
        if (stage == ShaderStage::Unknown)
        {
            BR_CORE_ERROR("EditorShaderProvider: perfil desconocido '{}'.",
                Bruno::ToUtf8(desc.Profile));
            return nullptr;
        }

        // 2. Resolver ruta virtual ("engine/..." o "game/...") a ruta física absoluta
        //    (m_vfs y m_paths son inmutables tras construir EditorAssetManager -> thread-safe)
        const auto resolved = m_assetManager.GetVFS().ResolvePhysicalPath(desc.FilePath);
        if (!resolved.has_value())
        {
            BR_CORE_ERROR("EditorShaderProvider: no se pudo resolver la ruta virtual '{}'.", Bruno::ToUtf8(desc.FilePath));
            return nullptr;
        }

        // 3. Compilar con rutas -I absolutas y redirección de overrides para .hlsli
        const ShaderIncludeContext includeCtx = m_assetManager.GetShaderIncludeContext();

        // Instancia local: seguro cuando ShaderLibrary compila dos shaders distintos en paralelo
        ShaderCompiler compiler;
        ShaderCompileResult result = compiler.CompileFromFileWithDependencies(
            resolved.value(),
            desc.EntryPoint,
            desc.Profile,
            &includeCtx);

        if (!result.Success || !result.Bytecode || result.Bytecode->GetBufferSize() == 0)
        {
            return nullptr;
        }

        // 4. Guardar la ruta virtual canónica (desc.FilePath), NUNCA la física
        return std::make_shared<ShaderProgram>(
            stage,
            std::move(result.Bytecode),
            Bruno::ToUtf8(desc.EntryPoint),
            desc.Profile,
            desc.FilePath,
            keyHash);
    }
}
