#include "brpch.h"
#include "TextureSerialization.h"

#include "Bruno/Platform/DirectX/Texture2D.h"
#include <limits>

#include "Bruno/Core/BinaryStream.h"
#include <algorithm>
#include <limits>
#include <utility>

namespace Bruno
{
    namespace
    {
        constexpr uint32_t kTextureKnownFlagsMask =
            static_cast<uint32_t>(TexturePayloadFlags::IsSRGB);

        constexpr size_t kSubresourceWireSize =
            (sizeof(uint32_t) * 4u) + (sizeof(uint64_t) * 2u); // 32 bytes

        constexpr size_t kFixedHeaderWireSize = sizeof(uint32_t) * 10u; // 40 bytes

        bool CheckedAdd(size_t& acc, size_t add) noexcept
        {
            if (add > (std::numeric_limits<size_t>::max)() - acc)
            {
                return false;
            }
            acc += add;
            return true;
        }

        uint32_t ComputeMaxMipLevels(uint32_t width, uint32_t height) noexcept
        {
            uint32_t dim = std::max<uint32_t>(width, height);
            uint32_t levels = 1u;
            while (dim > 1u)
            {
                dim >>= 1u;
                ++levels;
            }
            return levels;
        }

        bool ValidateTextureDimensions(
            uint32_t width,
            uint32_t height,
            uint32_t mipLevels,
            uint32_t arraySize,
            uint64_t subresourceCount) noexcept
        {
            if (width == 0u || width > kMaxTextureDimension ||
                height == 0u || height > kMaxTextureDimension)
            {
                return false;
            }

            if (mipLevels == 0u || mipLevels > kMaxTextureMipLevels ||
                mipLevels > ComputeMaxMipLevels(width, height))
            {
                return false;
            }

            if (arraySize == 0u || arraySize > kMaxTextureArraySize)
            {
                return false;
            }

            const uint64_t maxPossibleSubresources =
                static_cast<uint64_t>(mipLevels) * static_cast<uint64_t>(arraySize);
            if (subresourceCount == 0u ||
                subresourceCount > kMaxTextureSubresources ||
                subresourceCount > maxPossibleSubresources)
            {
                return false;
            }

            return true;
        }

        bool TryMarkSubresourceSeen(
            uint32_t mipIndex,
            uint32_t arraySlice,
            uint32_t mipLevels,
            uint32_t arraySize,
            std::vector<uint64_t>& seenBits) noexcept
        {
            if (mipIndex >= mipLevels || arraySlice >= arraySize)
            {
                return false;
            }

            const size_t flatIndex =
                static_cast<size_t>(arraySlice) * static_cast<size_t>(mipLevels) +
                static_cast<size_t>(mipIndex);
            const size_t wordIndex = flatIndex >> 6u;
            const uint64_t bitMask = 1ull << (flatIndex & 63u);

            if ((seenBits[wordIndex] & bitMask) != 0ull)
            {
                return false;
            }

            seenBits[wordIndex] |= bitMask;
            return true;
        }

        bool ValidateSubresourcePitches(
            uint32_t rowPitch,
            uint32_t slicePitch,
            uint64_t dataSize) noexcept
        {
            if (dataSize > 0u && rowPitch > 0u && slicePitch > 0u && slicePitch < rowPitch)
            {
                return false;
            }
            return true;
        }
    }

