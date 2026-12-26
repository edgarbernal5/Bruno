#pragma once

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <memory>
#include <vector>

#include "PakFormat.h"

namespace Bruno
{
    class IPakCompressor;

    struct PakBakeItem
    {
        uint64_t Handle = 0;
        uint32_t AssetTypeId = 0;
        uint8_t EntryFlags = static_cast<uint8_t>(PakEntryFlags::None);
        bool PreferCompression = true;
        std::vector<uint8_t> RawPayload;
    };

    class PakWriter
    {
    public:
        explicit PakWriter(
            const std::filesystem::path& outputPath,
            std::shared_ptr<IPakCompressor> compressor = nullptr);
        ~PakWriter();

        PakWriter(const PakWriter&) = delete;
        PakWriter& operator=(const PakWriter&) = delete;

        bool Begin();
        bool AppendItem(const PakBakeItem& item);
        bool Finalize();

    private:
        std::filesystem::path m_outputPath;
        std::shared_ptr<IPakCompressor> m_compressor;
        std::ofstream m_stream;
        std::vector<PakEntry> m_entries;
        uint64_t m_cursorOffset = 0;
        bool m_isOpen = false;
    };
}
