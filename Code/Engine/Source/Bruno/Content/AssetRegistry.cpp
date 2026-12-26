#include "brpch.h"
#include "AssetRegistry.h"

#include "AssetHasher.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <fstream>

#include "Berta/Core/Log.h"
#include "Bruno/Core/BinaryStream.h"
#include "Bruno/Core/StringHelpers.h"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <Windows.h>
#endif

namespace Bruno
{
    AssetMetadata AssetRegistry::s_nullMetadata{};

    namespace
    {
        constexpr size_t kRegistryHeaderSize = sizeof(uint32_t) * 2 + sizeof(uint64_t) * 2; // 24 bytes

        std::string WideToUtf8(const std::wstring& wstr)
        {
            if (wstr.empty()) return {};
#ifdef _WIN32
            const int len = WideCharToMultiByte(CP_UTF8, 0, wstr.data(), static_cast<int>(wstr.size()), nullptr, 0, nullptr, nullptr);
            if (len <= 0) return {};
            std::string out(static_cast<size_t>(len), '\0');
            WideCharToMultiByte(CP_UTF8, 0, wstr.data(), static_cast<int>(wstr.size()), out.data(), len, nullptr, nullptr);
            return out;
#else
            return std::filesystem::path(wstr).generic_string();
#endif
        }

        std::wstring Utf8ToWide(const std::string& str)
        {
            if (str.empty()) return {};
#ifdef _WIN32
            const int len = MultiByteToWideChar(CP_UTF8, 0, str.data(), static_cast<int>(str.size()), nullptr, 0);
            if (len <= 0) return {};
            std::wstring out(static_cast<size_t>(len), L'\0');
            MultiByteToWideChar(CP_UTF8, 0, str.data(), static_cast<int>(str.size()), out.data(), len);
            return out;
#else
            return std::filesystem::path(str).generic_wstring();
#endif
        }

        void MarkChangedLocked(bool& isDirty, uint64_t& version)
        {
            isDirty = true;
            ++version;
        }
    }

    AssetRegistry::AssetRegistry(std::filesystem::path registryFilePath)
        : m_registryPath(std::move(registryFilePath))
    {
    }

    std::wstring AssetRegistry::NormalizePathKey(const std::filesystem::path& relativePath)
    {
        std::wstring key = relativePath.lexically_normal().generic_wstring();
#ifdef _WIN32
        for (wchar_t& ch : key)
        {
            if (ch >= L'A' && ch <= L'Z')
            {
                ch = static_cast<wchar_t>(ch - L'A' + L'a');
            }
        }
#endif
        return key;
    }

    std::string AssetRegistry::NormalizeSubAssetKey(std::string_view rawKey)
    {
        std::string out;
        out.reserve(rawKey.size());
        for (unsigned char ch : rawKey)
        {
            if (ch >= 'A' && ch <= 'Z')
            {
                out.push_back(static_cast<char>(ch - 'A' + 'a'));
            }
            else if (ch == '\\')
            {
                out.push_back('/');
            }
            else
            {
                out.push_back(static_cast<char>(ch));
            }
        }
        return out;
    }

