#pragma once

#include <cstdint>

#include "Berta/Core/Base.h"

namespace Bruno
{
    enum class PakCompressionType : uint8_t
    {
        None = 0,
        Zlib = 1
        // Futuro: Lz4 = 2, Zstd = 3
    };

    enum class PakEntryFlags : uint8_t
    {
        None = 0,
        Streamable = 1 << 0, // Candidato a streaming / descarga agresiva
        Persistent = 1 << 1  // Mantener residente mientras viva el pack/escena
    };
    BT_DEFINITION_FLAG_FROM_ENUM(PakEntryFlags);

    // Cabecera fija al byte 0 del archivo .pak (64 bytes)
    struct alignas(16) PakHeader
    {
        char Magic[8] = { 'B', 'R', 'P', 'A', 'K', '\0', '\0', '\0' };
        uint32_t Version = 1;
        uint32_t Flags = 0;
        uint64_t EntryCount = 0;
        uint64_t EntryTableOffset = 0;
        uint64_t EntryTableSizeBytes = 0;
        uint64_t Reserved[2] = { 0, 0 };
    };
    static_assert(sizeof(PakHeader) == 64, "PakHeader debe medir exactamente 64 bytes.");
    static_assert(std::is_trivially_copyable_v<PakHeader>, "PakHeader debe ser trivially copyable.");

    // Entrada por asset en la tabla al final del .pak (48 bytes)
    struct alignas(16) PakEntry
    {
        uint64_t Handle = 0;              // Coincide con AssetHandle
        uint64_t Offset = 0;              // Byte offset desde el inicio del archivo .pak
        uint64_t CompressedSize = 0;      // Bytes almacenados en el bloque
        uint64_t UncompressedSize = 0;    // Bytes reales tras descomprimir (o igual a CompressedSize si None)
        uint32_t AssetTypeId = 0;         // Casteo explícito desde enum AssetType (tamaño fijo)
        PakCompressionType Compression = PakCompressionType::None;
        uint8_t EntryFlags = 0;           // Combina PakEntryFlags
        uint8_t Padding[2] = { 0, 0 };
        uint32_t ChecksumCRC32 = 0;       // Opcional: validar integridad al cargar (0 si no se usa)
    };
    static_assert(sizeof(PakEntry) == 48, "PakEntry debe medir exactamente 48 bytes.");
    static_assert(std::is_trivially_copyable_v<PakEntry>, "PakEntry debe ser trivially copyable.");
}
