#pragma once

#include <bit>
#include <cstdint>
#include <span>
#include <string>
#include <type_traits>
#include <vector>

#include "Bruno/Content/AssetHandle.h"
#include "Bruno/Content/AssetTypes.h"
#include "Bruno/Core/TargetPlatform.h"

namespace Bruno
{
    inline constexpr uint32_t kPakMagic               = 0x4250414Bu; // "BPAK"
    inline constexpr uint32_t kPakVersion             = 1u;
    inline constexpr uint32_t kPakBlockAlignment      = 4096u;       // Página virtual / sector NVMe
    inline constexpr size_t   kPakHeaderSize          = 32u;
    inline constexpr size_t   kPakFooterSize          = 32u;
    inline constexpr uint64_t kPakMaxTocSizeBytes     = 128ull * 1024ull * 1024ull;
    inline constexpr uint64_t kPakMaxPayloadSizeBytes = 1024ull * 1024ull * 1024ull;
    inline constexpr size_t   kPakMinTocEntrySizeBytes =
        sizeof(uint64_t) + // Handle
        sizeof(uint32_t) + // AssetType
        sizeof(uint8_t)  + // Compression
        sizeof(uint8_t)  + // EntryFlags
        sizeof(uint16_t) + // Reserved
        sizeof(uint64_t) + // DataOffset
        sizeof(uint64_t) + // StoredSize
        sizeof(uint64_t) + // UncompressedSize
        sizeof(uint64_t) + // PayloadHash
        sizeof(uint32_t);  // VirtualPath length prefix

    enum class PakCompressionType : uint8_t
    {
        None = 0,
        LZ4  = 1,
        Zlib = 2
    };

    enum class PakEntryFlags : uint8_t
    {
        None       = 0,
        Streamable = 1u << 0,
        Persistent = 1u << 1
    };

    [[nodiscard]] constexpr bool IsKnownPakCompression(uint8_t rawCodec) noexcept
    {
        return rawCodec <= static_cast<uint8_t>(PakCompressionType::Zlib);
    }

    [[nodiscard]] constexpr uint64_t AlignUpPow2(uint64_t value, uint64_t alignment) noexcept
    {
        if (alignment <= 1ull || !std::has_single_bit(alignment))
        {
            return value;
        }
        const uint64_t mask = alignment - 1ull;
        return (value + mask) & ~mask;
    }

    // Layout binario fijo al byte 0 del .pak (32 bytes)
    // Offsets 0..15 coinciden con Magic/Version/BlockAlignment/Flags del diseño original BPAK v1;
    // offset 16 almacena TargetPlatformId para fail-fast multiplataforma.
    struct alignas(16) PakHeader
{
    char Magic[8] = { 'B', 'R', 'P', 'A', 'K', '\0', '\0', '\0' };
    uint32_t Version = 1;
    uint32_t Flags = 0;
    uint64_t EntryCount = 0;
    uint64_t EntryTableOffset = 0;
    uint64_t EntryTableSizeBytes = 0;
    TargetPlatform Platform = TargetPlatform::Default;  // Offset 40 (1 B)
    uint8_t HeaderPadding[7] = { 0, 0, 0, 0, 0, 0, 0 }; // Offsets 41..47 (7 B)
    uint64_t Reserved[2] = { 0, 0 };                    // Offsets 48..63 (16 B)
};

    static_assert(sizeof(PakHeader) == 64, "PakHeader debe medir exactamente 64 bytes.");
    static_assert(sizeof(TargetPlatform) == 1, "TargetPlatform debe medir 1 byte.");
    static_assert(offsetof(PakHeader, Platform) == 40, "Platform debe quedar fijo en offset 40.");
    static_assert(std::is_trivially_copyable_v<PakHeader>, "PakHeader debe ser trivially copyable.");
    static_assert(std::has_unique_object_representations_v<PakHeader>, "PakHeader no debe tener padding implicito.");

    // Layout binario fijo al final del .pak (últimos 32 bytes)
    struct PakFooter
    {
        uint64_t TocOffset      = 0u;
        uint64_t TocSizeBytes   = 0u;
        uint64_t TocHashFNV1a64 = 0u;
        uint32_t EntryCount     = 0u;
        uint32_t Magic          = kPakMagic;
    };
    static_assert(sizeof(PakFooter) == kPakFooterSize, "PakFooter debe medir exactamente 32 bytes.");
    static_assert(std::is_trivially_copyable_v<PakFooter>, "PakFooter debe ser trivially copyable.");

    struct AssetSerializeOptions
    {
        bool PreferCompression = true;
        PakCompressionType Codec   = PakCompressionType::LZ4;
    };

    // Entrada en memoria del índice O(1) de PakReader
    struct PakEntryInfo
    {
        AssetHandle Handle        = AssetHandle::None;
        AssetType Type            = AssetType::None;
        PakCompressionType Compression = PakCompressionType::None;
        uint8_t Flags             = static_cast<uint8_t>(PakEntryFlags::None);
        uint64_t DataOffset       = 0u; // Siempre múltiplo de BlockAlignment si StoredSize > 0
        uint64_t StoredSize       = 0u;
        uint64_t UncompressedSize = 0u;
        uint64_t PayloadHash      = 0u; // FNV-1a 64-bit del payload descomprimido
        std::string VirtualPath;        // UTF-8 normalizado opcional (ej. "Scenes/Startup.bscene")
    };
    
    struct alignas(16) PakEntry
    {
        uint64_t Handle = 0;                                    // Offset  0 (8 B) — equivale a AssetHandle
        uint64_t Offset = 0;                                    // Offset  8 (8 B) — desde el byte 0 del .pak
        uint64_t CompressedSize = 0;                            // Offset 16 (8 B) — bytes almacenados en disco
        uint64_t UncompressedSize = 0;                          // Offset 24 (8 B) — bytes reales (== CompressedSize si None)
        uint32_t AssetTypeId = 0;                               // Offset 32 (4 B) — static_cast<uint32_t>(AssetType)
        PakCompressionType Compression = PakCompressionType::None; // Offset 36 (1 B)
        uint8_t EntryFlags = 0;                                 // Offset 37 (1 B) — máscara de PakEntryFlags
        uint8_t Padding[2] = { 0, 0 };                          // Offset 38 (2 B)
        uint32_t ChecksumCRC32 = 0;                             // Offset 40 (4 B) — 0 si no se valida
        // + 4 bytes de padding final implícito por alignas(16) (offset 44..47)
    };
    static_assert(sizeof(PakEntry) == 48, "PakEntry debe medir exactamente 48 bytes.");
    static_assert(std::is_trivially_copyable_v<PakEntry>, "PakEntry debe ser trivially copyable.");
}
