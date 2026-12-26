#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

namespace Bruno
{
    struct EnginePaths
    {
        std::filesystem::path ExecutableDir;
        std::filesystem::path EngineContentDir;
        std::filesystem::path ProjectRoot;
        std::filesystem::path ProjectAssetsDir;
        std::filesystem::path ProjectLibraryDir;

        // Resuelve las raíces ancladas al binario (NUNCA a std::filesystem::current_path()).
        [[nodiscard]] static EnginePaths Resolve(
            const std::filesystem::path& projectPath,
            const std::optional<std::filesystem::path>& engineDirOverride = std::nullopt);

        [[nodiscard]] bool IsValid() const noexcept
        {
            return !ExecutableDir.empty() &&
                   !EngineContentDir.empty() &&
                   !ProjectRoot.empty() &&
                   !ProjectAssetsDir.empty() &&
                   !ProjectLibraryDir.empty();
        }
    };

    // Implementadas exclusivamente en Platform/Windows/WindowsEnginePaths.cpp
    [[nodiscard]] std::filesystem::path GetExecutableDirectory();
    [[nodiscard]] std::optional<std::filesystem::path> GetEnvironmentVariablePath(std::wstring_view name);
}