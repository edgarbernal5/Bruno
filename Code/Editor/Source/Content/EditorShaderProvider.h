#pragma once
#include "Bruno/Renderer/ShaderLibrary.h"

namespace Bruno
{
    
    class EditorShaderProvider final : public IShaderProvider
    {
    public:
        std::shared_ptr<ShaderProgram> LoadOrCompile(
            const ShaderCompileDesc& desc, uint64_t keyHash) override;
    };

}
