#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace Bruno
{
    enum class TextureFormat : uint32_t;
    class Texture2D;

    inline constexpr uint32_t kTexturePayloadMagic        = 0x54455831u; // "TEX1"
    inline constexpr uint32_t kTexturePayloadVersion      = 1u;
    inline constexpr size_t   kTexturePixelDataAlignment  = 16u;

    // Sanity guards (alineados con límites de Texture2D / Texture2DArray en D3D12)
    inline constexpr uint32_t kMaxTextureDimension        = 16384u;
    inline constexpr uint32_t kMaxTextureMipLevels        = 16u;
    inline constexpr uint32_t kMaxTextureArraySize        = 2048u;
    inline constexpr uint32_t kMaxTextureSourcePathLength = 4096u;
    inline constexpr uint32_t kMaxTextureSubresources     = kMaxTextureMipLevels * kMaxTextureArraySize;
    inline constexpr uint64_t kMaxTexturePixelBytes       = 1024ull * 1024ull * 1024ull; // 1 GiB

    enum class TexturePayloadFlags : uint32_t
    {
        None   = 0u,
        IsSRGB = 1u << 0
    };

    inline TexturePayloadFlags operator|(TexturePayloadFlags a, TexturePayloadFlags b) noexcept
    {
        return static_cast<TexturePayloadFlags>(static_cast<uint32_t>(a) | static_cast<uint32_t>(b));
    }

    inline bool HasFlag(TexturePayloadFlags mask, TexturePayloadFlags flag) noexcept
    {
        return (static_cast<uint32_t>(mask) & static_cast<uint32_t>(flag)) != 0u;
    }

    struct TextureSubresourceDesc
    {
        uint32_t MipIndex   = 0;
        uint32_t ArraySlice = 0;
        uint32_t RowPitch   = 0;
        uint32_t SlicePitch = 0;
        uint64_t DataOffset = 0;
        uint64_t DataSize   = 0;
    };

    // DTO propietario (compatible con Texture2D y cargas persistentes)
    struct TexturePayloadData
    {
        uint32_t Width      = 0;
        uint32_t Height     = 0;
        uint32_t MipLevels  = 1;
        uint32_t ArraySize  = 1;
        TextureFormat Format = static_cast<TextureFormat>(0);
        bool IsSRGB         = false;
        std::string SourcePath;

        std::vector<TextureSubresourceDesc> Subresources;
        std::vector<uint8_t> PixelData;
    };

    // Vista no-propietaria de entrada para cocinar desde DirectX::ScratchImage (TextureImporter)
    struct TextureSubresourceView
    {
        uint32_t MipIndex       = 0;
        uint32_t ArraySlice     = 0;
        uint32_t RowPitch       = 0;
        uint32_t SlicePitch     = 0;
        const uint8_t* Pixels   = nullptr;
        uint64_t DataSize       = 0;
    };

    struct TexturePayloadView
    {
        uint32_t Width      = 0;
        uint32_t Height     = 0;
        uint32_t MipLevels  = 1;
        uint32_t ArraySize  = 1;
        TextureFormat Format = static_cast<TextureFormat>(0);
        bool IsSRGB         = false;
        std::string_view SourcePath;
        std::span<const TextureSubresourceView> Subresources;
    };

    // Vista zero-copy de salida: SourcePath y PixelData apuntan directo al buffer del .pak/.bcook
    struct TexturePayloadReadView
    {
        TexturePayloadFlags Flags = TexturePayloadFlags::None;
        uint32_t Width            = 0;
        uint32_t Height           = 0;
        uint32_t MipLevels        = 1;
        uint32_t ArraySize        = 1;
        TextureFormat Format      = static_cast<TextureFormat>(0);
        bool IsSRGB               = false;
        std::string_view SourcePath;

        std::vector<TextureSubresourceDesc> Subresources;
        std::span<const uint8_t> PixelData; // Alineado a 16 bytes respecto al inicio del payload
    };

    bool SerializeTexturePayloadView(
        const TexturePayloadView& view,
        std::vector<uint8_t>& outPayload);

    bool SerializeTexturePayloadData(
        const TexturePayloadData& data,
        std::vector<uint8_t>& outPayload);

    bool SerializeTextureToPayload(
        const Texture2D& texture,
        std::vector<uint8_t>& outPayload);

    // Zero-copy: outView solo es válido mientras viva el span 'payload'
    bool ParseTexturePayloadView(
        std::span<const uint8_t> payload,
        TexturePayloadReadView& outView);

    // Conveniencia propietaria (copia PixelData y SourcePath)
    bool ParseTexturePayload(
        std::span<const uint8_t> payload,
        TexturePayloadData& outData);
}