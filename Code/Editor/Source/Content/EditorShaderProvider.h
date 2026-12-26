#pragma once

#include "EditorAssetManager.h"
#include "Bruno/Renderer/ShaderLibrary.h"

namespace Bruno
{
    class EditorShaderProvider final : public IShaderProvider
    {
    public:
        EditorShaderProvider(EditorAssetManager& assetManager);
        
        std::shared_ptr<ShaderProgram> LoadOrCompile(const ShaderCompileDesc& desc, uint64_t keyHash) override;
        
    private:
        EditorAssetManager& m_assetManager;
    };

}
