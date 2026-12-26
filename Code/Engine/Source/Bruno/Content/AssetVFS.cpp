#include "brpch.h"
#include "AssetVFS.h"

#include <cwctype>

namespace Bruno
{
    std::wstring AssetVFS::CanonicalizeVirtualPath(std::wstring_view rawPath)
    {
        if (rawPath.empty()) return {};

        std::wstring norm = std::filesystem::path(rawPath).lexically_normal().generic_wstring();
        while (norm.starts_with(L"./"))
        {
            norm.erase(0, 2);
        }
        while (norm.starts_with(L'/'))
        {
            norm.erase(0, 1);
        }

        for (wchar_t& ch : norm)
        {
            if (ch == L'\\') ch = L'/';
            else ch = static_cast<wchar_t>(std::towlower(ch));
        }

        // Compatibilidad si alguien pasa "assets/..." sin prefijo virtual explícito
        constexpr std::wstring_view kLegacyAssets = L"assets/";
        if (norm.starts_with(kLegacyAssets))
        {
            norm.erase(0, kLegacyAssets.size());
            norm.insert(0, kGamePrefix);
        }
        return norm;
    }

    std::optional<std::filesystem::path> AssetVFS::ExtractSafeSubPath(
        std::wstring_view canonicalVirtualPath,
        std::wstring_view prefix)
    {
        if (!canonicalVirtualPath.starts_with(prefix))
        {
            return std::nullopt;
        }

        std::filesystem::path rel(canonicalVirtualPath.substr(prefix.size()));
        rel = rel.lexically_normal();
        if (rel.empty() || rel.is_absolute())
        {
            return std::nullopt;
        }

        const std::wstring first = rel.begin()->wstring();
        if (first == L"." || first == L"..")
        {
            return std::nullopt;
        }
        return rel;
    }

    void AssetVFS::Configure(
        std::filesystem::path projectAssetsDir,
        std::filesystem::path engineContentDir,
        bool allowEngineWrites)
    {
        m_projectAssetsDir  = std::move(projectAssetsDir);
        m_engineContentDir  = std::move(engineContentDir);
        m_engineOverrideDir = m_projectAssetsDir / kEngineOverrideFolder;
        m_allowEngineWrites = allowEngineWrites;
    }

    std::optional<std::filesystem::path> AssetVFS::ResolvePhysicalPath(
        std::wstring_view virtualPath,
        bool* outIsOverridden) const
    {
        if (outIsOverridden) *outIsOverridden = false;

        const std::wstring canonical = CanonicalizeVirtualPath(virtualPath);
        if (auto engineRel = ExtractSafeSubPath(canonical, kEnginePrefix))
        {
            std::error_code ec;
            const std::filesystem::path overridePath = m_engineOverrideDir / *engineRel;
            if (!m_engineOverrideDir.empty() &&
                std::filesystem::is_regular_file(overridePath, ec) && !ec)
            {
                if (outIsOverridden) *outIsOverridden = true;
                return overridePath;
            }

            if (!m_engineContentDir.empty())
            {
                return m_engineContentDir / *engineRel;
            }
            return std::nullopt;
        }

        if (auto gameRel = ExtractSafeSubPath(canonical, kGamePrefix))
        {
            return m_projectAssetsDir / *gameRel;
        }

        return std::nullopt;
    }

    std::optional<std::wstring> AssetVFS::ToVirtualPath(
        const std::filesystem::path& physicalPath,
        AssetMount mount) const
    {
        const std::filesystem::path& root = (mount == AssetMount::Engine)
            ? m_engineContentDir
            : m_projectAssetsDir;
        if (root.empty()) return std::nullopt;

        std::error_code ec;
        std::filesystem::path rel = std::filesystem::relative(physicalPath, root, ec).lexically_normal();
        if (ec || rel.empty() || rel.is_absolute() || *rel.begin() == L"." || *rel.begin() == L"..")
        {
            return std::nullopt;
        }

        const std::wstring_view prefix = (mount == AssetMount::Engine) ? kEnginePrefix : kGamePrefix;
        return CanonicalizeVirtualPath(std::wstring(prefix) + rel.generic_wstring());
    }

    bool AssetVFS::IsEnginePath(std::wstring_view virtualPath) const
    {
        return CanonicalizeVirtualPath(virtualPath).starts_with(kEnginePrefix);
    }

    AssetMount AssetVFS::GetMountFromVirtualPath(std::wstring_view virtualPath)
    {
        return CanonicalizeVirtualPath(virtualPath).starts_with(kEnginePrefix)
            ? AssetMount::Engine
            : AssetMount::Game;
    }

    bool AssetVFS::IsWritable(std::wstring_view virtualPath) const
    {
        return !IsEnginePath(virtualPath) || m_allowEngineWrites;
    }
}
