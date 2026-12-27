#pragma once

#include "PakFormat.h"
#include <cstdint>
#include <span>
#include <vector>

namespace Bruno
{
    class IPakCompressor
    {
    public:
        virtual ~IPakCompressor() = default;

        [[nodiscard]] virtual PakCompressionType GetCodec() const noexcept = 0;

        virtual bool Compress(
            std::span<const uint8_t> src,
            std::vector<uint8_t>& outCompressed) const = 0;

        virtual bool Decompress(
            PakCompressionType codec,
            std::span<const uint8_t> srcCompressed,
            size_t expectedUncompressedSize,
            std::vector<uint8_t>& outDecompressed) const = 0;
    };
}
