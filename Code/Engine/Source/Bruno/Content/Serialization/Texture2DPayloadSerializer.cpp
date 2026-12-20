#include "brpch.h"
#include "Texture2DPayloadSerializer.h"

#include "Bruno/Content/Packaging/PakBase.h"
#include "Bruno/Platform/DirectX/Texture2D.h"

namespace Bruno
{
    namespace
    {
        constexpr uint32_t kTexPayloadMagic   = 0x54455831u; // "TEX1"
        constexpr uint32_t kTexPayloadVersion = 1u;
    }

    AssetType Texture2DPayloadSerializer::GetTargetAssetType() const
    {
        return AssetType::Texture;
    }

    bool Texture2DPayloadSerializer::Serialize(
        const Asset& asset,
        std::vector<uint8_t>& outPayload,
        AssetSerializeOptions& outOptions) const
    {
        const auto* texture = dynamic_cast<const Texture2D*>(&asset);
        if (!texture)
        {
            return false;
        }

        const uint8_t* pixelData = texture->GetPixelData(); // Ajusta al método que exponga los bytes CPU
        const size_t pixelSize = texture->GetPixelDataSize();
        if (!pixelData || pixelSize == 0)
        {
            return false;
        }

        const uint32_t width = texture->GetWidth();
        const uint32_t height = texture->GetHeight();
        const uint32_t mipLevels = texture->GetMipLevels();
        const uint32_t formatId = static_cast<uint32_t>(texture->GetFormat());
        const uint32_t rowPitch = texture->GetRowPitch();
        const uint32_t slicePitch = texture->GetSlicePitch();

        outPayload.clear();
        outOptions = {};
        // Si ya es formato comprimido de GPU (ej. BCn), zlib suele aportar poco
        outOptions.PreferCompression = !texture->IsBlockCompressed();

        AppendUint32(outPayload, kTexPayloadMagic);
        AppendUint32(outPayload, kTexPayloadVersion);
        AppendUint32(outPayload, width);
        AppendUint32(outPayload, height);
        AppendUint32(outPayload, mipLevels);
        AppendUint32(outPayload, formatId);
        AppendUint32(outPayload, rowPitch);
        AppendUint32(outPayload, slicePitch);

        AppendUint64(outPayload, static_cast<uint64_t>(pixelSize));
        AppendBytes(outPayload, pixelData, pixelSize);

        return true;
    }
}
