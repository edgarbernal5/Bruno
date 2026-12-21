#include "brpch.h"
#include "TextureSerialization.h"

#include "Bruno/Platform/DirectX/Texture2D.h"

namespace Bruno
{
    namespace
    {
        void SerializeTexturePayloadData(const TexturePayloadData& data, std::vector<uint8_t>& outPayload)
        {
            outPayload.clear();

            /*const uint8_t isSrgbByte = data.IsSRGB ? 1u : 0u;
            const uint8_t pad[3]{ 0, 0, 0 };

            AppendUint32(outPayload, kTexturePayloadMagic);
            AppendUint32(outPayload, kTexturePayloadVersion);
            AppendUint32(outPayload, data.Width);
            AppendUint32(outPayload, data.Height);
            AppendUint32(outPayload, data.MipLevels);
            AppendUint32(outPayload, data.ArraySize);
            AppendUint32(outPayload, static_cast<uint32_t>(data.Format));
            AppendBytes(outPayload, &isSrgbByte, 1);
            AppendBytes(outPayload, pad, 3);

            AppendString(outPayload, data.SourcePath);

            AppendUint32(outPayload, static_cast<uint32_t>(data.Subresources.size()));
            for (const auto& sub : data.Subresources)
            {
                AppendUint32(outPayload, sub.MipIndex);
                AppendUint32(outPayload, sub.ArraySlice);
                AppendUint32(outPayload, sub.RowPitch);
                AppendUint32(outPayload, sub.SlicePitch);
                AppendUint64(outPayload, sub.DataOffset);
                AppendUint64(outPayload, sub.DataSize);
            }

            AppendUint64(outPayload, static_cast<uint64_t>(data.PixelData.size()));
            if (!data.PixelData.empty())
            {
                AppendBytes(outPayload, data.PixelData.data(), data.PixelData.size());
            }*/
        }
    }
    
    bool SerializeTextureToPayload(const Texture2D& texture, std::vector<uint8_t>& outPayload)
    {
        const uint32_t width = texture.GetWidth();
        const uint32_t height = texture.GetHeight();
        if (width == 0 || height == 0)
        {
            return false;
        }

        // Si tu Texture2D en editor conserva los datos/subrecursos CPU (p. ej. vía un helper
        // GetSubresourceCount() / GetSubresourceImage(index) o GetImageData()), los empaquetamos aquí.
        const uint8_t* rawPixels = texture.GetPixelData(); // Ajusta al método que exponga los bytes CPU
        const size_t rawSize = texture.GetPixelDataSize();
        if (!rawPixels || rawSize == 0)
        {
            return false;
        }

        TexturePayloadData payloadData{};
        payloadData.Width = width;
        payloadData.Height = height;
        payloadData.MipLevels = (texture.GetMipLevels() > 0) ? texture.GetMipLevels() : 1u;
        payloadData.ArraySize = 1u;
        payloadData.Format = texture.GetFormat();
        payloadData.IsSRGB = false; // Ajusta si tu TextureFormat o metadata distingue sRGB
        payloadData.SourcePath = texture.GetSourcePathUtf8(); // Opcional

        // Si tienes múltiples mips/slices, recorre cada (slice, mip) y acumula su offset en PixelData.
        // Caso base de 1 subrecurso contiguo:
        TextureSubresourceDesc subDesc{};
        subDesc.MipIndex = 0;
        subDesc.ArraySlice = 0;
        subDesc.RowPitch = texture.GetRowPitch();
        subDesc.SlicePitch = (texture.GetSlicePitch() > 0) ? texture.GetSlicePitch() : static_cast<uint32_t>(rawSize);
        subDesc.DataOffset = 0;
        subDesc.DataSize = static_cast<uint64_t>(rawSize);

        payloadData.Subresources.push_back(subDesc);
        payloadData.PixelData.assign(rawPixels, rawPixels + rawSize);

        SerializeTexturePayloadData(payloadData, outPayload);
        return true;
    }
}
