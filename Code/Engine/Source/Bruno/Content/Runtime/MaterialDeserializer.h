#pragma once
#include <memory>
#include <vector>
#include <cstdint>

namespace Bruno
{
    class Asset;
    class RuntimeAssetManager;
    class MaterialManager;
    class Texture2D;

    constexpr uint32_t kMatPayloadMagic = 0x4D415431u; // "MAT1"
    constexpr uint32_t kInvalidBindlessIndex = 0xFFFFFFFFu; //INVALID_TEXTURE_INDEX

    std::shared_ptr<Asset> DeserializeMaterialPayload(
        const std::vector<uint8_t>& payload,
        RuntimeAssetManager& assetManager,
        MaterialManager& materialManager);
}