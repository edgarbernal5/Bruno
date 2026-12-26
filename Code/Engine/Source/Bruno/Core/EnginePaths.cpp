#include "brpch.h"
#include "EnginePaths.h"

#include <cwctype>
#include <system_error>

namespace Bruno
{
    namespace
    {
        bool EqualsIgnoreCase(std::wstring_view a, std::wstring_view b) noexcept
        {
            if (a.size() != b.size())
            {
                return false;
            }
            for (size_t i = 0; i < a.size(); ++i)
            {
                if (std::towlower(static_cast<wint_t>(a[i])) !=
                    std::towlower(static_cast<wint_t>(b[i])))
                {
                    return false;
                }
            }
            return true;
        }

        bool IsExistingDir(const std::filesystem::path& path)
        {
            std::error_code ec;
            return !path.empty() && std::filesystem::is_directory(path, ec) && !ec;
        }

        bool IsExistingFile(const std::filesystem::path& path)
        {
            std::error_code ec;
            return !path.empty() && std::filesystem::is_regular_file(path, ec) && !ec;
        }

        std::filesystem::path NormalizeAbsolute(const std::filesystem::path& path)
        {
            if (path.empty())
            {
                return {};
            }

            std::error_code ec;
            const std::filesystem::path absPath = std::filesystem::absolute(path, ec);
            if (ec)
            {
                return path.lexically_normal();
            }

            const std::filesystem::path canonical = std::filesystem::weakly_canonical(absPath, ec);
            return ec ? absPath.lexically_normal() : canonical.lexically_normal();
        }

        bool IsValidEngineContentDir(const std::filesystem::path& candidate)
        {
            return IsExistingDir(candidate) && IsExistingDir(candidate / L"Shaders");
        }

        std::filesystem::path TryResolveContentFromBase(const std::filesystem::path& base)
        {
            if (base.empty())
            {
                return {};
            }
            if (IsValidEngineContentDir(base))
            {
                return NormalizeAbsolute(base);
            }
            const std::filesystem::path engineContent = base / L"Engine" / L"Content";
            if (IsValidEngineContentDir(engineContent))
            {
                return NormalizeAbsolute(engineContent);
            }
            const std::filesystem::path directContent = base / L"Content";
            if (IsValidEngineContentDir(directContent))
            {
                return NormalizeAbsolute(directContent);
            }
            return {};
        }

        std::filesystem::path FindEngineContentDir(
            const std::filesystem::path& exeDir,
            const std::optional<std::filesystem::path>& engineDirOverride)
        {
            // 1. Flag explícito (--engine-dir=...)
            if (engineDirOverride.has_value())
            {
                if (auto found = TryResolveContentFromBase(*engineDirOverride); !found.empty())
                {
                    return found;
                }
            }

            // 2. Variable de entorno opcional (CI / herramientas externas)
            if (auto envDir = GetEnvironmentVariablePath(L"BRUNO_ENGINE_DIR"); envDir.has_value())
            {
                if (auto found = TryResolveContentFromBase(*envDir); !found.empty())
                {
                    return found;
                }
            }

            // 3. Layout distribuido/instalado junto al ejecutable
            if (!exeDir.empty())
            {
                if (auto found = TryResolveContentFromBase(exeDir); !found.empty())
                {
                    return found;
                }

                // 4. Layout de desarrollo: subir desde bin/ buscando el marcador o Content/Shaders
                constexpr int kMaxParentSteps = 10;
                std::filesystem::path cursor = exeDir;
                for (int step = 0; step < kMaxParentSteps; ++step)
                {
                    if (IsExistingFile(cursor / L".bruno-engine-root"))
                    {
                        if (auto found = TryResolveContentFromBase(cursor); !found.empty())
                        {
                            return found;
                        }
                    }

                    if (auto found = TryResolveContentFromBase(cursor); !found.empty())
                    {
                        return found;
                    }

                    const std::filesystem::path parent = cursor.parent_path();
                    if (parent.empty() || parent == cursor)
                    {
                        break;
                    }
                    cursor = parent;
                }
            }

            return {};
        }
    }

    EnginePaths EnginePaths::Resolve(
        const std::filesystem::path& projectPath,
        const std::optional<std::filesystem::path>& engineDirOverride)
    {
        EnginePaths result{};
        result.ExecutableDir = NormalizeAbsolute(GetExecutableDirectory());
        result.EngineContentDir = FindEngineContentDir(result.ExecutableDir, engineDirOverride);

        if (!projectPath.empty())
        {
            std::filesystem::path normalizedProject = NormalizeAbsolute(projectPath);

            // Retrocompatibilidad: si un call site antiguo pasó "<Proyecto>/Assets" en lugar de "<Proyecto>"
            if (EqualsIgnoreCase(normalizedProject.filename().wstring(), L"assets") &&
                IsExistingDir(normalizedProject.parent_path() / L"Library"))
            {
                normalizedProject = normalizedProject.parent_path();
            }

            result.ProjectRoot = normalizedProject;
            result.ProjectAssetsDir = normalizedProject / L"Assets";
            result.ProjectLibraryDir = normalizedProject / L"Library";
        }

        if (result.EngineContentDir.empty())
        {
            BR_CORE_ERROR("EnginePaths: No se encontro EngineContentDir (esperado Content/Shaders o --engine-dir).");
        }
        if (!IsExistingDir(result.ProjectAssetsDir))
        {
            BR_CORE_ERROR("EnginePaths: No existe la carpeta obligatoria Assets en '{}'.",
                result.ProjectRoot.string());
        }
        if (!IsExistingDir(result.ProjectLibraryDir))
        {
            BR_CORE_ERROR("EnginePaths: No existe la carpeta obligatoria Library en '{}'.",
                result.ProjectRoot.string());
        }

        return result;
    }
}
