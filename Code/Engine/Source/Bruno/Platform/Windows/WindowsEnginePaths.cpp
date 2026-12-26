#include "brpch.h"
#include "Bruno/Core/EnginePaths.h"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#include <algorithm>
#include <string>
#endif

namespace Bruno
{
    std::filesystem::path GetExecutableDirectory()
    {
#ifdef _WIN32
        constexpr size_t kMaxWinPathLen = 32768u;
        std::wstring buffer(512u, L'\0');

        for (;;)
        {
            const DWORD copied = ::GetModuleFileNameW(
                nullptr,
                buffer.data(),
                static_cast<DWORD>(buffer.size()));

            if (copied == 0u)
            {
                return {};
            }

            // copied no incluye el null terminator cuando la ruta entra completa
            if (copied < buffer.size())
            {
                buffer.resize(static_cast<size_t>(copied));
                return std::filesystem::path(buffer).parent_path().lexically_normal();
            }

            if (buffer.size() >= kMaxWinPathLen || ::GetLastError() != ERROR_INSUFFICIENT_BUFFER)
            {
                return {};
            }

            buffer.resize((std::min)(buffer.size() * 2u, kMaxWinPathLen));
        }
#else
        return {};
#endif
    }

    std::optional<std::filesystem::path> GetEnvironmentVariablePath(std::wstring_view name)
    {
#ifdef _WIN32
        if (name.empty())
        {
            return std::nullopt;
        }

        const std::wstring key(name);
        const DWORD required = ::GetEnvironmentVariableW(key.c_str(), nullptr, 0u);
        if (required == 0u)
        {
            return std::nullopt;
        }

        std::wstring value(static_cast<size_t>(required), L'\0');
        const DWORD written = ::GetEnvironmentVariableW(key.c_str(), value.data(), required);
        if (written == 0u || written >= required)
        {
            return std::nullopt;
        }

        value.resize(static_cast<size_t>(written));
        return std::filesystem::path(value).lexically_normal();
#else
        (void)name;
        return std::nullopt;
#endif
    }
}
