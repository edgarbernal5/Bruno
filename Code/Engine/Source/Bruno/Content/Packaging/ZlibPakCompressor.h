// ZlibPakCompressor.h
#pragma once

#include "IPakCompressor.h"
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace Bruno
{
    class ZlibPakCompressor final : public IPakCompressor
    {
    public:
        // compressionLevel: rango [1..9] (6 = Z_DEFAULT_COMPRESSION).
        // Valores negativos (ej. Z_DEFAULT_COMPRESSION = -1) se mapean a 6.
        explicit ZlibPakCompressor(int compressionLevel = 6);
        ~ZlibPakCompressor() override = default;

        [[nodiscard]] PakCompressionType GetCodec() const noexcept override
        {
            return PakCompressionType::Zlib;
        }

        bool Compress(
            std::span<const uint8_t> src,
            std::vector<uint8_t>& outCompressed) const override;

        bool Decompress(
            PakCompressionType codec,
            std::span<const uint8_t> srcCompressed,
            size_t expectedUncompressedSize,
            std::vector<uint8_t>& outDecompressed) const override;

    private:
        int m_compressionLevel = 6;
    };
}
