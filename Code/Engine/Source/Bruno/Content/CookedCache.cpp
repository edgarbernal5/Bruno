#include "brpch.h"
#include "CookedCache.h"

#include "Bruno/Core/BinaryStream.h"
#include <array>
#include <cstdio>
#include <fstream>

namespace Bruno
{
    CookedCache::CookedCache(std::filesystem::path cacheDirectory)
        : m_cacheDir(std::move(cacheDirectory))
    {
        std::error_code ec;
        std::filesystem::create_directories(m_cacheDir, ec);
    }

    std::filesystem::path CookedCache::GetCookedFilePath(AssetHandle handle) const
    {
        char filename[32]{};
        std::snprintf(filename, sizeof(filename), "%016llx.bcook", static_cast<unsigned long long>(handle));
        return m_cacheDir / filename;
    }

    bool CookedCache::ReadHeader(AssetHandle handle, CookedEntryHeader& outHeader) const
    {
        const auto path = GetCookedFilePath(handle);
        std::ifstream file(path, std::ios::binary);
        if (!file.is_open())
        {
            return false;
        }

        std::array<uint8_t, kCookHeaderSize> headerBytes{};
        file.read(reinterpret_cast<char*>(headerBytes.data()), static_cast<std::streamsize>(headerBytes.size()));
        if (file.gcount() != static_cast<std::streamsize>(headerBytes.size()))
        {
            return false;
        }

        BinaryReader reader(headerBytes);
        if (!reader.Read(outHeader.Magic) || outHeader.Magic != kCookFileMagic) return false;
        if (!reader.Read(outHeader.AssetTypeRaw)) return false;
        if (!reader.Read(outHeader.CookVersion)) return false;
        if (!reader.Read(outHeader.Flags)) return false;
        if (!reader.Read(outHeader.SourceHash)) return false;
        if (!reader.Read(outHeader.PayloadSize)) return false;

        return true;
    }

    bool CookedCache::IsUpToDate(
        const AssetHandle& handle,
        AssetType expectedType,
        uint32_t expectedCookVersion,
        uint64_t currentSourceHash) const
    {
        CookedEntryHeader hdr{};
        if (!ReadHeader(handle, hdr))
        {
            return false;
        }

        return hdr.AssetTypeRaw == static_cast<uint32_t>(expectedType)
            && hdr.CookVersion == expectedCookVersion
            && hdr.SourceHash == currentSourceHash
            && hdr.PayloadSize > 0;
    }

    bool CookedCache::StorePayload(
        AssetHandle handle,
        AssetType type,
        uint32_t cookVersion,
        uint64_t sourceHash,
        bool preferCompression,
        std::span<const uint8_t> cookedPayload) const
    {
        if (handle == 0 || cookedPayload.empty())
        {
            return false;
        }

        std::vector<uint8_t> headerBuf;
        headerBuf.reserve(kCookHeaderSize);

        BinaryWriter writer(headerBuf);
        writer.Write<uint32_t>(kCookFileMagic);
        writer.Write<uint32_t>(static_cast<uint32_t>(type));
        writer.Write<uint32_t>(cookVersion);
        writer.Write<uint32_t>(preferCompression ? 1u : 0u);
        writer.Write<uint64_t>(sourceHash);
        writer.Write<uint64_t>(static_cast<uint64_t>(cookedPayload.size()));

        const auto finalPath = GetCookedFilePath(handle);
        auto tempPath = finalPath;
        tempPath += L".tmp";

        {
            std::ofstream file(tempPath, std::ios::binary | std::ios::trunc);
            if (!file.is_open())
            {
                return false;
            }

            file.write(reinterpret_cast<const char*>(headerBuf.data()), static_cast<std::streamsize>(headerBuf.size()));
            file.write(reinterpret_cast<const char*>(cookedPayload.data()), static_cast<std::streamsize>(cookedPayload.size()));
            if (!file.good())
            {
                return false;
            }
        }

        std::error_code ec;
        std::filesystem::rename(tempPath, finalPath, ec);
        if (ec)
        {
            std::filesystem::remove(tempPath, ec);
            return false;
        }

        return true;
    }

    bool CookedCache::LoadPayload(
        AssetHandle handle,
        CookedEntryHeader& outHeader,
        std::vector<uint8_t>& outPayload) const
    {
        const auto path = GetCookedFilePath(handle);
        std::ifstream file(path, std::ios::binary);
        if (!file.is_open())
        {
            return false;
        }

        std::array<uint8_t, kCookHeaderSize> headerBytes{};
        file.read(reinterpret_cast<char*>(headerBytes.data()), headerBytes.size());
        if (file.gcount() != static_cast<std::streamsize>(headerBytes.size()))
        {
            return false;
        }

        BinaryReader reader(headerBytes);
        if (!reader.Read(outHeader.Magic) || outHeader.Magic != kCookFileMagic) return false;
        if (!reader.Read(outHeader.AssetTypeRaw)) return false;
        if (!reader.Read(outHeader.CookVersion)) return false;
        if (!reader.Read(outHeader.Flags)) return false;
        if (!reader.Read(outHeader.SourceHash)) return false;
        if (!reader.Read(outHeader.PayloadSize)) return false;

        outPayload.resize(static_cast<size_t>(outHeader.PayloadSize));
        if (outHeader.PayloadSize > 0)
        {
            file.read(reinterpret_cast<char*>(outPayload.data()), static_cast<std::streamsize>(outHeader.PayloadSize));
            if (file.gcount() != static_cast<std::streamsize>(outHeader.PayloadSize))
            {
                return false;
            }
        }

        return true;
    }

    void CookedCache::Invalidate(AssetHandle handle) const
    {
        std::error_code ec;
        std::filesystem::remove(GetCookedFilePath(handle), ec);
    }

    void CookedCache::PruneOrphanedCookedFiles()
    {
    }
}
