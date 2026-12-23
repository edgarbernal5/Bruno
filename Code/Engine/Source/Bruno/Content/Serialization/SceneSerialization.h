#pragma once
#include <cstdint>
#include <span>
#include <string>
#include <unordered_set>
#include <vector>
#include "Bruno/Content/Asset.h"

#include "Bruno/Content/AssetHandle.h"

namespace Bruno
{
    class Scene;
    class AbstractAssetManager;

    constexpr uint32_t kScenePayloadMagic   = 0x53434E31u; // "SCN1"
    constexpr uint32_t kScenePayloadVersion = 1u;

    enum class SceneComponentMask : uint32_t
    {
        None             = 0,
        Transform        = 1 << 0,
        Model            = 1 << 1,
        BoundingBox      = 1 << 2,
        DirectionalLight = 1 << 3,
        PointLight       = 1 << 4,
        SpotLight        = 1 << 5,
    };

    inline SceneComponentMask operator|(SceneComponentMask a, SceneComponentMask b)
    {
        return static_cast<SceneComponentMask>(static_cast<uint32_t>(a) | static_cast<uint32_t>(b));
    }

    inline bool HasFlag(SceneComponentMask mask, SceneComponentMask flag)
    {
        return (static_cast<uint32_t>(mask) & static_cast<uint32_t>(flag)) != 0;
    }

    // Cierre de dependencias extraído automáticamente desde la escena viva en RAM
    struct SceneAssetDependencies
    {
        std::unordered_set<AssetHandle> Models;
        std::unordered_set<AssetHandle> Materials;
        std::unordered_set<AssetHandle> Shaders;
    };

    // Serializa una Scene residente en memoria directamente a bytes (SCN1)
    bool SerializeSceneInMemory(
        const Scene& scene,
        std::span<const AssetHandle> pipelineShaderHandles,
        std::vector<uint8_t>& outPayload,
        SceneAssetDependencies& outDependencies);

    // Reconstruye la Scene en memoria desde el payload del .pak y dispara la carga de assets
    bool DeserializeSceneFromPayload(
        std::span<const uint8_t> payload,
        Scene& outScene,
        AbstractAssetManager& assetManager,
        std::vector<AssetHandle>* outLoadedShaderHandles = nullptr);
}
