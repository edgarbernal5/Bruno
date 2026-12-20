#include "brpch.h"
#include "Shader.h"

namespace Bruno
{
    BR_RTTI_DEFINITIONS(Shader);

    ShaderCompileDesc::operator bool() const
    {
        return !FilePath.empty() && !EntryPoint.empty() && !Profile.empty();
    }

    size_t ShaderCompileDesc::ComputeHash() const
    {
        size_t seed = 0;
        HashCombine(seed, FilePath);
        HashCombine(seed, EntryPoint);
        HashCombine(seed, Profile);
        return seed;
    }

    ShaderProgram::ShaderProgram(ShaderStage stage, Microsoft::WRL::ComPtr<IDxcBlob> byteCode) :
        m_stage(stage),
        m_byteCode(std::move(byteCode))
    {
    }

    ShaderProgram::ShaderProgram(const std::wstring& profile, Microsoft::WRL::ComPtr<IDxcBlob> byteCode) :
        m_byteCode(std::move(byteCode))
    {
        if (profile._Starts_with(L"vs_"))
        {
            m_stage = ShaderStage::Vertex;
        }
        else if (profile._Starts_with(L"ps_"))
        {
            m_stage = ShaderStage::Pixel;
        }
    }

    ShaderProgram::ShaderProgram(ShaderStage stage, std::vector<uint8_t>&& precompiledBytecode): 
        m_stage(stage),
        m_rawBytecode(std::move(precompiledBytecode))
    {
    }
    
    void Shader::SetProgram(ShaderStage stage, std::unique_ptr<ShaderProgram> program)
    {
        switch (stage)
        {
        case ShaderStage::Vertex:  m_vertexProgram  = std::move(program); break;
        case ShaderStage::Pixel:   m_pixelProgram   = std::move(program); break;
        case ShaderStage::Compute: m_computeProgram = std::move(program); break;
        default: break;
        }
    }
}