    bool SerializeTexturePayloadView(
        const TexturePayloadView& view,
        std::vector<uint8_t>& outPayload)
    {
        outPayload.clear();

        const uint32_t mipLevels = (view.MipLevels > 0u) ? view.MipLevels : 1u;
        const uint32_t arraySize = (view.ArraySize > 0u) ? view.ArraySize : 1u;

        if (!ValidateTextureDimensions(
                view.Width,
                view.Height,
                mipLevels,
                arraySize,
                static_cast<uint64_t>(view.Subresources.size())))
        {
            return false;
        }

        if (view.SourcePath.size() > kMaxTextureSourcePathLength)
        {
            return false;
        }

        const size_t totalSlots = static_cast<size_t>(mipLevels) * static_cast<size_t>(arraySize);
        std::vector<uint64_t> seenBits((totalSlots + 63u) / 64u, 0ull);

        uint64_t totalPixelBytes = 0u;
        for (const auto& sub : view.Subresources)
        {
            if (!TryMarkSubresourceSeen(sub.MipIndex, sub.ArraySlice, mipLevels, arraySize, seenBits))
            {
                return false;
            }
            if (!ValidateSubresourcePitches(sub.RowPitch, sub.SlicePitch, sub.DataSize))
            {
                return false;
            }
            if (sub.DataSize > 0u && !sub.Pixels)
            {
                return false;
            }
            if (sub.DataSize > kMaxTexturePixelBytes ||
                sub.DataSize > kMaxTexturePixelBytes - totalPixelBytes)
            {
                return false;
            }
            totalPixelBytes += sub.DataSize;
        }

        size_t reserveBytes = kFixedHeaderWireSize + sizeof(uint32_t) + view.SourcePath.size();
        if (!CheckedAdd(reserveBytes, view.Subresources.size() * kSubresourceWireSize) ||
            !CheckedAdd(reserveBytes, sizeof(uint64_t) + (kTexturePixelDataAlignment - 1u)) ||
            totalPixelBytes > (std::numeric_limits<size_t>::max)() - reserveBytes)
        {
            return false;
        }
        reserveBytes += static_cast<size_t>(totalPixelBytes);

        const uint32_t flags = view.IsSRGB
            ? static_cast<uint32_t>(TexturePayloadFlags::IsSRGB)
            : 0u;

        BinaryWriter writer(outPayload);
        writer.Reserve(reserveBytes);

        writer.WriteHeader(kTexturePayloadMagic, kTexturePayloadVersion);
        writer.Write<uint32_t>(flags);
        writer.Write<uint32_t>(0u); // Reserved
        writer.Write<uint32_t>(view.Width);
        writer.Write<uint32_t>(view.Height);
        writer.Write<uint32_t>(mipLevels);
        writer.Write<uint32_t>(arraySize);
        writer.Write<uint32_t>(static_cast<uint32_t>(view.Format));
        writer.Write<uint32_t>(static_cast<uint32_t>(view.Subresources.size()));

        if (!writer.WriteString(view.SourcePath))
        {
            outPayload.clear();
            return false;
        }

        uint64_t runningOffset = 0u;
        for (const auto& sub : view.Subresources)
        {
            writer.Write<uint32_t>(sub.MipIndex);
            writer.Write<uint32_t>(sub.ArraySlice);
            writer.Write<uint32_t>(sub.RowPitch);
            writer.Write<uint32_t>(sub.SlicePitch);
            writer.Write<uint64_t>(runningOffset);
            writer.Write<uint64_t>(sub.DataSize);
            runningOffset += sub.DataSize;
        }

        writer.Write<uint64_t>(totalPixelBytes);
        if (!writer.Align(kTexturePixelDataAlignment))
        {
            outPayload.clear();
            return false;
        }

        for (const auto& sub : view.Subresources)
        {
            if (sub.DataSize > 0u &&
                !writer.WriteBytes(sub.Pixels, static_cast<size_t>(sub.DataSize)))
            {
                outPayload.clear();
                return false;
            }
        }

        return true;
    }

    bool SerializeTexturePayloadData(
        const TexturePayloadData& data,
        std::vector<uint8_t>& outPayload)
    {
        if (data.Subresources.empty())
        {
            outPayload.clear();
            return false;
        }

        std::vector<TextureSubresourceView> views;
        views.reserve(data.Subresources.size());

        const size_t pixelBufSize = data.PixelData.size();
        for (const auto& sub : data.Subresources)
        {
            if (sub.DataSize > pixelBufSize || sub.DataOffset > pixelBufSize - sub.DataSize)
            {
                outPayload.clear();
                return false;
            }

            TextureSubresourceView view{};
            view.MipIndex   = sub.MipIndex;
            view.ArraySlice = sub.ArraySlice;
            view.RowPitch   = sub.RowPitch;
            view.SlicePitch = sub.SlicePitch;
            view.Pixels     = (sub.DataSize > 0u)
                ? (data.PixelData.data() + static_cast<size_t>(sub.DataOffset))
                : nullptr;
            view.DataSize   = sub.DataSize;
            views.push_back(view);
        }

        TexturePayloadView payloadView{};
        payloadView.Width        = data.Width;
        payloadView.Height       = data.Height;
        payloadView.MipLevels    = data.MipLevels;
        payloadView.ArraySize    = data.ArraySize;
        payloadView.Format       = data.Format;
        payloadView.IsSRGB       = data.IsSRGB;
        payloadView.SourcePath   = data.SourcePath;
        payloadView.Subresources = views;

        return SerializeTexturePayloadView(payloadView, outPayload);
    }

