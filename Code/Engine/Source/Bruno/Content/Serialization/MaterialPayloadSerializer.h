#pragma once

#include <memory>
#include <vector>
#include <cstdint>

#include "EnumTypes.h"

namespace Bruno
{
    class Asset;
    class RuntimeAssetManager;
    class MaterialManager;
    class Texture2D;

    class MaterialPayloadSerializer final : public IAssetPayloadSerializer
    {
    public:
        AssetType GetTargetAssetType() const override;
        
        bool Serialize(
            const Asset& asset,
            std::vector<uint8_t>& outPayload,
            AssetSerializeOptions& outOptions) const override;
    };
}
