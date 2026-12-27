#include "brpch.h"
#include "Bruno/Content/Packaging/PakReader.h"

#include <algorithm>
#include <array>
#include <bit>
#include <limits>
#include <system_error>

#include "IPakCompressor.h"
#include "Bruno/Content/AssetHasher.h"
#include "Bruno/Core/BinaryStream.h"
#include "Bruno/Core/Logging/LogFormatters.h"

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <Windows.h>
#endif

namespace Bruno
{
    namespace
    {
        std::string PathToUtf8Safe(const std::filesystem::path& path)
        {
            try
            {
                const std::u8string u8 = path.u8string();
                return std::string(reinterpret_cast<const char*>(u8.data()), u8.size());
            }
            catch (...)
            {
                return "<invalid-unicode-path>";
            }
        }

        std::string NormalizeVirtualPathKey(std::string_view rawPath)
        {
            std::string key;
            key.reserve(rawPath.size());

            for (char ch : rawPath)
            {
                if (ch == '\\')
                {
                    key.push_back('/');
                }
                else if (ch >= 'A' && ch <= 'Z')
                {
                    key.push_back(static_cast<char>(ch + ('a' - 'A')));
                }
                else
                {
                    key.push_back(ch);
                }
            }

            size_t start = 0;
            while (start < key.size())
            {
                if (key[start] == '/')
                {
                    ++start;
                }
                else if (start + 1 < key.size() && key[start] == '.' && key[start + 1] == '/')
                {
                    start += 2;
                }
                else
                {
                    break;
                }
            }

            if (start > 0)
            {
                key.erase(0, start);
            }
            return key;
        }

#if defined(_WIN32)
        bool ReadWin32Range(HANDLE fileHandle, uint64_t offset, void* dstBuffer, size_t byteCount)
        {
            if (!fileHandle || fileHandle == INVALID_HANDLE_VALUE)
            {
                return false;
            }
            if (byteCount == 0)
            {
                return true;
            }
            if (!dstBuffer)
            {
                return false;
            }

            auto* dst = static_cast<uint8_t*>(dstBuffer);
            size_t totalRead = 0;

            while (totalRead < byteCount)
            {
                const uint64_t currentPos = offset + static_cast<uint64_t>(totalRead);
                const DWORD chunkToRead = static_cast<DWORD>(
                    (std::min)(byteCount - totalRead, static_cast<size_t>(0x7FFFFFFFu)));

                // Handle abierto sin FILE_FLAG_OVERLAPPED: ReadFile es síncrono pero respeta el offset
                // indicado en OVERLAPPED sin depender de un cursor compartido en modo user-space.
                OVERLAPPED overlapped{};
                overlapped.Offset     = static_cast<DWORD>(currentPos & 0xFFFFFFFFull);
                overlapped.OffsetHigh = static_cast<DWORD>((currentPos >> 32) & 0xFFFFFFFFull);

                DWORD bytesRead = 0;
                if (!::ReadFile(fileHandle, dst + totalRead, chunkToRead, &bytesRead, &overlapped) ||
                    bytesRead == 0)
                {
                    return false;
                }
                totalRead += static_cast<size_t>(bytesRead);
            }
            return true;
        }
#else
        bool ReadStreamRange(std::ifstream& stream, uint64_t offset, void* dstBuffer, size_t byteCount)
        {
            if (!stream.is_open())
            {
                return false;
            }
            if (byteCount == 0)
            {
                return true;
            }
            if (!dstBuffer)
            {
                return false;
            }

            stream.clear();
            stream.seekg(static_cast<std::streamoff>(offset), std::ios::beg);
            if (!stream.good())
            {
                return false;
            }

            stream.read(static_cast<char*>(dstBuffer), static_cast<std::streamsize>(byteCount));
            return stream.gcount() == static_cast<std::streamsize>(byteCount);
        }
#endif
    }

    PakReader::PakReader(std::shared_ptr<IPakCompressor> compressor)
        : m_compressor(std::move(compressor))
    {
    }

    PakReader::~PakReader()
    {
        Unmount();
    }