    bool AssetRegistry::LoadFromDisk()
    {
        std::error_code ec;
        if (!std::filesystem::exists(m_registryPath, ec))
        {
            // Primer arranque del proyecto
            return true;
        }

        std::ifstream file(m_registryPath, std::ios::binary | std::ios::ate);
        if (!file.is_open())
        {
            BR_CORE_ERROR("AssetRegistry: No se pudo abrir '{}'.", WideToUtf8(m_registryPath.wstring()));
            return false;
        }

        const std::streampos endPos = file.tellg();
        if (endPos < static_cast<std::streampos>(kRegistryHeaderSize))
        {
            BR_CORE_ERROR("AssetRegistry: Archivo truncado '{}'.", WideToUtf8(m_registryPath.wstring()));
            return false;
        }

        std::vector<uint8_t> fileBytes(static_cast<size_t>(endPos));
        file.seekg(0, std::ios::beg);
        if (!file.read(reinterpret_cast<char*>(fileBytes.data()), static_cast<std::streamsize>(fileBytes.size())))
        {
            return false;
        }

        auto backupCorrupt = [this]()
        {
            std::filesystem::path corruptPath = m_registryPath;
            corruptPath += L".corrupt";
            std::error_code backupEc;
            std::filesystem::copy_file(
                m_registryPath,
                corruptPath,
                std::filesystem::copy_options::overwrite_existing,
                backupEc);
        };

        BinaryReader reader(fileBytes);
        if (!reader.ValidateHeader(kAssetRegistryMagic, kAssetRegistryVersion))
        {
            BR_CORE_ERROR("AssetRegistry: Magic o version invalida en '{}'. Se genera backup .corrupt.", WideToUtf8(m_registryPath.wstring()));
            backupCorrupt();
            return false;
        }

        uint64_t bodySize = 0;
        uint64_t expectedChecksum = 0;
        if (!reader.Read(bodySize) || !reader.Read(expectedChecksum))
        {
            backupCorrupt();
            return false;
        }

        if (bodySize != static_cast<uint64_t>(fileBytes.size() - kRegistryHeaderSize))
        {
            BR_CORE_ERROR("AssetRegistry: Tamanio de cuerpo inconsistente en '{}'.", WideToUtf8(m_registryPath.wstring()));
            backupCorrupt();
            return false;
        }

        std::span<const uint8_t> bodySpan(fileBytes.data() + kRegistryHeaderSize, static_cast<size_t>(bodySize));
        if (HashBytesFNV1a64(bodySpan) != expectedChecksum)
        {
            BR_CORE_ERROR("AssetRegistry: Checksum corrupto en '{}'. Se genera backup .corrupt.", WideToUtf8(m_registryPath.wstring()));
            backupCorrupt();
            return false;
        }

        // Parseo a estructuras temporales (garantía todo-o-nada)
        BinaryReader bodyReader(bodySpan);
        uint32_t entryCount = 0;
        if (!bodyReader.Read(entryCount))
        {
            backupCorrupt();
            return false;
        }

        AssetTable newTable;
        std::unordered_map<std::wstring, AssetHandle> newPathToHandle;
        std::unordered_map<uint64_t, std::unordered_map<std::string, AssetHandle>> newParentSubMap;
        std::unordered_map<uint64_t, std::vector<AssetHandle>> newParentChildren;

        for (uint32_t i = 0; i < entryCount; ++i)
        {
            uint64_t rawHandle = 0;
            uint32_t rawType = 0;
            uint8_t rawKind = 0;
            std::array<uint8_t, 3> reserved{};
            uint64_t rawParent = 0;
            uint64_t fileSize = 0;
            int64_t writeTicks = 0;
            uint64_t sourceHash = 0;
            std::string relPathUtf8;
            std::string subKey;

            if (!bodyReader.Read(rawHandle) ||
                !bodyReader.Read(rawType) ||
                !bodyReader.Read(rawKind) ||
                !bodyReader.Read(reserved) ||
                !bodyReader.Read(rawParent) ||
                !bodyReader.Read(fileSize) ||
                !bodyReader.Read(writeTicks) ||
                !bodyReader.Read(sourceHash) ||
                !bodyReader.ReadString(relPathUtf8) ||
                !bodyReader.ReadString(subKey))
            {
                backupCorrupt();
                return false;
            }

            if (rawHandle == 0 || static_cast<AssetType>(rawType) == AssetType::None)
            {
                continue;
            }

            const AssetHandle handle = static_cast<AssetHandle>(rawHandle);
            if (newTable.Contains(handle))
            {
                BR_CORE_WARN("AssetRegistry: Handle duplicado {} ignorado al cargar.", rawHandle);
                continue;
            }

            AssetMetadata meta{};
            meta.Handle = handle;
            meta.Type = static_cast<AssetType>(rawType);
            meta.EntryKind = (rawKind == static_cast<uint8_t>(AssetEntryKind::SubAsset))
                ? AssetEntryKind::SubAsset
                : AssetEntryKind::DiskAsset;
            meta.ParentHandle = static_cast<AssetHandle>(rawParent);
            meta.Filename = Utf8ToWide(relPathUtf8);
            meta.SubAssetKey = NormalizeSubAssetKey(subKey);
            meta.FileSize = fileSize;
            meta.LastWriteTimeTicks = writeTicks;
            meta.SourceHash = sourceHash;
            meta.IsLoaded = false;
            meta.IsMemoryOnly = false;
            meta.IsMissing = false;

            if (meta.EntryKind == AssetEntryKind::DiskAsset)
            {
                const std::wstring key = NormalizePathKey(meta.Filename);
                if (key.empty() || newPathToHandle.find(key) != newPathToHandle.end())
                {
                    BR_CORE_WARN("AssetRegistry: Ruta duplicada o vacia ignorada ('{}').", relPathUtf8);
                    continue;
                }
                newPathToHandle[key] = handle;
            }
            else if (meta.ParentHandle != 0 && !meta.SubAssetKey.empty())
            {
                const uint64_t parentId = static_cast<uint64_t>(meta.ParentHandle);
                newParentSubMap[parentId][meta.SubAssetKey] = handle;
                newParentChildren[parentId].push_back(handle);
            }
            else
            {
                continue;
            }

            newTable[handle] = std::move(meta);
        }

        std::unique_lock<std::shared_mutex> lock(m_mutex);
        m_assetTable = std::move(newTable);
        m_pathToHandle = std::move(newPathToHandle);
        m_parentSubAssetMap = std::move(newParentSubMap);
        m_parentToChildren = std::move(newParentChildren);
        m_isDirty = false;
        return true;
    }

