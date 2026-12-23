#include "brepch.h"
#include "EditorShaderProvider.h"

#include "Berta/Core/Base.h"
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

    std::shared_ptr<ShaderProgram> EditorShaderProvider::LoadOrCompile(const ShaderCompileDesc& desc, uint64_t keyHash)
   
    {
        // Opción óptima: reutilizar ShaderImporter / CookedCache si el hash de fuente + #include coincide.
        // Compilación directa de fallback con DXC:
        ShaderCompiler compiler;
        auto byteCode = compiler.CompileFromFile(
            desc.FilePath.c_str(),
            desc.EntryPoint.c_str(),
            desc.Profile.c_str());

        if (!byteCode)
        {
            return nullptr;
        }

        return std::make_shared<ShaderProgram>(
            DeduceShaderStageFromProfile(desc.Profile),
            std::move(byteCode),
            Berta::StringUtils::WideToUTF8(desc.EntryPoint), // helper local en .cpp sin filtrar <windows.h> al header
            desc.Profile,
            desc.FilePath,
            keyHash);
    }
}
