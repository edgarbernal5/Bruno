#pragma once

#include "Bruno/Core/Logging/LogTypes.h"
#include <format>
#include <memory>

namespace Bruno
{
    class Logger
    {
    public:
        explicit Logger(std::string_view category, bool async = true);
        ~Logger(); // Definido en Logger.cpp (evita C2027 por tipo incompleto en unique_ptr)

        Logger(const Logger&) = delete;
        Logger& operator=(const Logger&) = delete;
        Logger(Logger&&) = delete;
        Logger& operator=(Logger&&) = delete;

        void AddSink(std::unique_ptr<ISink> sink);
        void SetMinLevel(LogLevel level) noexcept;
        [[nodiscard]] LogLevel GetMinLevel() const noexcept;
        [[nodiscard]] bool ShouldLog(LogLevel level) const noexcept;

        void WriteFormatted(
            LogLevel level,
            const std::source_location& loc,
            std::string_view fmt,
            std::format_args args,
            bool bypassFilter = false);

        void Flush();

    private:
        struct Impl;
        std::unique_ptr<Impl> m_impl;
    };
}