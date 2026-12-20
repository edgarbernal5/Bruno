#pragma once

#include "EnumTypes.h"

namespace Bruno
{
    class Texture2DPayloadSerializer final : public IAssetPayloadSerializer
    {
    public:
        AssetType GetTargetAssetType() const override;
        
        bool Serialize(
            const Asset& asset,
            std::vector<uint8_t>& outPayload,
            AssetSerializeOptions& outOptions) const override;
    };
}
