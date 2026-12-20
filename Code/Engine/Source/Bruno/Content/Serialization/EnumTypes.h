#pragma once

#include "Bruno/Renderer/RHITypes.h"

namespace Bruno
{
    struct AssetSerializeOptions
    {
        bool PreferCompression = true;
        uint8_t EntryFlags = 0;
    };
    
    struct TextureSubresourceDesc
    {
        uint32_t MipIndex = 0;
        uint32_t ArraySlice = 0;
        uint32_t RowPitch = 0;
        uint32_t SlicePitch = 0;
        uint64_t DataOffset = 0; // Offset relativo al inicio del bloque de píxeles
        uint64_t DataSize = 0;
    };
    
    struct TexturePayloadData
    {
        uint32_t Width = 0;
        uint32_t Height = 0;
        uint32_t MipLevels = 1;
        uint32_t ArraySize = 1;
        TextureFormat Format = static_cast<TextureFormat>(0);
        bool IsSRGB = false;
        std::string SourcePath; // Metadato opcional de depuración/editor

        std::vector<TextureSubresourceDesc> Subresources;
        std::vector<uint8_t> PixelData;
    };
    
    class IAssetPayloadSerializer
    {
    public:
        virtual ~IAssetPayloadSerializer() = default;

        virtual AssetType GetTargetAssetType() const = 0;

        // Serializa el Asset a bytes crudos (sin comprimir) y define opciones de empaquetado
        virtual bool Serialize(
            const Asset& asset,
            std::vector<uint8_t>& outPayload,
            AssetSerializeOptions& outOptions) const = 0;
    };
}
