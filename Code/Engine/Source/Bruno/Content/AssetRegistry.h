#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <shared_mutex>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "AssetMetadata.h"
#include "AssetTable.h"

namespace Bruno
{
    inline constexpr uint32_t kAssetRegistryMagic   = 0x52454731u; // "REG1"
    inline constexpr uint32_t kAssetRegistryVersion = 1u;

    class AssetRegistry
    {
    public:
        explicit AssetRegistry(std::filesystem::path registryFilePath);

        // Carga atómica y validada. Si el archivo no existe (proyecto nuevo), devuelve true con registro vacío.
        // Si existe pero está corrupto o con versión incompatible, hace backup (.corrupt) y devuelve false.
        bool LoadFromDisk();

        // Escribe solo si hubo cambios (o si force == true). Atómico (.tmp -> rename).
        bool SaveToDisk(bool force = false);

        // Reconciliación durante el escaneo de Assets/
        void BeginReconcile();
        AssetHandle RegisterOrTouchDiskAsset(const std::filesystem::path& relativePath, AssetType type, uint64_t fileSize, int64_t lastWriteTimeTicks);
        void EndReconcile();

        // Opcional: si un archivo fue movido/renombrado con Editor cerrado, re-vincula su handle por (Type, Size, Hash)
        AssetHandle TryRelinkMovedAsset(const std::filesystem::path& newRelativePath, AssetType type, uint64_t fileSize, int64_t lastWriteTimeTicks, uint64_t contentHash);

        // Registro de escenas / nuevos assets creados desde el Editor (SaveSceneToDisk)
        AssetHandle RegisterNewAsset(AssetType type, const std::filesystem::path& relativePath);

        // Sub-assets determinísticos (ej. materiales generados por ModelImporter)
        AssetHandle GetOrCreateSubAssetHandle(AssetHandle parentHandle, std::string_view subAssetKey, AssetType type);

        // Assets solo de sesión (no se persisten en AssetRegistry.breg)
        void RegisterMemoryOnlyMetadata(const AssetMetadata& metadata);

        // Consultas O(1)
        [[nodiscard]] bool Contains(AssetHandle handle) const;
        [[nodiscard]] AssetHandle FindHandleByPath(const std::filesystem::path& relativePath) const;
        [[nodiscard]] bool TryGetMetadata(AssetHandle handle, AssetMetadata& outMetadata) const;
        [[nodiscard]] AssetMetadata& GetMetadataMutableUnsafe(AssetHandle handle); // Solo desde flujo controlado
        [[nodiscard]] const AssetMetadata& GetMetadata(const AssetHandle& handle) const;
        [[nodiscard]] const AssetMetadata& GetMetadata(const std::filesystem::path& relativePath) const;
        [[nodiscard]] std::vector<AssetHandle> GetAllPersistentHandles() const;
        [[nodiscard]] std::vector<AssetHandle> GetSubAssets(AssetHandle parentHandle) const;

        void UpdateSourceInfo(AssetHandle handle, uint64_t fileSize, int64_t lastWriteTimeTicks, uint64_t sourceHash);
        void SetLoadedState(AssetHandle handle, bool isLoaded);
        void MarkDirty();

        [[nodiscard]] bool IsDirty() const;
        [[nodiscard]] const std::filesystem::path& GetFilePath() const { return m_registryPath; }

        // Helpers compartidos de normalización (Windows: lowercase + '/')
        static std::wstring NormalizePathKey(const std::filesystem::path& relativePath);
        static std::string NormalizeSubAssetKey(std::string_view rawKey);

    private:
        AssetHandle GenerateUniqueHandleLocked() const;
        AssetHandle ComputeDeterministicSubHandleLocked(AssetHandle parentHandle, std::string_view normalizedKey) const;
        void IndexEntryLocked(const AssetMetadata& meta);

        std::filesystem::path m_registryPath;

        mutable std::shared_mutex m_mutex;
        AssetTable m_assetTable;
        std::unordered_map<std::wstring, AssetHandle> m_pathToHandle;
        std::unordered_map<uint64_t, std::unordered_map<std::string, AssetHandle>> m_parentSubAssetMap;
        std::unordered_map<uint64_t, std::vector<AssetHandle>> m_parentToChildren;

        bool m_isDirty = false;
        uint64_t m_version = 0;

        static AssetMetadata s_nullMetadata;
    };
}
