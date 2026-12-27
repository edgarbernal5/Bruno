#include "brpch.h"
#include "PakWriter.h"

#include "IPakCompressor.h"
#include "PakBase.h"

namespace Bruno
{
    PakWriter::PakWriter(const std::filesystem::path& outputPath, std::shared_ptr<IPakCompressor> compressor) : 
        m_outputPath(outputPath),
        m_compressor(std::move(compressor))
    {
    }

    PakWriter::~PakWriter()
    {
        if (m_isOpen)
        {
            Finalize();
        }
    }

    bool PakWriter::Begin()
    {
        if (m_outputPath.has_parent_path())
        {
            std::error_code ec;
            std::filesystem::create_directories(m_outputPath.parent_path(), ec);
            if (ec)
            {
                return false;
            }
        }

        m_stream.open(m_outputPath, std::ios::binary | std::ios::trunc);
        if (!m_stream.is_open())
        {
            return false;
        }

        m_entries.clear();

        // Reservamos los 64 bytes iniciales para PakHeader; se escribirán definitivos en Finalize()
        PakHeader placeholder{};
        m_stream.write(reinterpret_cast<const char*>(&placeholder), sizeof(PakHeader));
        if (!m_stream.good())
        {
            return false;
        }

        m_cursorOffset = sizeof(PakHeader);
        m_isOpen = true;
        return true;
    }

    bool PakWriter::AppendItem(const PakBakeItem& item)
    {
        if (!m_isOpen)
        {
            return false;
        }

        // Alinear inicio de bloque a 16 bytes
        const uint64_t alignedOffset = AlignUp(m_cursorOffset, 16);
        if (alignedOffset > m_cursorOffset)
        {
            const uint64_t padBytes = alignedOffset - m_cursorOffset;
            std::vector<uint8_t> padding(static_cast<size_t>(padBytes), 0);
            m_stream.write(reinterpret_cast<const char*>(padding.data()), static_cast<std::streamsize>(padBytes));
            if (!m_stream.good())
            {
                return false;
            }
            m_cursorOffset = alignedOffset;
        }

        const uint32_t crc = ComputeCRC32(item.RawPayload.data(), item.RawPayload.size());
        const uint64_t uncompressedSize = static_cast<uint64_t>(item.RawPayload.size());

        PakCompressionType chosenCompression = PakCompressionType::None;
        const uint8_t* writePtr = item.RawPayload.data();
        size_t writeSize = item.RawPayload.size();

        std::vector<uint8_t> compressedBuf;
        if (item.PreferCompression &&
            m_compressor &&
            m_compressor->GetCodec() != PakCompressionType::None &&
            writeSize > 0)
        {
            if (m_compressor->Compress(item.RawPayload, compressedBuf))
            {
                // Solo usar compresión si ahorra al menos un 5% de espacio
                if (compressedBuf.size() < (item.RawPayload.size() * 95) / 100)
                {
                    chosenCompression = m_compressor->GetCodec();
                    writePtr = compressedBuf.data();
                    writeSize = compressedBuf.size();
                }
            }
        }

        if (writeSize > 0)
        {
            m_stream.write(reinterpret_cast<const char*>(writePtr), static_cast<std::streamsize>(writeSize));
            if (!m_stream.good())
            {
                return false;
            }
        }

        PakEntry entry{};
        entry.Handle = item.Handle;
        entry.Offset = alignedOffset;
        entry.CompressedSize = static_cast<uint64_t>(writeSize);
        entry.UncompressedSize = uncompressedSize;
        entry.AssetTypeId = item.AssetTypeId;
        entry.Compression = chosenCompression;
        entry.EntryFlags = item.EntryFlags;
        entry.ChecksumCRC32 = crc;

        m_entries.push_back(entry);
        m_cursorOffset = alignedOffset + static_cast<uint64_t>(writeSize);
        return true;
    }

    bool PakWriter::Finalize()
    {
        if (!m_isOpen)
        {
            return true;
        }

        // Alinear tabla de entradas a 16 bytes tras el último bloque
        const uint64_t tableOffset = AlignUp(m_cursorOffset, 16);
        if (tableOffset > m_cursorOffset)
        {
            const uint64_t padBytes = tableOffset - m_cursorOffset;
            std::vector<uint8_t> padding(static_cast<size_t>(padBytes), 0);
            m_stream.write(reinterpret_cast<const char*>(padding.data()), static_cast<std::streamsize>(padBytes));
            if (!m_stream.good())
            {
                return false;
            }
        }

        const uint64_t tableBytes = static_cast<uint64_t>(m_entries.size()) * sizeof(PakEntry);
        if (tableBytes > 0)
        {
            m_stream.write(
                reinterpret_cast<const char*>(m_entries.data()),
                static_cast<std::streamsize>(tableBytes)
            );
            if (!m_stream.good())
            {
                return false;
            }
        }

        PakHeader finalHeader{};
        finalHeader.Version = 1;
        finalHeader.Flags = 0;
        finalHeader.EntryCount = static_cast<uint64_t>(m_entries.size());
        finalHeader.EntryTableOffset = tableOffset;
        finalHeader.EntryTableSizeBytes = tableBytes;

        m_stream.seekp(0, std::ios::beg);
        m_stream.write(reinterpret_cast<const char*>(&finalHeader), sizeof(PakHeader));
        const bool ok = m_stream.good();

        m_stream.close();
        m_isOpen = false;
        return ok;
    }
}
