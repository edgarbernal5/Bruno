#pragma once

namespace Bruno
{
    enum class TargetPlatform : uint8_t
    {
        Default = 0, // Solo para lógica interna / fallback
        Windows = 1,
        Linux   = 2,
        Android = 3
    };
    
    [[nodiscard]] constexpr std::string_view ToString(TargetPlatform platform) noexcept
    {
        switch (platform)
        {
        case TargetPlatform::Windows: return "windows";
        case TargetPlatform::Linux:   return "linux";
        case TargetPlatform::Android: return "android";
        default:                      return "default";
        }
    }

    // Devuelve la plataforma del build actual (aislando macros en un único archivo)
    [[nodiscard]] consteval TargetPlatform GetHostTargetPlatform() noexcept
    {
#if defined(_WIN32)
        return TargetPlatform::Windows;
#elif defined(__ANDROID__)
        return TargetPlatform::Android;
#elif defined(__linux__)
        return TargetPlatform::Linux;
#else
        return TargetPlatform::Default;
#endif
    }
}