    bool AssetRegistry::SaveToDisk(bool force)
    {
        std::vector<uint8_t> bodyBytes;
        uint64_t snapshotVersion = 0;

        {
            std::shared_lock<std::shared_mutex> lock(m_mutex);
            if (!force && !m_isDirty)
            {
                return true;
            }
            snapshotVersion = m_version;

            std::vector<const AssetMetadata*> entries;
            for (const auto& [handle, meta] : m_assetTable)
            {
                if (!meta || meta.IsMemoryOnly)
                {
                    continue;
                }
                entries.push_back(&meta);
            }

            std::sort(entries.begin(), entries.end(), [](const AssetMetadata* a, const AssetMetadata* b)
            {
                return static_cast<uint64_t>(a->Handle) < static_cast<uint64_t>(b->Handle);
            });

            bodyBytes.reserve(entries.size() * 96 + 4);
            BinaryWriter bodyWriter(bodyBytes);
            bodyWriter.Write<uint32_t>(static_cast<uint32_t>(entries.size()));

            const std::array<uint8_t, 3> reserved{};
            for (const AssetMetadata* meta : entries)
            {
                bodyWriter.Write<uint64_t>(static_cast<uint64_t>(meta->Handle));
                bodyWriter.Write<uint32_t>(static_cast<uint32_t>(meta->Type));
                bodyWriter.Write<uint8_t>(static_cast<uint8_t>(meta->EntryKind));
                bodyWriter.WriteBytes(reserved.data(), reserved.size());
                bodyWriter.Write<uint64_t>(static_cast<uint64_t>(meta->ParentHandle));
                bodyWriter.Write<uint64_t>(meta->FileSize);
                bodyWriter.Write<int64_t>(meta->LastWriteTimeTicks);
                bodyWriter.Write<uint64_t>(meta->SourceHash);
                bodyWriter.WriteString(WideToUtf8(NormalizePathKey(meta->Filename)));
                bodyWriter.WriteString(meta->SubAssetKey);
            }
        }

        const uint64_t checksum = HashBytesFNV1a64(bodyBytes);
        std::vector<uint8_t> headerBytes;
        headerBytes.reserve(kRegistryHeaderSize);
        BinaryWriter headerWriter(headerBytes);
        headerWriter.WriteHeader(kAssetRegistryMagic, kAssetRegistryVersion);
        headerWriter.Write<uint64_t>(static_cast<uint64_t>(bodyBytes.size()));
        headerWriter.Write<uint64_t>(checksum);

        std::error_code ec;
        if (m_registryPath.has_parent_path())
        {
            std::filesystem::create_directories(m_registryPath.parent_path(), ec);
        }

        std::filesystem::path tempPath = m_registryPath;
        tempPath += L".tmp";

        {
            std::ofstream out(tempPath, std::ios::binary | std::ios::trunc);
            if (!out.is_open())
            {
                return false;
            }
            out.write(reinterpret_cast<const char*>(headerBytes.data()), static_cast<std::streamsize>(headerBytes.size()));
            out.write(reinterpret_cast<const char*>(bodyBytes.data()), static_cast<std::streamsize>(bodyBytes.size()));
            if (!out.good())
            {
                return false;
            }
        }

        std::filesystem::rename(tempPath, m_registryPath, ec);
        if (ec)
        {
            std::filesystem::remove(tempPath, ec);
            return false;
        }

        std::unique_lock<std::shared_mutex> lock(m_mutex);
        if (m_version == snapshotVersion)
        {
            m_isDirty = false;
        }
        return true;
    }

