// ZlibPakCompressor.cpp
#include "brpch.h"
#include "ZlibPakCompressor.h"

#include "ZlibAPI.h"

#include <algorithm>
#include <limits>

namespace Bruno
{
    namespace
    {
        constexpr int kDefaultZlibLevel = 6;
        constexpr int kMinZlibLevel = 1;
        constexpr int kMaxZlibLevel = 9;

        [[nodiscard]] int NormalizeZlibLevel(int level) noexcept
        {
            if (level < 0)
            {
                return kDefaultZlibLevel;
            }
            return std::clamp(level, kMinZlibLevel, kMaxZlibLevel);
        }

        // En Windows x64 (LLP64), uLong de zlib es de 32 bits: evitamos truncamiento silencioso sin incluir <zlib.h>
        [[nodiscard]] bool FitsInZlibBuffer(size_t size) noexcept
        {
            return size > 0 && size <= static_cast<size_t>((std::numeric_limits<unsigned long>::max)());
        }
    }

    ZlibPakCompressor::ZlibPakCompressor(int compressionLevel)
        : m_compressionLevel(NormalizeZlibLevel(compressionLevel))
    {
    }

    bool ZlibPakCompressor::Compress(
        std::span<const uint8_t> src,
        std::vector<uint8_t>& outCompressed) const
    {
        outCompressed.clear();

        if (!FitsInZlibBuffer(src.size()))
        {
            return false;
        }

        if (!CompressZlib(src.data(), src.size(), m_compressionLevel, outCompressed) ||
            outCompressed.empty())
        {
            outCompressed.clear();
            return false;
        }

        return true;
    }

    bool ZlibPakCompressor::Decompress(
        PakCompressionType codec,
        std::span<const uint8_t> srcCompressed,
        size_t expectedUncompressedSize,
        std::vector<uint8_t>& outDecompressed) const
    {
        outDecompressed.clear();

        if (codec != PakCompressionType::Zlib ||
            !FitsInZlibBuffer(srcCompressed.size()) ||
            !FitsInZlibBuffer(expectedUncompressedSize))
        {
            return false;
        }

        const bool ok = DecompressZlib(
            srcCompressed.data(),
            srcCompressed.size(),
            outDecompressed,
            expectedUncompressedSize);

        if (!ok || outDecompressed.size() != expectedUncompressedSize)
        {
            BR_CORE_ERROR(
                "ZlibPakCompressor: Descompresión fallida o tamaño inconsistente (esperado: {}, obtenido: {}).",
                expectedUncompressedSize,
                outDecompressed.size());
            outDecompressed.clear();
            return false;
        }

        return true;
    }
}
