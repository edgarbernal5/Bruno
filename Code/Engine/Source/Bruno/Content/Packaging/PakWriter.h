#pragma once

#include "EnumTypes.h"
#include <filesystem>
#include <fstream>
#include <vector>
#include <cstdint>


namespace Bruno
{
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
        explicit PakWriter(const std::filesystem::path& outputPath);
        ~PakWriter();

        PakWriter(const PakWriter&) = delete;
        PakWriter& operator=(const PakWriter&) = delete;

        bool Begin();
        bool AppendItem(const PakBakeItem& item, int zlibLevel = 6);
        bool Finalize();

    private:
        std::filesystem::path m_outputPath;
        std::ofstream m_stream;
        std::vector<PakEntry> m_entries;
        uint64_t m_cursorOffset = 0;
        bool m_isOpen = false;
    };
}
