#pragma once

#include "Asset.h"
#include "AssetTypes.h"
#include <string>

#include <filesystem>

#include "AssetVFS.h"

namespace Bruno
{
	enum class AssetEntryKind : uint8_t
	{
		DiskAsset = 0, // Archivo real en Assets/ (modelo, textura, shader, .bscene, .bmat)
		SubAsset  = 1  // Sub-asset derivado de un archivo padre (ej. Material embebido en FBX/glTF)
	};
	
	struct AssetMetadata
	{
		// --- Persistidos en AssetRegistry.breg ---
		AssetHandle Handle = AssetHandle::None;
		AssetType Type = AssetType::None;
		AssetEntryKind EntryKind = AssetEntryKind::DiskAsset;
		AssetHandle ParentHandle = AssetHandle::None;        // Solo si EntryKind == SubAsset
		std::filesystem::path Filename;               // Ruta relativa normalizada (si tu rama ya usa FilePath, unificar aquí)
		std::string SubAssetKey;             // Ej: "mat:brick_wall" (solo si EntryKind == SubAsset)
		uint64_t FileSize = 0;
		int64_t LastWriteTimeTicks = 0;
		uint64_t SourceHash = 0;             // FNV-1a 64-bit del archivo fuente (reutilizado con CookedCache)
		AssetMount Mount = AssetMount::Game;
		
		// --- Solo runtime (no se serializan) ---
		bool IsLoaded = false;
		bool IsMemoryOnly = false;
		bool IsMissing = false;

		explicit operator bool() const
		{
			return Handle != 0 && Type != AssetType::None;
		}
	};
}
