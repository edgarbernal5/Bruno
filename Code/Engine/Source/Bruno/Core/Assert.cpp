#include "brpch.h"
#include "Assert.h"

#include <atomic>
#include <functional>
#include <iterator>
#include <mutex>
#include <string>
#include <unordered_set>

namespace Bruno::Assert
{
	namespace
	{
		struct CallSiteKey
		{
			std::string File;
			std::uint_least32_t Line = 0;

			bool operator==(const CallSiteKey& other) const noexcept
			{
				return Line == other.Line && File == other.File;
			}
		};

		struct CallSiteKeyHash
		{
			size_t operator()(const CallSiteKey& key) const noexcept
			{
				const size_t h1 = std::hash<std::string>{}(key.File);
				const size_t h2 = std::hash<std::uint_least32_t>{}(key.Line);
				return h1 ^ (h2 + 0x9e3779b97f4a7c15ULL + (h1 << 6) + (h1 >> 2));
			}
		};

		struct ReentrancyGuard
		{
			bool& Flag;
			~ReentrancyGuard() { Flag = false; }
		};

		std::atomic<AssertHandlerFn> g_handler{ nullptr };
		std::mutex g_ignoredMutex;
		std::unordered_set<CallSiteKey, CallSiteKeyHash> g_ignoredSites;
	}

	void SetHandler(AssertHandlerFn handler) noexcept
	{
		g_handler.store(handler, std::memory_order_release);
	}

	void ClearIgnored() noexcept
	{
		std::lock_guard lock(g_ignoredMutex);
		g_ignoredSites.clear();
	}

	AssertAction ReportFailureV(
		const std::source_location& loc,
		std::string_view expression,
		std::string_view fmt,
		std::format_args args) noexcept
	{
		thread_local bool t_inAssert = false;
		if (t_inAssert)
		{
			Log::WriteAssertMessage(loc, "Recursive assertion detected.");
			return AssertAction::Break;
		}
		t_inAssert = true;
		const ReentrancyGuard guard{ t_inAssert };

		try
		{
			const CallSiteKey key{
				loc.file_name() ? loc.file_name() : "",
				loc.line()
			};

			{
				std::lock_guard lock(g_ignoredMutex);
				if (g_ignoredSites.contains(key))
					return AssertAction::Continue;
			}

			thread_local std::string scratch;
			scratch.clear();
			scratch.append("Assertion failed");
			if (!expression.empty())
			{
				scratch.append(": '");
				scratch.append(expression);
				scratch.push_back('\'');
			}
			if (!fmt.empty())
			{
				scratch.append(" | ");
				std::vformat_to(std::back_inserter(scratch), fmt, args);
			}

			// Escribe y hace Flush() síncrono antes de abrir handler o ejecutar __debugbreak()
			Log::WriteAssertMessage(loc, scratch);

			if (AssertHandlerFn handler = g_handler.load(std::memory_order_acquire))
			{
				const AssertAction action = handler(loc, expression, scratch);
				if (action == AssertAction::IgnoreAlways)
				{
					std::lock_guard lock(g_ignoredMutex);
					g_ignoredSites.insert(key);
					return AssertAction::Continue;
				}
				return action;
			}
		}
		catch (...)
		{
			Log::WriteAssertMessage(loc, expression.empty() ? "Assertion failed." : expression);
		}

		return AssertAction::Break;
	}
}