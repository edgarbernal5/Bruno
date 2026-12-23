#pragma once

#include "Logger.h"

namespace Bruno
{
	class Log
	{
	public:
		static void Initialize();
		static void Shutdown();
		static void Flush();

		[[nodiscard]] static Logger* GetCoreLogger() noexcept { return s_coreLogger.get(); }

		[[nodiscard]] static bool ShouldLogCore(LogLevel level) noexcept
		{
			return s_coreLogger && s_coreLogger->ShouldLog(level);
		}

		template<typename... Args>
		static void WriteCore(
			LogLevel level,
			std::source_location loc,
			std::format_string<Args...> fmt,
			Args&&... args)
		{
			if (s_coreLogger)
			{
				// args... son lvalues aquí: requerido por std::make_format_args en C++20
				s_coreLogger->WriteFormatted(
					level, loc, fmt.get(), std::make_format_args(args...));
			}
		}

		template<typename... Args>
		static void PrintAssertMessage(
			std::source_location loc,
			std::format_string<Args...> fmt,
			Args&&... args)
		{
			if (s_coreLogger)
			{
				// WriteFormatted hace Flush() automático al ser LogLevel::Fatal
				s_coreLogger->WriteFormatted(
					LogLevel::Fatal, loc, fmt.get(), std::make_format_args(args...));
			}
		}

		static void PrintAssertMessage(std::source_location loc)
		{
			if (s_coreLogger)
			{
				s_coreLogger->WriteFormatted(
					LogLevel::Fatal, loc, "Assertion failed.", std::make_format_args());
			}
		}
		
		static void WriteAssertMessage(
			const std::source_location& loc,
			std::string_view message) noexcept;
	private:
		static std::unique_ptr<Logger> s_coreLogger;
	};
}

#ifndef BR_COMPILE_LOG_LEVEL
	#ifdef BR_DEBUG
		#define BR_COMPILE_LOG_LEVEL 0 // Trace en Debug
	#else
		#define BR_COMPILE_LOG_LEVEL 2 // Info en Release/Dist
	#endif
#endif

#define BR_CORE_LOG(level, ...)                                                \
	do {                                                                       \
		const ::Bruno::LogLevel brLogLevel_ = (level);                         \
		if (::Bruno::Log::ShouldLogCore(brLogLevel_)) {                        \
			::Bruno::Log::WriteCore(                                           \
				brLogLevel_, std::source_location::current(), __VA_ARGS__);    \
		}                                                                      \
	} while (false)

#if BR_COMPILE_LOG_LEVEL <= 0
	#define BR_CORE_TRACE(...) BR_CORE_LOG(::Bruno::LogLevel::Trace, __VA_ARGS__)
#else
	#define BR_CORE_TRACE(...) ((void)0)
#endif

#if BR_COMPILE_LOG_LEVEL <= 1
	#define BR_CORE_DEBUG(...) BR_CORE_LOG(::Bruno::LogLevel::Debug, __VA_ARGS__)
#else
	#define BR_CORE_DEBUG(...) ((void)0)
#endif

#if BR_COMPILE_LOG_LEVEL <= 2
	#define BR_CORE_INFO(...)  BR_CORE_LOG(::Bruno::LogLevel::Info, __VA_ARGS__)
#else
	#define BR_CORE_INFO(...)  ((void)0)
#endif

#if BR_COMPILE_LOG_LEVEL <= 3
	#define BR_CORE_WARN(...)  BR_CORE_LOG(::Bruno::LogLevel::Warn, __VA_ARGS__)
#else
	#define BR_CORE_WARN(...)  ((void)0)
#endif

#if BR_COMPILE_LOG_LEVEL <= 4
	#define BR_CORE_ERROR(...) BR_CORE_LOG(::Bruno::LogLevel::Error, __VA_ARGS__)
#else
	#define BR_CORE_ERROR(...) ((void)0)
#endif

#define BR_CORE_FATAL(...) BR_CORE_LOG(::Bruno::LogLevel::Fatal, __VA_ARGS__)

// Ejemplo de asserts modernos compatibles con el preprocesador estándar de MSVC
#if defined(BR_DEBUG)
	#define BR_ASSERT_MSG(expr, ...)                                           \
		do {                                                                   \
			if (!(expr)) {                                                     \
				::Bruno::Log::PrintAssertMessage(                              \
					std::source_location::current(), __VA_ARGS__);             \
				__debugbreak();                                                \
			}                                                                  \
		} while (false)
#else
	#define BR_ASSERT_MSG(expr, ...) ((void)0)
#endif