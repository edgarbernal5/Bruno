#pragma once
#include "AssetHandle.h"
#include "Bruno/Platform/DirectX/ShaderTypes.h"
#include "Bruno/Renderer/ShaderLibrary.h"
#include "Bruno/Renderer/ShaderCompileDesc.h"

namespace Bruno
{
    class RuntimeAssetManager;
    class Shader;

    struct ShaderAssetRef
    {
        AssetHandle Handle = AssetHandle(0);
        ShaderStage Stage = ShaderStage::Unknown;
    };

    class RuntimeShaderProvider final : public IShaderProvider
    {
    public:
        // Permite normalizar SourcePath (ej. quitar prefijo absoluto o "Assets/") para que
        // coincida con las rutas relativas que piden los GraphicsPipelineStateDesc.
        using PathNormalizerFn = std::function<std::wstring(std::wstring_view)>;

    public:
        explicit RuntimeShaderProvider(RuntimeAssetManager& assetManager);

        void SetPathNormalizer(PathNormalizerFn normalizer);

        // Registra en el índice interno un par (desc -> AssetHandle, stage).
        void IndexEntry(const ShaderCompileDesc& desc, AssetHandle handle, ShaderStage stage);

        // Registra todas las etapas válidas de un Shader tanto en el índice como en ShaderLibrary.
        // Devuelve cuántas etapas quedaron registradas.
        size_t RegisterShaderAsset(
            AssetHandle handle,
            const std::shared_ptr<Shader>& shader,
            bool registerInLibrary = true);

        // Elimina todas las entradas indexadas pertenecientes a un handle (útil al desmontar un .pak).
        void RemoveByHandle(AssetHandle handle);
        void ClearIndex();

        // Contrato IShaderProvider (invocado por ShaderLibrary::GetOrLoad ante cache miss).
        std::shared_ptr<ShaderProgram> LoadOrCompile(
            const ShaderCompileDesc& normalizedDesc,
            uint64_t keyHash) override;
        
    private:
        std::wstring NormalizeSourcePath(std::wstring_view rawPath) const;

        RuntimeAssetManager& m_assetManager;
        mutable std::shared_mutex m_indexMutex;
        std::unordered_map<ShaderCompileDesc, ShaderAssetRef, ShaderCompileDescHasher> m_shaderIndex;
        PathNormalizerFn m_pathNormalizer;
    };
}
