#include "brpch.h"
#include "LogSinks.h"

#include <cstdio>

#if defined(BR_PLATFORM_WINDOWS)
	#ifndef WIN32_LEAN_AND_MEAN
		#define WIN32_LEAN_AND_MEAN
	#endif
	#ifndef NOMINMAX
		#define NOMINMAX
	#endif
	#include <windows.h>
	#include <io.h>
#else
	#include <unistd.h>
#endif

namespace Bruno
{
	namespace
	{
		bool EnableAnsiForStream(FILE* stream) noexcept
		{
		#if defined(BR_PLATFORM_WINDOWS)
			const int fd = _fileno(stream);
			if (fd < 0 || !_isatty(fd))
				return false;

			HANDLE handle = reinterpret_cast<HANDLE>(_get_osfhandle(fd));
			if (handle == INVALID_HANDLE_VALUE)
				return false;

			DWORD mode = 0;
			if (!::GetConsoleMode(handle, &mode))
				return false;

			if ((mode & ENABLE_VIRTUAL_TERMINAL_PROCESSING) == 0)
			{
				if (!::SetConsoleMode(handle, mode | ENABLE_VIRTUAL_TERMINAL_PROCESSING))
					return false;
			}
			return true;
		#else
			return ::isatty(::fileno(stream)) != 0;
		#endif
		}

		constexpr std::string_view GetAnsiColor(LogLevel level) noexcept
		{
			switch (level)
			{
			case LogLevel::Trace: return "\x1b[90m";    // Gris
			case LogLevel::Debug: return "\x1b[36m";    // Cian
			case LogLevel::Info:  return "\x1b[32m";    // Verde
			case LogLevel::Warn:  return "\x1b[33m";    // Amarillo
			case LogLevel::Error: return "\x1b[31m";    // Rojo
			case LogLevel::Fatal: return "\x1b[97;41m"; // Blanco sobre rojo
			default:              return "\x1b[0m";
			}
		}
	}

	// =========================================================================
	// ConsoleSink
	// =========================================================================
	ConsoleSink::ConsoleSink(bool enableColors)
	{
		if (enableColors)
		{
			m_useColorsOut = EnableAnsiForStream(stdout);
			m_useColorsErr = EnableAnsiForStream(stderr);
		}
	}

	void ConsoleSink::Write(const LogRecord& record)
	{
		const bool isErr = (record.Level >= LogLevel::Warn);
		FILE* target = isErr ? stderr : stdout;
		const bool useColors = isErr ? m_useColorsErr : m_useColorsOut;

		thread_local std::string line;
		line.clear();

		if (useColors)
		{
			line.append(GetAnsiColor(record.Level));
		}

		FormatLogRecord(record, line, /*includeSourceLocation=*/true, /*msvcClickableFormat=*/false);

		if (useColors)
		{
			// Cerrar color ANSI antes del salto de línea evita teñir toda la fila en Fatal
			if (!line.empty() && line.back() == '\n')
				line.pop_back();
			line.append("\x1b[0m\n");
		}

		std::fwrite(line.data(), 1, line.size(), target);
	}

	void ConsoleSink::Flush()
	{
		std::fflush(stdout);
		std::fflush(stderr);
	}

	// =========================================================================
	// FileSink
	// =========================================================================
	FileSink::FileSink(
		const std::filesystem::path& filepath,
		bool append,
		size_t bufferSizeBytes)
	{
		std::error_code ec;
		const auto parent = filepath.parent_path();
		if (!parent.empty())
		{
			std::filesystem::create_directories(parent, ec);
		}

		if (bufferSizeBytes > 0)
		{
			m_buffer.resize(bufferSizeBytes);
			m_stream.rdbuf()->pubsetbuf(
				m_buffer.data(),
				static_cast<std::streamsize>(m_buffer.size()));
		}

		const std::ios_base::openmode mode =
			std::ios::out | std::ios::binary | (append ? std::ios::app : std::ios::trunc);
		m_stream.open(filepath, mode);
	}

	FileSink::~FileSink()
	{
		if (m_stream.is_open())
		{
			m_stream.flush();
			m_stream.close();
		}
	}

	void FileSink::Write(const LogRecord& record)
	{
		if (!m_stream.is_open())
			return;

		thread_local std::string line;
		line.clear();
		FormatLogRecord(record, line, /*includeSourceLocation=*/true, /*msvcClickableFormat=*/false);
		m_stream.write(line.data(), static_cast<std::streamsize>(line.size()));
	}

	void FileSink::Flush()
	{
		if (m_stream.is_open())
			m_stream.flush();
	}

	// =========================================================================
	// DebugOutputSink
	// =========================================================================
	DebugOutputSink::DebugOutputSink(bool onlyWhenDebuggerAttached)
		: m_onlyWhenDebuggerAttached(onlyWhenDebuggerAttached)
	{
	}

	void DebugOutputSink::Write(const LogRecord& record)
	{
	#if defined(BR_PLATFORM_WINDOWS)
		if (m_onlyWhenDebuggerAttached && !::IsDebuggerPresent())
			return;

		thread_local std::string line;
		line.clear();
		// Formato "ruta(línea):" navegable con doble clic en la ventana Output de VS/Rider
		FormatLogRecord(record, line, /*includeSourceLocation=*/true, /*msvcClickableFormat=*/true);
		::OutputDebugStringA(line.c_str());
	#else
		(void)record;
	#endif
	}
}