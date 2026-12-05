#pragma once

#include <cstdint>
#include <vector>

namespace Bruno
{
    bool DecompressZlib(
            const uint8_t* srcData,
            size_t srcSize,
            std::vector<uint8_t>& dstBuffer,
            size_t expectedUncompressedSize);
    
    bool CompressZlib(
            const uint8_t* srcData,
            size_t srcSize,
            int level,
            std::vector<uint8_t>& outCompressed);
}