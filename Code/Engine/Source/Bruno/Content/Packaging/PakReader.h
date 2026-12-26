#pragma once

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "Bruno/Content/Packaging/PakFormat.h"

namespace Bruno
{
    class IPakCompressor;
    // Una vez completado Mount(), PakReader es estrictamente de solo lectura:
    // FindEntry / FindEntryByPath / CollectEntriesByType / ReadEntryPayload son seguros
    // para invocarse concurrentemente desde múltiples hilos del JobSystem.
    class PakReader
    {
    public:
        explicit PakReader(std::shared_ptr<IPakCompressor> compressor = nullptr);
        ~PakReader();

        PakReader(const PakReader&) = delete;
        PakReader& operator=(const PakReader&) = delete;
        PakReader(PakReader&&) = delete;
        PakReader& operator=(PakReader&&) = delete;

        // Firma estandarizada: valida Header, TargetPlatform, Footer, hash FNV-1a del TOC y alineación.
        // Es atómica: si falla, el estado previo del PakReader queda intacto.
        // Pasa TargetPlatform::Default para omitir el check de plataforma (ej. herramientas del Editor).
        bool Mount(
            const std::filesystem::path& pakPath,
            TargetPlatform expectedPlatform = GetHostTargetPlatform());

        void Unmount();

        [[nodiscard]] bool IsMounted() const noexcept { return m_isMounted; }
        [[nodiscard]] const std::filesystem::path& GetPakPath() const noexcept { return m_pakPath; }
        [[nodiscard]] uint32_t GetBlockAlignment() const noexcept { return m_blockAlignment; }
        [[nodiscard]] uint32_t GetHeaderFlags() const noexcept { return m_headerFlags; }
        [[nodiscard]] TargetPlatform GetTargetPlatform() const noexcept { return m_targetPlatform; }
        [[nodiscard]] size_t GetEntryCount() const noexcept { return m_entriesByHandle.size(); }

        [[nodiscard]] const PakEntryInfo* FindEntry(AssetHandle handle) const noexcept;
        [[nodiscard]] const PakEntryInfo* FindEntryByPath(std::string_view virtualPath) const;

        // Devuelve las entradas de un AssetType ordenadas ascendentemente por AssetHandle.
        void CollectEntriesByType(AssetType type, std::vector<PakEntryInfo>& outEntries) const;

        // Lee, descomprime (si aplica) y valida FNV-1a 64-bit del payload descomprimido.
        [[nodiscard]] bool ReadEntryPayload(
            const PakEntryInfo& entry,
            std::vector<uint8_t>& outPayload) const;

    private:
        bool ReadFileRangeThreadSafe(uint64_t offset, void* dstBuffer, size_t byteCount) const;

        std::shared_ptr<IPakCompressor> m_compressor;
        std::filesystem::path m_pakPath;
        bool m_isMounted{ false };
        uint32_t m_blockAlignment{ kPakBlockAlignment };
        uint32_t m_headerFlags{ 0u };
        TargetPlatform m_targetPlatform{ TargetPlatform::Default };

#if defined(_WIN32)
        void* m_nativeFileHandle{ nullptr }; // HANDLE nativo para lectura posicional con OVERLAPPED
#else
        mutable std::mutex m_fileMutex;
        mutable std::ifstream m_fileStream;
#endif

        std::unordered_map<AssetHandle, PakEntryInfo> m_entriesByHandle;
        std::unordered_map<std::string, AssetHandle> m_handleByPath;
    };
}
