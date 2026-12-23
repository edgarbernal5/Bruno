#include "brpch.h"
#include "Shader.h"

namespace Bruno
{
    BR_RTTI_DEFINITIONS(Shader);

    ShaderProgram::ShaderProgram(ShaderStage stage, Microsoft::WRL::ComPtr<IDxcBlob> byteCode,
        std::string entryPoint,
        std::wstring profile,
        std::wstring sourcePath,
        uint64_t compileHash) :
        m_stage(stage),
        m_byteCode(std::move(byteCode)),
        m_entryPoint(std::move(entryPoint)), 
        m_profile(std::move(profile)),
        m_sourcePath(std::move(sourcePath)),
        m_compileHash(compileHash)
    {
    }

    ShaderProgram::ShaderProgram(ShaderStage stage,
            std::vector<uint8_t>&& precompiledBytecode,
            std::string entryPoint,
            std::wstring profile,
            std::wstring sourcePath,
            uint64_t compileHash) :
        m_stage(stage),
        m_rawBytecode(std::move(precompiledBytecode)),
        m_entryPoint(std::move(entryPoint)), 
        m_profile(std::move(profile)),
        m_sourcePath(std::move(sourcePath)),
        m_compileHash(compileHash)
    {
    }
    
    void Shader::SetProgram(ShaderStage stage, std::shared_ptr<ShaderProgram> program)
    {
        switch (stage)
        {
        case ShaderStage::Vertex:  m_vertexProgram  = std::move(program); break;
        case ShaderStage::Pixel:   m_pixelProgram   = std::move(program); break;
        case ShaderStage::Compute: m_computeProgram = std::move(program); break;
        default: break;
        }
    }

    std::shared_ptr<ShaderProgram> Shader::GetProgramShared(ShaderStage stage) const
    
    {
        switch (stage)
        {
        case ShaderStage::Vertex:  return m_vertexProgram;
        case ShaderStage::Pixel:   return m_pixelProgram;
        case ShaderStage::Compute: return m_computeProgram;
        default:                   return nullptr;
        }
    }
}
