#pragma once

#include <cstdint>
#include <filesystem>
#include <span>
#include <vector>
#include "Bruno/Content/Asset.h"

namespace Bruno
{
    constexpr uint32_t kCookFileMagic = 0x42434B31u; // "BCK1"
    constexpr size_t   kCookHeaderSize = 36;

    // Versiones de cocinado por tipo: subir una versión invalida automáticamente
    // los .bcook antiguos de ese tipo sin tocar los archivos fuente.
    struct AssetCookVersions
    {
        static constexpr uint32_t Texture2D = 1;
        static constexpr uint32_t Shader    = 1;
        static constexpr uint32_t Material  = 1;
        static constexpr uint32_t Model     = 1;
        static constexpr uint32_t Scene     = 1;
    };

    struct CookedEntryHeader
    {
        uint32_t Magic = kCookFileMagic;
        uint32_t AssetTypeRaw = 0;
        uint32_t CookVersion = 0;
        uint32_t Flags = 0;              // Bit 0: PreferCompression al empaquetar en .pak
        uint64_t SourceHash = 0;         // Hash del archivo fuente (+ includes si es shader)
        uint64_t PayloadSize = 0;
    };

    class CookedCache
    {
    public:
        explicit CookedCache(std::filesystem::path cacheDirectory);

        [[nodiscard]] std::filesystem::path GetCookedFilePath(AssetHandle handle) const;
        [[nodiscard]] bool ReadHeader(AssetHandle handle, CookedEntryHeader& outHeader) const;
        
        // Lee solo los 36 bytes de cabecera para validar sin cargar el payload
        [[nodiscard]] bool IsUpToDate(
            const AssetHandle& handle,
            AssetType expectedType,
            uint32_t expectedCookVersion,
            uint64_t currentSourceHash) const;

        // Guarda el payload cocinado (TEX1, SHD1, MAT1, MDL1) de forma atómica
        bool StorePayload(
            AssetHandle handle,
            AssetType type,
            uint32_t cookVersion,
            uint64_t sourceHash,
            bool preferCompression,
            std::span<const uint8_t> cookedPayload) const;

        // Lee el payload interno (listo para Parse*Payload o para volcar directo al .pak)
        bool LoadPayload(
            AssetHandle handle,
            CookedEntryHeader& outHeader,
            std::vector<uint8_t>& outPayload) const;

        void Invalidate(AssetHandle handle) const;

        //TODO: hacer PruneOrphanedCookedFiles
        void PruneOrphanedCookedFiles();
        
    private:
        std::filesystem::path m_cacheDir;
    };
}