    void AssetRegistry::BeginReconcile()
    {
        std::unique_lock<std::shared_mutex> lock(m_mutex);
        for (auto& [handle, meta] : m_assetTable)
        {
            if (!meta.IsMemoryOnly && meta.EntryKind == AssetEntryKind::DiskAsset)
            {
                meta.IsMissing = true;
            }
        }
    }

    AssetHandle AssetRegistry::RegisterOrTouchDiskAsset(
        const std::filesystem::path& relativePath,
        AssetType type,
        uint64_t fileSize,
        int64_t lastWriteTimeTicks)
    {
        const std::wstring key = NormalizePathKey(relativePath);
        if (key.empty() || type == AssetType::None)
        {
            return AssetHandle::None;
        }

        std::unique_lock<std::shared_mutex> lock(m_mutex);
        if (auto it = m_pathToHandle.find(key); it != m_pathToHandle.end())
        {
            AssetMetadata& meta = m_assetTable[it->second];
            meta.IsMissing = false;
            if (meta.Type != type)
            {
                meta.Type = type;
                MarkChangedLocked(m_isDirty, m_version);
            }
            if (meta.FileSize != fileSize || meta.LastWriteTimeTicks != lastWriteTimeTicks)
            {
                // El timestamp o tamaño cambió -> SourceHash debe recalcularse contra disco/CookedCache
                meta.FileSize = fileSize;
                meta.LastWriteTimeTicks = lastWriteTimeTicks;
                meta.SourceHash = 0;
                MarkChangedLocked(m_isDirty, m_version);
            }
            return meta.Handle;
        }

        AssetMetadata meta{};
        meta.Handle = GenerateUniqueHandleLocked();
        meta.Type = type;
        meta.EntryKind = AssetEntryKind::DiskAsset;
        meta.Filename = relativePath.lexically_normal().generic_wstring();
        meta.FileSize = fileSize;
        meta.LastWriteTimeTicks = lastWriteTimeTicks;
        meta.IsMissing = false;

        IndexEntryLocked(meta);
        m_assetTable[meta.Handle] = std::move(meta);
        MarkChangedLocked(m_isDirty, m_version);
        return m_pathToHandle[key];
    }

    AssetHandle AssetRegistry::TryRelinkMovedAsset(
        const std::filesystem::path& newRelativePath,
        AssetType type,
        uint64_t fileSize,
        int64_t lastWriteTimeTicks,
        uint64_t contentHash)
    {
        if (contentHash == 0 || type == AssetType::None)
        {
            return AssetHandle::None;
        }

        const std::wstring newKey = NormalizePathKey(newRelativePath);
        std::unique_lock<std::shared_mutex> lock(m_mutex);
        if (m_pathToHandle.find(newKey) != m_pathToHandle.end())
        {
            return m_pathToHandle[newKey];
        }

        AssetHandle uniqueCandidate = AssetHandle::None;
        for (const auto& [handle, meta] : m_assetTable)
        {
            if (meta.IsMissing &&
                meta.EntryKind == AssetEntryKind::DiskAsset &&
                meta.Type == type &&
                meta.FileSize == fileSize &&
                meta.SourceHash == contentHash)
            {
                if (uniqueCandidate != 0)
                {
                    // Ambiguo (dos archivos idénticos desaparecidos); no adivinar
                    return AssetHandle::None;
                }
                uniqueCandidate = handle;
            }
        }

        if (uniqueCandidate == 0)
        {
            return AssetHandle::None;
        }

        AssetMetadata& meta = m_assetTable[uniqueCandidate];
        m_pathToHandle.erase(NormalizePathKey(meta.Filename));
        meta.Filename = newRelativePath.lexically_normal().generic_wstring();
        meta.LastWriteTimeTicks = lastWriteTimeTicks;
        meta.IsMissing = false;
        m_pathToHandle[newKey] = uniqueCandidate;
        MarkChangedLocked(m_isDirty, m_version);
        return uniqueCandidate;
    }

    void AssetRegistry::EndReconcile()
    {
        std::unique_lock<std::shared_mutex> lock(m_mutex);
        for (auto& [handle, meta] : m_assetTable)
        {
            if (meta.IsMissing && meta.EntryKind == AssetEntryKind::DiskAsset)
            {
                BR_CORE_WARN("AssetRegistry: Asset faltante en disco '{}' (Handle={}).", WideToUtf8(meta.Filename), static_cast<uint64_t>(handle));

                if (auto childrenIt = m_parentToChildren.find(static_cast<uint64_t>(handle));
                    childrenIt != m_parentToChildren.end())
                {
                    for (AssetHandle child : childrenIt->second)
                    {
                        if (m_assetTable.Contains(child))
                        {
                            m_assetTable[child].IsMissing = true;
                        }
                    }
                }
            }
        }
    }

