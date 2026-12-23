#pragma once

#include "LogTypes.h"
#include <filesystem>
#include <fstream>
#include <vector>

namespace Bruno
{
    class ConsoleSink final : public ISink
    {
    public:
        explicit ConsoleSink(bool enableColors = true);
        ~ConsoleSink() override = default;

        void Write(const LogRecord& record) override;
        void Flush() override;

    private:
        bool m_useColorsOut = false;
        bool m_useColorsErr = false;
    };

    class FileSink final : public ISink
    {
    public:
        explicit FileSink(
            const std::filesystem::path& filepath,
            bool append = false,
            size_t bufferSizeBytes = 64 * 1024);
        ~FileSink() override;

        FileSink(const FileSink&) = delete;
        FileSink& operator=(const FileSink&) = delete;
        FileSink(FileSink&&) = delete;
        FileSink& operator=(FileSink&&) = delete;

        [[nodiscard]] bool IsOpen() const noexcept { return m_stream.is_open(); }

        void Write(const LogRecord& record) override;
        void Flush() override;

    private:
        // Declarado ANTES de m_stream para destruir el stream antes de liberar el buffer
        std::vector<char> m_buffer;
        std::ofstream m_stream;
    };

    class DebugOutputSink final : public ISink
    {
    public:
        explicit DebugOutputSink(bool onlyWhenDebuggerAttached = false);
        ~DebugOutputSink() override = default;

        void Write(const LogRecord& record) override;

    private:
        bool m_onlyWhenDebuggerAttached = false;
    };
}