    void PakReader::Unmount()
    {
        m_entriesByHandle.clear();
        m_handleByPath.clear();
        m_pakPath.clear();
        m_blockAlignment = kPakBlockAlignment;
        m_headerFlags = 0u;
        m_targetPlatform = TargetPlatform::Default;
        m_isMounted = false;

#if defined(_WIN32)
        if (m_nativeFileHandle && m_nativeFileHandle != INVALID_HANDLE_VALUE)
        {
            ::CloseHandle(static_cast<HANDLE>(m_nativeFileHandle));
            m_nativeFileHandle = nullptr;
        }
#else
        std::scoped_lock lock(m_fileMutex);
        if (m_fileStream.is_open())
        {
            m_fileStream.close();
        }
#endif
    }

    bool PakReader::Mount(const std::filesystem::path& pakPath, TargetPlatform expectedPlatform)
    {
        const std::string pathLog = PathToUtf8Safe(pakPath);

        std::error_code ec;
        const uint64_t fileSize = std::filesystem::file_size(pakPath, ec);
        if (ec || fileSize < kPakHeaderSize + kPakFooterSize)
        {
            BR_CORE_ERROR("PakReader::Mount: Archivo inválido o demasiado pequeño '{}'.", pathLog);
            return false;
        }

#if defined(_WIN32)
        HANDLE hFile = ::CreateFileW(
            pakPath.c_str(),
            GENERIC_READ,
            FILE_SHARE_READ,
            nullptr,
            OPEN_EXISTING,
            FILE_ATTRIBUTE_NORMAL | FILE_FLAG_RANDOM_ACCESS,
            nullptr);

        if (hFile == INVALID_HANDLE_VALUE)
        {
            BR_CORE_ERROR("PakReader::Mount: No se pudo abrir '{}'.", pathLog);
            return false;
        }

        auto closeTempHandle = [&hFile]()
        {
            if (hFile && hFile != INVALID_HANDLE_VALUE)
            {
                ::CloseHandle(hFile);
                hFile = INVALID_HANDLE_VALUE;
            }
        };

        auto readLocal = [&](uint64_t offset, void* dst, size_t count) -> bool
        {
            return ReadWin32Range(hFile, offset, dst, count);
        };
#else
        std::ifstream tempStream(pakPath, std::ios::binary);
        if (!tempStream.is_open())
        {
            BR_CORE_ERROR("PakReader::Mount: No se pudo abrir '{}'.", pathLog);
            return false;
        }

        auto closeTempHandle = [&tempStream]()
        {
            if (tempStream.is_open())
            {
                tempStream.close();
            }
        };

        auto readLocal = [&](uint64_t offset, void* dst, size_t count) -> bool
        {
            return ReadStreamRange(tempStream, offset, dst, count);
        };
#endif

        // 1. Leer y validar PakHeader (32 bytes)
        std::array<uint8_t, kPakHeaderSize> headerBytes{};
        if (!readLocal(0u, headerBytes.data(), headerBytes.size()))
        {
            closeTempHandle();
            return false;
        }

        BinaryReader hr(headerBytes);
        uint32_t headerMagic = 0u;
        uint32_t version = 0u;
        uint32_t blockAlignment = 0u;
        uint32_t headerFlags = 0u;
        uint8_t  targetPlatformId = 0u;
        uint8_t  reserved8[3]{};
        uint32_t reserved32 = 0u;
        uint64_t reserved64 = 0u;

        if (!hr.Read(headerMagic) || headerMagic != kPakMagic ||
            !hr.Read(version) || version != kPakVersion ||
            !hr.Read(blockAlignment) || blockAlignment == 0u || !std::has_single_bit(blockAlignment) ||
            !hr.Read(headerFlags) ||
            !hr.Read(targetPlatformId) ||
            !hr.Read(reserved8[0]) || !hr.Read(reserved8[1]) || !hr.Read(reserved8[2]) ||
            !hr.Read(reserved32) ||
            !hr.Read(reserved64))
        {
            BR_CORE_ERROR("PakReader::Mount: Header BPAK inválido o versión incompatible en '{}'.", pathLog);
            closeTempHandle();
            return false;
        }

        const auto pakPlatform = static_cast<TargetPlatform>(targetPlatformId);
        if (expectedPlatform != TargetPlatform::Default && pakPlatform != expectedPlatform)
        {
            BR_CORE_ERROR(
                "PakReader::Mount: Plataforma incompatible en '{}' (pak='{}', host='{}').",
                pathLog,
                ToString(pakPlatform),
                ToString(expectedPlatform));
            closeTempHandle();
            return false;
        }

        // 2. Leer y validar PakFooter (últimos 32 bytes)
        std::array<uint8_t, kPakFooterSize> footerBytes{};
        if (!readLocal(fileSize - kPakFooterSize, footerBytes.data(), footerBytes.size()))
        {
            closeTempHandle();
            return false;
        }

        BinaryReader fr(footerBytes);
        uint64_t tocOffset = 0u;
        uint64_t tocSizeBytes = 0u;
        uint64_t expectedTocHash = 0u;
        uint32_t footerEntryCount = 0u;
        uint32_t footerMagic = 0u;

        if (!fr.Read(tocOffset) ||
            !fr.Read(tocSizeBytes) ||
            !fr.Read(expectedTocHash) ||
            !fr.Read(footerEntryCount) ||
            !fr.Read(footerMagic) || footerMagic != kPakMagic)
        {
            BR_CORE_ERROR("PakReader::Mount: Footer BPAK inválido en '{}'.", pathLog);
            closeTempHandle();
            return false;
        }

        const uint64_t dataRegionEnd = fileSize - kPakFooterSize;
        if (tocSizeBytes < sizeof(uint32_t) ||
            tocSizeBytes > kPakMaxTocSizeBytes ||
            tocOffset < kPakHeaderSize ||
            tocOffset > dataRegionEnd ||
            tocSizeBytes > dataRegionEnd - tocOffset)
        {
            BR_CORE_ERROR("PakReader::Mount: Rango de TOC fuera de límites en '{}'.", pathLog);
            closeTempHandle();
            return false;
        }

        // 3. Leer bloque TOC completo y verificar hash FNV-1a 64-bit
        std::vector<uint8_t> tocBuffer(static_cast<size_t>(tocSizeBytes));
        if (!readLocal(tocOffset, tocBuffer.data(), tocBuffer.size()))
        {
            closeTempHandle();
            return false;
        }

        if (HashBytesFNV1a64(tocBuffer) != expectedTocHash)
        {
            BR_CORE_ERROR("PakReader::Mount: Hash FNV-1a del TOC corrupto en '{}'.", pathLog);
            closeTempHandle();
            return false;
        }

        // 4. Parsear entradas hacia mapas temporales
        BinaryReader tr(tocBuffer);
        uint32_t entryCount = 0u;
        if (!tr.Read(entryCount) || entryCount != footerEntryCount)
        {
            BR_CORE_ERROR("PakReader::Mount: Conteo de entradas inconsistente en '{}'.", pathLog);
            closeTempHandle();
            return false;
        }

        if (entryCount > tr.GetRemaining() / kPakMinTocEntrySizeBytes)
        {
            BR_CORE_ERROR("PakReader::Mount: EntryCount excede el tamaño real del TOC en '{}'.", pathLog);
            closeTempHandle();
            return false;
        }

        std::unordered_map<AssetHandle, PakEntryInfo> newEntriesByHandle;
        std::unordered_map<std::string, AssetHandle> newHandleByPath;
        newEntriesByHandle.reserve(entryCount);
        newHandleByPath.reserve(entryCount);

        const uint64_t alignMask = static_cast<uint64_t>(blockAlignment) - 1ull;

        for (uint32_t i = 0; i < entryCount; ++i)
        {
            PakEntryInfo info{};
            uint64_t rawHandle = 0u;
            uint32_t rawType = 0u;
            uint8_t  rawCodec = 0u;
            uint8_t  rawFlags = 0u;
            uint16_t reserved16 = 0u;

            if (!tr.Read(rawHandle) ||
                !tr.Read(rawType) ||
                !tr.Read(rawCodec) ||
                !tr.Read(rawFlags) ||
                !tr.Read(reserved16) ||
                !tr.Read(info.DataOffset) ||
                !tr.Read(info.StoredSize) ||
                !tr.Read(info.UncompressedSize) ||
                !tr.Read(info.PayloadHash) ||
                !tr.ReadString(info.VirtualPath))
            {
                BR_CORE_ERROR("PakReader::Mount: TOC truncado en entrada {} de '{}'.", i, pathLog);
                closeTempHandle();
                return false;
            }

            if (rawHandle == 0u || !IsKnownPakCompression(rawCodec))
            {
                BR_CORE_ERROR("PakReader::Mount: Entrada {} inválida (handle/codec) en '{}'.", i, pathLog);
                closeTempHandle();
                return false;
            }

            if (info.DataOffset < kPakHeaderSize ||
                info.DataOffset > tocOffset ||
                info.StoredSize > tocOffset - info.DataOffset ||
                info.UncompressedSize > kPakMaxPayloadSizeBytes)
            {
                BR_CORE_ERROR("PakReader::Mount: Bloque fuera de rango en entrada {} de '{}'.", i, pathLog);
                closeTempHandle();
                return false;
            }

            info.Handle = static_cast<AssetHandle>(rawHandle);
            info.Type = static_cast<AssetType>(rawType);
            info.Compression = static_cast<PakCompressionType>(rawCodec);
            info.Flags = rawFlags;

            if (info.Compression == PakCompressionType::None)
            {
                if (info.StoredSize != info.UncompressedSize)
                {
                    BR_CORE_ERROR("PakReader::Mount: Tamaño Stored != Uncompressed en bloque None (handle {}).", rawHandle);
                    closeTempHandle();
                    return false;
                }
            }
            else if (info.StoredSize == 0u || info.UncompressedSize == 0u)
            {
                BR_CORE_ERROR("PakReader::Mount: Bloque comprimido vacío (handle {}).", rawHandle);
                closeTempHandle();
                return false;
            }

            if (info.StoredSize > 0u && (info.DataOffset & alignMask) != 0ull)
            {
                BR_CORE_ERROR(
                    "PakReader::Mount: DataOffset desalineado para BlockAlignment={} (handle {}).",
                    blockAlignment,
                    rawHandle);
                closeTempHandle();
                return false;
            }

            std::string normalizedPath;
            if (!info.VirtualPath.empty())
            {
                normalizedPath = NormalizeVirtualPathKey(info.VirtualPath);
            }

            auto [it, inserted] = newEntriesByHandle.try_emplace(info.Handle, std::move(info));
            if (!inserted)
            {
                BR_CORE_ERROR("PakReader::Mount: AssetHandle duplicado {} en '{}'.", rawHandle, pathLog);
                closeTempHandle();
                return false;
            }

            if (!normalizedPath.empty())
            {
                auto [pathIt, pathInserted] = newHandleByPath.try_emplace(std::move(normalizedPath), it->first);
                if (!pathInserted)
                {
                    BR_CORE_WARN("PakReader::Mount: VirtualPath duplicado en '{}' para handle {}.", pathLog, rawHandle);
                }
            }
        }

        if (!tr.IsAtEnd())
        {
            BR_CORE_ERROR("PakReader::Mount: Bytes sobrantes inesperados al final del TOC en '{}'.", pathLog);
            closeTempHandle();
            return false;
        }

        // 5. Commit atómico solo tras validar el archivo completo
        Unmount();

        m_pakPath = pakPath;
        m_blockAlignment = blockAlignment;
        m_headerFlags = headerFlags;
        m_targetPlatform = pakPlatform;
        m_entriesByHandle = std::move(newEntriesByHandle);
        m_handleByPath = std::move(newHandleByPath);
#if defined(_WIN32)
        m_nativeFileHandle = hFile;
#else
        std::scoped_lock lock(m_fileMutex);
        m_fileStream = std::move(tempStream);
#endif
        m_isMounted = true;
        return true;
    }