    AssetHandle AssetRegistry::RegisterNewAsset(AssetType type, const std::filesystem::path& relativePath)
    {
        return RegisterOrTouchDiskAsset(relativePath, type, 0, 0);
    }

    AssetHandle AssetRegistry::GetOrCreateSubAssetHandle(AssetHandle parentHandle, std::string_view subAssetKey, AssetType type)
    {
        if (parentHandle == 0 || type == AssetType::None)
        {
            return AssetHandle::None;
        }

        const std::string normalizedKey = NormalizeSubAssetKey(subAssetKey);
        const uint64_t parentId = static_cast<uint64_t>(parentHandle);

        std::unique_lock<std::shared_mutex> lock(m_mutex);
        if (auto parentIt = m_parentSubAssetMap.find(parentId); parentIt != m_parentSubAssetMap.end())
        {
            if (auto subIt = parentIt->second.find(normalizedKey); subIt != parentIt->second.end())
            {
                AssetMetadata& existing = m_assetTable[subIt->second];
                existing.IsMissing = false;
                return existing.Handle;
            }
        }

        AssetMetadata meta{};
        meta.Handle = ComputeDeterministicSubHandleLocked(parentHandle, normalizedKey);
        meta.Type = type;
        meta.EntryKind = AssetEntryKind::SubAsset;
        meta.ParentHandle = parentHandle;
        meta.SubAssetKey = normalizedKey;
        meta.IsMissing = false;

        IndexEntryLocked(meta);
        m_assetTable[meta.Handle] = std::move(meta);
        MarkChangedLocked(m_isDirty, m_version);
        return m_parentSubAssetMap[parentId][normalizedKey];
    }

    void AssetRegistry::RegisterMemoryOnlyMetadata(const AssetMetadata& metadata)
    {
        if (metadata.Handle == 0)
        {
            return;
        }
        std::unique_lock<std::shared_mutex> lock(m_mutex);
        AssetMetadata copy = metadata;
        copy.IsMemoryOnly = true;
        copy.IsLoaded = true;
        m_assetTable[copy.Handle] = std::move(copy);
        // No se marca m_isDirty porque no se persiste
    }

    bool AssetRegistry::Contains(AssetHandle handle) const
    {
        std::shared_lock<std::shared_mutex> lock(m_mutex);
        return m_assetTable.Contains(handle);
    }

    AssetHandle AssetRegistry::FindHandleByPath(const std::filesystem::path& relativePath) const
    {
        const std::wstring key = NormalizePathKey(relativePath);
        std::shared_lock<std::shared_mutex> lock(m_mutex);
        auto it = m_pathToHandle.find(key);
        if (it != m_pathToHandle.end())
        {
            return it->second;
        }
        
        return AssetHandle::None;
    }

    bool AssetRegistry::TryGetMetadata(AssetHandle handle, AssetMetadata& outMetadata) const
    {
        std::shared_lock<std::shared_mutex> lock(m_mutex);
        if (!m_assetTable.Contains(handle))
        {
            return false;
        }
        outMetadata = m_assetTable.At(handle); // Si AssetTable solo tiene const operator[] o find, ajustar aquí
        return true;
    }

    AssetMetadata& AssetRegistry::GetMetadataMutableUnsafe(AssetHandle handle)
    {
        std::unique_lock<std::shared_mutex> lock(m_mutex);
        return m_assetTable.Contains(handle) ? m_assetTable[handle] : s_nullMetadata;
    }

    const AssetMetadata& AssetRegistry::GetMetadata(const AssetHandle& handle) const
    {
        std::shared_lock<std::shared_mutex> lock(m_mutex);
        if (m_assetTable.Contains(handle))
        {
            return m_assetTable.At(handle);
        }
        return s_nullMetadata;
    }

    const AssetMetadata& AssetRegistry::GetMetadata(const std::filesystem::path& relativePath) const
    {
        const std::wstring key = NormalizePathKey(relativePath);
        std::shared_lock<std::shared_mutex> lock(m_mutex);
        auto it = m_pathToHandle.find(key);
        if (it != m_pathToHandle.end() && m_assetTable.Contains(it->second))
        {
            return m_assetTable.At(it->second);
        }
        return s_nullMetadata;
    }

