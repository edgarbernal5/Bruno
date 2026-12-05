#include "brpch.h"
#include "ZlibAPI.h"

#include "zconf.h"
#include "zlib.h"

namespace Bruno
{
    bool DecompressZlib(const uint8_t* srcData, size_t srcSize, std::vector<uint8_t>& dstBuffer,
    size_t expectedUncompressedSize)
    {
        dstBuffer.resize(expectedUncompressedSize);
        uLongf destLen = static_cast<uLongf>(expectedUncompressedSize);

        int res = ::uncompress(
            dstBuffer.data(),
            &destLen,
            srcData,
            static_cast<uLong>(srcSize)
        );

        if (res != Z_OK || destLen != expectedUncompressedSize)
        {
            dstBuffer.clear();
            return false;
        }
        return true;
    }

    bool CompressZlib(const uint8_t* srcData, size_t srcSize, int level, std::vector<uint8_t>& outCompressed)
    {
        uLongf bound = ::compressBound(static_cast<uLong>(srcSize));
        outCompressed.resize(static_cast<size_t>(bound));
        uLongf destLen = bound;

        int res = ::compress2(
            outCompressed.data(),
            &destLen,
            srcData,
            static_cast<uLong>(srcSize),
            level
        );

        if (res != Z_OK)
        {
            outCompressed.clear();
            return false;
        }

        outCompressed.resize(static_cast<size_t>(destLen));
        return true;
    }
}
