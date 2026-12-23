#pragma once

#include "Bruno/Core/Log.h"

#include <cstdlib>

#if BR_PLATFORM_WINDOWS
	#if defined(_MSC_VER)
		#include <intrin.h>
		#define BR_DEBUG_BREAK __debugbreak()
	#else
		#define BR_DEBUG_BREAK __builtin_debugtrap()
	#endif
#elif defined(__clang__)
	#define BR_DEBUG_BREAK __builtin_debugtrap()
#else
	#include <csignal>
	#define BR_DEBUG_BREAK ::std::raise(SIGTRAP)
#endif

namespace Bruno
{
	enum class AssertAction : uint8_t
	{
		Break = 0,
		Continue,
		IgnoreAlways,
		Abort
	};

	using AssertHandlerFn = AssertAction(*)(
		const std::source_location& loc,
		std::string_view expression,
		std::string_view message);

	namespace Assert
	{
		// Hook opcional para Editor/Berta (Engine nunca depende de Berta)
		void SetHandler(AssertHandlerFn handler) noexcept;
		void ClearIgnored() noexcept;

		[[nodiscard]] AssertAction ReportFailureV(
			const std::source_location& loc,
			std::string_view expression,
			std::string_view fmt,
			std::format_args args) noexcept;

		[[nodiscard]] inline AssertAction ReportFailure(
			const std::source_location& loc,
			std::string_view expression) noexcept
		{
			return ReportFailureV(loc, expression, {}, std::make_format_args());
		}

		template<typename... Args>
		[[nodiscard]] inline AssertAction ReportFailure(
			const std::source_location& loc,
			std::string_view expression,
			std::format_string<Args...> fmt,
			Args&&... args) noexcept
		{
			// args... son lvalues aquí: requerido por std::make_format_args en C++20
			return ReportFailureV(loc, expression, fmt.get(), std::make_format_args(args...));
		}
	}
}

#define BR_ASSERT_DISPATCH(exprStr, ...)                                        \
	do {                                                                        \
		const ::Bruno::AssertAction brAssertAction_ =                           \
			::Bruno::Assert::ReportFailure(                                     \
				::std::source_location::current(),                              \
				exprStr __VA_OPT__(,) __VA_ARGS__);                             \
		if (brAssertAction_ == ::Bruno::AssertAction::Abort) {                  \
			::std::abort();                                                     \
		} else if (brAssertAction_ == ::Bruno::AssertAction::Break) {           \
			BR_DEBUG_BREAK;                                                     \
		}                                                                       \
	} while (false)

#if BR_DEBUG
	#define BR_ASSERT(expression, ...)                                          \
		do {                                                                    \
			if (!(expression)) [[unlikely]] {                                   \
				BR_ASSERT_DISPATCH(#expression __VA_OPT__(,) __VA_ARGS__);      \
			}                                                                   \
		} while (false)

	#define BR_ASSERT_ERROR(...)                                                \
		do {                                                                    \
			BR_ASSERT_DISPATCH("" __VA_OPT__(,) __VA_ARGS__);                   \
		} while (false)

	#define BR_VERIFY(expression, ...)                                          \
		BR_ASSERT(expression __VA_OPT__(,) __VA_ARGS__)
#else
	#define BR_ASSERT(expression, ...) ((void)0)
	#define BR_ASSERT_ERROR(...)       ((void)0)
	#define BR_VERIFY(expression, ...)                                          \
		do {                                                                    \
			if (!(expression)) [[unlikely]] {                                   \
				if (::Bruno::Assert::ReportFailure(                             \
						::std::source_location::current(),                      \
						#expression __VA_OPT__(,) __VA_ARGS__)                  \
					== ::Bruno::AssertAction::Abort) {                          \
					::std::abort();                                             \
				}                                                               \
			}                                                                   \
		} while (false)
#endif