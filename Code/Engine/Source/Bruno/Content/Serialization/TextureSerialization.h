#pragma once

namespace Bruno
{
    enum class TextureFormat : uint32_t; // Ajusta a tu definición real de TextureFormat
    class Texture2D;

    constexpr uint32_t kTexturePayloadMagic   = 0x54455831u; // "TEX1"
    constexpr uint32_t kTexturePayloadVersion = 1u;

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
    
    // Serialización (Editor / Bake)
    bool SerializeTextureToPayload(const Texture2D& texture, std::vector<uint8_t>& outPayload);

    // Deserialización de bytes -> estructura intermedia (agnóstica al RHI)
    bool ParseTexturePayload(const uint8_t* data, size_t size, TexturePayloadData& outData);
}