    bool ParseTexturePayloadView(
        std::span<const uint8_t> payload,
        TexturePayloadReadView& outView)
    {
        if (payload.empty())
        {
            return false;
        }

        BinaryReader reader(payload);
        if (!reader.ValidateHeader(kTexturePayloadMagic, kTexturePayloadVersion))
        {
            return false;
        }

        uint32_t rawFlags         = 0u;
        uint32_t reserved         = 0u;
        uint32_t width            = 0u;
        uint32_t height           = 0u;
        uint32_t mipLevels        = 0u;
        uint32_t arraySize        = 0u;
        uint32_t formatRaw        = 0u;
        uint32_t subresourceCount = 0u;

        if (!reader.Read(rawFlags) ||
            !reader.Read(reserved) ||
            !reader.Read(width) ||
            !reader.Read(height) ||
            !reader.Read(mipLevels) ||
            !reader.Read(arraySize) ||
            !reader.Read(formatRaw) ||
            !reader.Read(subresourceCount))
        {
            return false;
        }

        if (reserved != 0u || (rawFlags & ~kTextureKnownFlagsMask) != 0u)
        {
            return false;
        }

        if (!ValidateTextureDimensions(
                width,
                height,
                mipLevels,
                arraySize,
                static_cast<uint64_t>(subresourceCount)))
        {
            return false;
        }

        TexturePayloadReadView parsed{};
        parsed.Flags     = static_cast<TexturePayloadFlags>(rawFlags);
        parsed.Width     = width;
        parsed.Height    = height;
        parsed.MipLevels = mipLevels;
        parsed.ArraySize = arraySize;
        parsed.Format    = static_cast<TextureFormat>(formatRaw);
        parsed.IsSRGB    = HasFlag(parsed.Flags, TexturePayloadFlags::IsSRGB);

        if (!reader.ReadStringView(parsed.SourcePath, kMaxTextureSourcePathLength))
        {
            return false;
        }

        // Fail-fast antes de reservar la tabla de subrecursos
        const uint64_t minTableBytes =
            static_cast<uint64_t>(subresourceCount) * kSubresourceWireSize + sizeof(uint64_t);
        if (reader.GetRemaining() < minTableBytes)
        {
            return false;
        }

        parsed.Subresources.reserve(subresourceCount);
        for (uint32_t i = 0u; i < subresourceCount; ++i)
        {
            TextureSubresourceDesc sub{};
            if (!reader.Read(sub.MipIndex) ||
                !reader.Read(sub.ArraySlice) ||
                !reader.Read(sub.RowPitch) ||
                !reader.Read(sub.SlicePitch) ||
                !reader.Read(sub.DataOffset) ||
                !reader.Read(sub.DataSize))
            {
                return false;
            }
            parsed.Subresources.push_back(sub);
        }

        uint64_t pixelDataSize = 0u;
        if (!reader.Read(pixelDataSize) || pixelDataSize > kMaxTexturePixelBytes)
        {
            return false;
        }

        if (!reader.Align(kTexturePixelDataAlignment))
        {
            return false;
        }

        if (pixelDataSize > reader.GetRemaining())
        {
            return false;
        }

        if (!reader.ReadSpan(static_cast<size_t>(pixelDataSize), parsed.PixelData))
        {
            return false;
        }

        if (!reader.IsAtEnd())
        {
            return false;
        }

        // Validar unicidad (MipIndex, ArraySlice), pitches, límites y ausencia de solapamiento
        const size_t totalSlots = static_cast<size_t>(mipLevels) * static_cast<size_t>(arraySize);
        std::vector<uint64_t> seenBits((totalSlots + 63u) / 64u, 0ull);

        uint64_t totalSubresourceBytes = 0u;
        uint64_t prevEnd = 0u;
        bool rangesSorted = true;

        for (const auto& sub : parsed.Subresources)
        {
            if (!TryMarkSubresourceSeen(sub.MipIndex, sub.ArraySlice, mipLevels, arraySize, seenBits))
            {
                return false;
            }
            if (!ValidateSubresourcePitches(sub.RowPitch, sub.SlicePitch, sub.DataSize))
            {
                return false;
            }
            if (sub.DataSize > pixelDataSize || sub.DataOffset > pixelDataSize - sub.DataSize)
            {
                return false;
            }
            if (sub.DataSize > pixelDataSize - totalSubresourceBytes)
            {
                return false;
            }
            totalSubresourceBytes += sub.DataSize;

            if (sub.DataSize > 0u)
            {
                if (sub.DataOffset < prevEnd)
                {
                    rangesSorted = false;
                }
                else
                {
                    prevEnd = sub.DataOffset + sub.DataSize;
                }
            }
        }

        if (!rangesSorted)
        {
            struct ByteRange
            {
                uint64_t Offset = 0u;
                uint64_t Size   = 0u;
            };
            std::vector<ByteRange> ranges;
            ranges.reserve(parsed.Subresources.size());
            for (const auto& sub : parsed.Subresources)
            {
                if (sub.DataSize > 0u)
                {
                    ranges.push_back({ sub.DataOffset, sub.DataSize });
                }
            }

            std::sort(ranges.begin(), ranges.end(),
                [](const ByteRange& a, const ByteRange& b) noexcept
                {
                    return (a.Offset != b.Offset) ? (a.Offset < b.Offset) : (a.Size < b.Size);
                });

            for (size_t i = 1u; i < ranges.size(); ++i)
            {
                if (ranges[i - 1u].Offset + ranges[i - 1u].Size > ranges[i].Offset)
                {
                    return false;
                }
            }
        }

        // Commit-on-success
        outView = std::move(parsed);
        return true;
    }

    bool ParseTexturePayload(
        std::span<const uint8_t> payload,
        TexturePayloadData& outData)
    {
        TexturePayloadReadView view{};
        if (!ParseTexturePayloadView(payload, view))
        {
            return false;
        }

        TexturePayloadData result{};
        result.Width        = view.Width;
        result.Height       = view.Height;
        result.MipLevels    = view.MipLevels;
        result.ArraySize    = view.ArraySize;
        result.Format       = view.Format;
        result.IsSRGB       = view.IsSRGB;
        result.SourcePath.assign(view.SourcePath);
        result.Subresources = std::move(view.Subresources);
        result.PixelData.assign(view.PixelData.begin(), view.PixelData.end());

        // Commit-on-success
        outData = std::move(result);
        return true;
    }
}