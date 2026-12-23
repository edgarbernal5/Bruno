#pragma once

#include <chrono>
#include <cstdint>
#include <source_location>
#include <string>
#include <string_view>

namespace Bruno
{
    enum class LogLevel : uint8_t
    {
        Trace = 0,
        Debug,
        Info,
        Warn,
        Error,
        Fatal,
        Off
    };

    [[nodiscard]] constexpr std::string_view ToString(LogLevel level) noexcept
    {
        switch (level)
        {
        case LogLevel::Trace: return "Trace";
        case LogLevel::Debug: return "Debug";
        case LogLevel::Info:  return "Info";
        case LogLevel::Warn:  return "Warn";
        case LogLevel::Error: return "Error";
        case LogLevel::Fatal: return "Fatal";
        default:              return "Off";
        }
    }

    [[nodiscard]] constexpr std::string_view ExtractFileName(std::string_view path) noexcept
    {
        const size_t pos = path.find_last_of("/\\");
        return (pos == std::string_view::npos) ? path : path.substr(pos + 1);
    }

    struct LogRecord
    {
        LogLevel Level = LogLevel::Info;
        std::chrono::system_clock::time_point Timestamp{};
        uint64_t ThreadId = 0;
        std::source_location Location{};
        std::string_view Category;
        std::string Message;
    };

    class ISink
    {
    public:
        virtual ~ISink() = default;
        virtual void Write(const LogRecord& record) = 0;
        virtual void Flush() {}
    };

    // Helpers implementados en Logger.cpp (mantienen <windows.h> fuera de headers)
    [[nodiscard]] uint64_t GetCurrentOSThreadId() noexcept;

    void FormatLogRecord(
        const LogRecord& record,
        std::string& out,
        bool includeSourceLocation,
        bool msvcClickableFormat);
    
    void WriteEmergencyRecord(const LogRecord& record) noexcept;
}