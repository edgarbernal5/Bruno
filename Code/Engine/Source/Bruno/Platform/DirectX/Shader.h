#pragma once

#include "D3DHelpers.h"
#include <dxcapi.h>
#include "Bruno/Content/Asset.h"

namespace Bruno
{
    enum class ShaderStage 
    {
        Vertex,
        Pixel,
        Compute
    };
    
    struct ShaderCompileDesc
    {
        std::wstring FilePath;
        std::wstring EntryPoint;
        std::wstring Profile; // "vs_6_0" o "ps_6_0"

        operator bool() const;
        
        size_t ComputeHash() const;

        bool operator==(const ShaderCompileDesc& other) const
        {
            return FilePath == other.FilePath && 
                   EntryPoint == other.EntryPoint && 
                   Profile == other.Profile;
        }
    };
    
    struct ShaderBytecodeView
    {
        const uint8_t* Data = nullptr;
        size_t Size = 0;
    };

    class ShaderProgram 
    {
    public:
        ShaderProgram(
        ShaderStage stage,
        Microsoft::WRL::ComPtr<IDxcBlob> byteCode,
        std::string entryPoint = {},
        std::wstring profile = {},
        std::wstring sourcePath = {},
        uint64_t compileHash = 0);

        ShaderProgram(
            ShaderStage stage,
            std::vector<uint8_t>&& precompiledBytecode,
            std::string entryPoint = {},
            std::wstring profile = {},
            std::wstring sourcePath = {},
            uint64_t compileHash = 0);
        
        [[nodiscard]] ShaderStage GetStage() const { return m_stage; }
        [[nodiscard]] IDxcBlob* GetByteCode() const { return m_byteCode.Get(); }
        
        [[nodiscard]] const std::string& GetEntryPoint() const { return m_entryPoint; }
        [[nodiscard]] const std::wstring& GetProfile() const { return m_profile; }
        [[nodiscard]] const std::wstring& GetSourcePath() const { return m_sourcePath; }
        [[nodiscard]] uint64_t GetCompileHash() const { return m_compileHash; }
        
        D3D12_SHADER_BYTECODE GetNativeByteCode() const 
        {
            if (!m_byteCode)
            {
                return { nullptr, 0 };
            }
            
            return { m_byteCode->GetBufferPointer(), m_byteCode->GetBufferSize() };
        }
        
        ShaderBytecodeView GetBytecodeView() const
        {
            if (!m_byteCode)
            {
                return {};
            }
            
            return {
                static_cast<const uint8_t*>(m_byteCode->GetBufferPointer()),
                m_byteCode->GetBufferSize()
            };
        }

    private:
        ShaderStage m_stage;
        Microsoft::WRL::ComPtr<IDxcBlob> m_byteCode;
        std::vector<uint8_t> m_rawBytecode;
        std::string m_entryPoint;
        std::wstring m_profile;
        std::wstring m_sourcePath;
        uint64_t m_compileHash = 0;
    };
    
    class Shader : public Asset
    {
        BR_RTTI_DECLARATION(Shader, Asset);
        
    public:
        Shader(const std::string& name) : m_name(name) {}

        void SetProgram(ShaderStage stage, std::unique_ptr<ShaderProgram> program);

        const ShaderProgram* GetVertexProgram() const { return m_vertexProgram.get(); }
        const ShaderProgram* GetPixelProgram() const { return m_pixelProgram.get(); }
        const ShaderProgram* GetComputeProgram() const { return m_computeProgram.get(); }

        const std::string& GetName() const { return m_name; }
    private:
        std::string m_name;
        std::unique_ptr<ShaderProgram> m_vertexProgram;
        std::unique_ptr<ShaderProgram> m_pixelProgram;
        std::unique_ptr<ShaderProgram> m_computeProgram;
    };
}