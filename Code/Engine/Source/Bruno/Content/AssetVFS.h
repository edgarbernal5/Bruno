#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

#include "AssetHandle.h"

namespace Bruno
{
    [[nodiscard]] inline AssetHandle MakeEngineAssetHandle(std::wstring_view canonicalVirtualPath) noexcept
    {
        constexpr uint64_t kPrime = 1099511628211ULL;
        uint64_t hash = 14695981039346656037ULL;

        constexpr std::string_view kDomain = "BRUNO_ENGINE_ASSET:";
        for (char ch : kDomain)
        {
            hash ^= static_cast<uint8_t>(ch);
            hash *= kPrime;
        }

        for (wchar_t ch : canonicalVirtualPath)
        {
            const uint64_t v = static_cast<uint64_t>(ch);
            hash ^= (v & 0xFFULL);
            hash *= kPrime;
            hash ^= ((v >> 8) & 0xFFULL);
            hash *= kPrime;
        }

        return AssetHandle((hash == 0ULL) ? 1ULL : hash);
    }
    
    enum class AssetMount : uint8_t
    {
        Game,
        Engine
    };

    class AssetVFS
    {
    public:
        inline static constexpr std::wstring_view kGamePrefix            = L"game/";
        inline static constexpr std::wstring_view kEnginePrefix          = L"engine/";
        inline static constexpr std::wstring_view kEngineOverrideFolder  = L"EngineOverrides";

        void Configure(
            std::filesystem::path projectAssetsDir,
            std::filesystem::path engineContentDir,
            bool allowEngineWrites = false);

        // Normaliza '\' -> '/', colapsa ".." y convierte a minúsculas preservando el prefijo ("engine/" o "game/").
        [[nodiscard]] static std::wstring CanonicalizeVirtualPath(std::wstring_view rawPath);

        // Convierte una ruta virtual en la ruta física real aplicando precedencia:
        // para "engine/..." revisa primero <ProjectAssets>/EngineOverrides/... y luego <EngineContentDir>/...
        [[nodiscard]] std::optional<std::filesystem::path> ResolvePhysicalPath(
            std::wstring_view virtualPath,
            bool* outIsOverridden = nullptr) const;

        // Convierte una ruta física absoluta en ruta virtual dentro del mount indicado.
        [[nodiscard]] std::optional<std::wstring> ToVirtualPath(
            const std::filesystem::path& physicalPath,
            AssetMount mount) const;

        [[nodiscard]] bool IsWritable(std::wstring_view virtualPath) const;
        [[nodiscard]] bool IsEnginePath(std::wstring_view virtualPath) const;
        [[nodiscard]] static AssetMount GetMountFromVirtualPath(std::wstring_view virtualPath);

        [[nodiscard]] const std::filesystem::path& GetProjectAssetsDir() const noexcept { return m_projectAssetsDir; }
        [[nodiscard]] const std::filesystem::path& GetEngineContentDir() const noexcept { return m_engineContentDir; }
        [[nodiscard]] const std::filesystem::path& GetEngineOverrideDir() const noexcept { return m_engineOverrideDir; }

    private:
        [[nodiscard]] static std::optional<std::filesystem::path> ExtractSafeSubPath(
            std::wstring_view canonicalVirtualPath,
            std::wstring_view prefix);

        std::filesystem::path m_projectAssetsDir;
        std::filesystem::path m_engineContentDir;
        std::filesystem::path m_engineOverrideDir;
        bool m_allowEngineWrites = false;
    };
}
