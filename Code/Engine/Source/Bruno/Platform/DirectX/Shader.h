#pragma once

#include "D3DHelpers.h"
#include <dxcapi.h>
#include "Bruno/Content/Asset.h"
#include "Bruno/Renderer/ShaderCompileDesc.h"

namespace Bruno
{
    enum class ShaderStage : uint8_t
    {
        Unknown,
        Vertex,
        Pixel,
        Compute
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
            if (m_byteCode)
            {
                return { m_byteCode->GetBufferPointer(), m_byteCode->GetBufferSize() };
            }
            if (!m_rawBytecode.empty())
            {
                return { m_rawBytecode.data(), m_rawBytecode.size() };
            }
            return { nullptr, 0 };
        }
        
        ShaderBytecodeView GetBytecodeView() const
        {
            if (m_byteCode)
            {
                return {
                    static_cast<const uint8_t*>(m_byteCode->GetBufferPointer()),
                    m_byteCode->GetBufferSize()
                };
            }
            if (!m_rawBytecode.empty())
            {
                return { m_rawBytecode.data(), m_rawBytecode.size() };
            }
            return {};
        }

        [[nodiscard]] bool IsValid() const
        {
            return m_byteCode != nullptr || !m_rawBytecode.empty();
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

        void SetProgram(ShaderStage stage, std::shared_ptr<ShaderProgram> program);

        const ShaderProgram* GetVertexProgram() const { return m_vertexProgram.get(); }
        const ShaderProgram* GetPixelProgram() const { return m_pixelProgram.get(); }
        const ShaderProgram* GetComputeProgram() const { return m_computeProgram.get(); }

        const std::string& GetName() const { return m_name; }
        
        [[nodiscard]] std::shared_ptr<ShaderProgram> GetProgramShared(ShaderStage stage) const;
    private:
        std::string m_name;
        std::shared_ptr<ShaderProgram> m_vertexProgram;
        std::shared_ptr<ShaderProgram> m_pixelProgram;
        std::shared_ptr<ShaderProgram> m_computeProgram;
    };
}
