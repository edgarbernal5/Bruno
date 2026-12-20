#pragma once

namespace Bruno
{
    inline uint64_t AlignUp(uint64_t value, uint64_t alignment)
    {
        return (value + alignment - 1) & ~(alignment - 1);
    }

    inline uint32_t ComputeCRC32(const uint8_t* data, size_t size)
    {
        uint32_t crc = 0xFFFFFFFFu;
        for (size_t i = 0; i < size; ++i)
        {
            crc ^= data[i];
            for (int bit = 0; bit < 8; ++bit)
            {
                uint32_t mask = static_cast<uint32_t>(-(static_cast<int32_t>(crc & 1u)));
                crc = (crc >> 1) ^ (0xEDB88320u & mask);
            }
        }
        return ~crc;
    }

    // Escritores auxiliares little-endian para payloads internos del bloque
    inline void AppendUint32(std::vector<uint8_t>& dst, uint32_t v)
    {
        size_t pos = dst.size();
        dst.resize(pos + sizeof(uint32_t));
        std::memcpy(dst.data() + pos, &v, sizeof(uint32_t));
    }

    inline void AppendUint64(std::vector<uint8_t>& dst, uint64_t v)
    {
        size_t pos = dst.size();
        dst.resize(pos + sizeof(uint64_t));
        std::memcpy(dst.data() + pos, &v, sizeof(uint64_t));
    }

    inline void AppendBytes(std::vector<uint8_t>& dst, const void* src, size_t size)
    {
        if (!src || size == 0)
        {
            return;
        }
        
        size_t pos = dst.size();
        dst.resize(pos + size);
        std::memcpy(dst.data() + pos, src, size);
    }
    
    // Lectores auxiliares seguros sobre span de bytes
    struct ByteReader
    {
        const uint8_t* Data = nullptr;
        size_t Size = 0;
        size_t Offset = 0;

        bool ReadUint32(uint32_t& out)
        {
            if (Offset + sizeof(uint32_t) > Size)
            {
                return false;
            }
            
            std::memcpy(&out, Data + Offset, sizeof(uint32_t));
            Offset += sizeof(uint32_t);
            return true;
        }

        bool ReadUint64(uint64_t& out)
        {
            if (Offset + sizeof(uint64_t) > Size)
            {
                return false;
            }
            
            std::memcpy(&out, Data + Offset, sizeof(uint64_t));
            Offset += sizeof(uint64_t);
            return true;
        }

        bool ReadBytes(void* dst, size_t count)
        {
            if (Offset + count > Size)
            {
                return false;
            }
            
            if (count > 0)
            {
                std::memcpy(dst, Data + Offset, count);
                Offset += count;
            }
            return true;
        }
    };
}