    const PakEntryInfo* PakReader::FindEntry(AssetHandle handle) const noexcept
    {
        auto it = m_entriesByHandle.find(handle);
        return (it != m_entriesByHandle.end()) ? &it->second : nullptr;
    }

    const PakEntryInfo* PakReader::FindEntryByPath(std::string_view virtualPath) const
    {
        if (virtualPath.empty())
        {
            return nullptr;
        }

        const std::string key = NormalizeVirtualPathKey(virtualPath);
        auto pathIt = m_handleByPath.find(key);
        if (pathIt == m_handleByPath.end())
        {
            return nullptr;
        }
        return FindEntry(pathIt->second);
    }

    void PakReader::CollectEntriesByType(AssetType type, std::vector<PakEntryInfo>& outEntries) const
    {
        outEntries.clear();
        for (const auto& [handle, info] : m_entriesByHandle)
        {
            if (info.Type == type)
            {
                outEntries.push_back(info);
            }
        }

        std::sort(outEntries.begin(), outEntries.end(),
            [](const PakEntryInfo& a, const PakEntryInfo& b)
            {
                return a.Handle < b.Handle;
            });
    }

    bool PakReader::ReadEntryPayload(const PakEntryInfo& entry, std::vector<uint8_t>& outPayload) const
    {
        outPayload.clear();

        if (!m_isMounted ||
            entry.StoredSize > kPakMaxPayloadSizeBytes ||
            entry.UncompressedSize > kPakMaxPayloadSizeBytes)
        {
            return false;
        }

        if (entry.Compression == PakCompressionType::None)
        {
            if (entry.StoredSize != entry.UncompressedSize)
            {
                return false;
            }

            if (entry.StoredSize == 0u)
            {
                return HashBytesFNV1a64({}) == entry.PayloadHash;
            }

            outPayload.resize(static_cast<size_t>(entry.StoredSize));
            if (!ReadFileRangeThreadSafe(entry.DataOffset, outPayload.data(), outPayload.size()))
            {
                outPayload.clear();
                return false;
            }
        }
        else
        {
            if (!m_compressor)
            {
                BR_CORE_ERROR("PakReader::ReadEntryPayload: Entrada comprimida (handle {}) sin IPakCompressor configurado.", entry.Handle.Value());
                return false;
            }

            if (entry.StoredSize == 0u || entry.UncompressedSize == 0u)
            {
                return false;
            }

            std::vector<uint8_t> compressedBuf(static_cast<size_t>(entry.StoredSize));
            if (!ReadFileRangeThreadSafe(entry.DataOffset, compressedBuf.data(), compressedBuf.size()))
            {
                return false;
            }

            if (!m_compressor->Decompress(
                    entry.Compression,
                    compressedBuf,
                    static_cast<size_t>(entry.UncompressedSize),
                    outPayload) ||
                outPayload.size() != static_cast<size_t>(entry.UncompressedSize))
            {
                BR_CORE_ERROR("PakReader::ReadEntryPayload: Falló descompresión para AssetHandle {}.", entry.Handle);
                outPayload.clear();
                return false;
            }
        }

        if (HashBytesFNV1a64(outPayload) != entry.PayloadHash)
        {
            BR_CORE_ERROR("PakReader::ReadEntryPayload: Integridad FNV-1a inválida para AssetHandle {}.", entry.Handle);
            outPayload.clear();
            return false;
        }

        return true;
    }

    bool PakReader::ReadFileRangeThreadSafe(uint64_t offset, void* dstBuffer, size_t byteCount) const
    {
#if defined(_WIN32)
        return ReadWin32Range(static_cast<HANDLE>(m_nativeFileHandle), offset, dstBuffer, byteCount);
#else
        std::scoped_lock lock(m_fileMutex);
        return ReadStreamRange(m_fileStream, offset, dstBuffer, byteCount);
#endif
    }
}