    std::vector<AssetHandle> AssetRegistry::GetAllPersistentHandles() const
    {
        std::shared_lock<std::shared_mutex> lock(m_mutex);
        std::vector<AssetHandle> result;
        for (const auto& [handle, meta] : m_assetTable)
        {
            if (meta && !meta.IsMemoryOnly)
            {
                result.push_back(handle);
            }
        }
        return result;
    }

    std::vector<AssetHandle> AssetRegistry::GetSubAssets(AssetHandle parentHandle) const
    {
        std::shared_lock<std::shared_mutex> lock(m_mutex);
        auto it = m_parentToChildren.find(static_cast<uint64_t>(parentHandle));
        return (it != m_parentToChildren.end()) ? it->second : std::vector<AssetHandle>{};
    }

    void AssetRegistry::UpdateSourceInfo(AssetHandle handle, uint64_t fileSize, int64_t lastWriteTimeTicks, uint64_t sourceHash)
    {
        std::unique_lock<std::shared_mutex> lock(m_mutex);
        if (!m_assetTable.Contains(handle))
        {
            return;
        }
        AssetMetadata& meta = m_assetTable[handle];
        if (meta.FileSize != fileSize || meta.LastWriteTimeTicks != lastWriteTimeTicks || meta.SourceHash != sourceHash)
        {
            meta.FileSize = fileSize;
            meta.LastWriteTimeTicks = lastWriteTimeTicks;
            meta.SourceHash = sourceHash;
            MarkChangedLocked(m_isDirty, m_version);
        }
    }

    void AssetRegistry::SetLoadedState(AssetHandle handle, bool isLoaded)
    {
        std::unique_lock<std::shared_mutex> lock(m_mutex);
        if (m_assetTable.Contains(handle))
        {
            m_assetTable[handle].IsLoaded = isLoaded;
        }
    }

    void AssetRegistry::MarkDirty()
    {
        std::unique_lock<std::shared_mutex> lock(m_mutex);
        MarkChangedLocked(m_isDirty, m_version);
    }

    bool AssetRegistry::IsDirty() const
    {
        std::shared_lock<std::shared_mutex> lock(m_mutex);
        return m_isDirty;
    }

    AssetHandle AssetRegistry::GenerateUniqueHandleLocked() const
    {
        AssetHandle handle = AssetHandle::None;
        do
        {
            handle = AssetHandle{}; // Asume tu generador UUID/random de 64-bit
        } while (handle == 0 || m_assetTable.Contains(handle));
        return handle;
    }

    AssetHandle AssetRegistry::ComputeDeterministicSubHandleLocked(AssetHandle parentHandle, std::string_view normalizedKey) const
    {
        std::vector<uint8_t> seedBytes;
        seedBytes.reserve(sizeof(uint64_t) + 1 + normalizedKey.size() + sizeof(uint32_t));

        const uint64_t parentId = static_cast<uint64_t>(parentHandle);
        const auto* pBytes = reinterpret_cast<const uint8_t*>(&parentId);
        seedBytes.insert(seedBytes.end(), pBytes, pBytes + sizeof(uint64_t));
        seedBytes.push_back(static_cast<uint8_t>('|'));
        seedBytes.insert(seedBytes.end(), normalizedKey.begin(), normalizedKey.end());

        const size_t baseSize = seedBytes.size();
        for (uint32_t attempt = 0; ; ++attempt)
        {
            seedBytes.resize(baseSize);
            if (attempt > 0)
            {
                const auto* aBytes = reinterpret_cast<const uint8_t*>(&attempt);
                seedBytes.insert(seedBytes.end(), aBytes, aBytes + sizeof(uint32_t));
            }

            uint64_t raw = HashBytesFNV1a64(seedBytes);
            if (raw == 0) raw = 1;

            const AssetHandle candidate = static_cast<AssetHandle>(raw);
            if (!m_assetTable.Contains(candidate))
            {
                return candidate;
            }
        }
    }

    void AssetRegistry::IndexEntryLocked(const AssetMetadata& meta)
    {
        if (meta.EntryKind == AssetEntryKind::DiskAsset)
        {
            m_pathToHandle[NormalizePathKey(meta.Filename)] = meta.Handle;
        }
        else if (meta.ParentHandle != 0 && !meta.SubAssetKey.empty())
        {
            const uint64_t parentId = static_cast<uint64_t>(meta.ParentHandle);
            m_parentSubAssetMap[parentId][meta.SubAssetKey] = meta.Handle;
            m_parentToChildren[parentId].push_back(meta.Handle);
        }
    }
}
