#pragma once

#include "D3DHelpers.h"
#include <string>
#include <wrl/client.h>
#include <dxcapi.h>
#include <filesystem>

namespace Bruno
{
    struct ShaderIncludeContext
    {
        std::filesystem::path EngineContentDir;    // ej: <Repo>/Content
        std::filesystem::path EngineOverrideDir;   // ej: <Proyecto>/Assets/EngineOverrides
        std::vector<std::filesystem::path> AdditionalIncludeDirs;
    };
    
    struct ShaderCompileResult
    {
        Microsoft::WRL::ComPtr<IDxcBlob> Bytecode;
        std::vector<std::filesystem::path> IncludedFiles;
        bool Success = false;
    };
    
    class ShaderCompiler
    {
    public:
        ShaderCompiler();
        ~ShaderCompiler() = default;
        
        void SetIncludeContext(ShaderIncludeContext context);
        [[nodiscard]] const ShaderIncludeContext& GetIncludeContext() const noexcept { return m_includeContext; }
        
        [[nodiscard]] Microsoft::WRL::ComPtr<IDxcBlob> CompileFromFile(
            std::wstring_view filePath,
            std::wstring_view entryPoint,
            std::wstring_view targetProfile); // ej: L"vs_6_0" o L"ps_6_0"
        
        ShaderCompileResult CompileFromFileWithDependencies(
            const std::filesystem::path& filePath,
            std::wstring_view entryPoint,
            std::wstring_view profile,
            const ShaderIncludeContext* includeContextOverride = nullptr) const;

    private:
        Microsoft::WRL::ComPtr<IDxcUtils> m_utils;
        Microsoft::WRL::ComPtr<IDxcCompiler3> m_compiler;
        Microsoft::WRL::ComPtr<IDxcIncludeHandler> m_includeHandler;
        ShaderIncludeContext m_includeContext;
    };
}
