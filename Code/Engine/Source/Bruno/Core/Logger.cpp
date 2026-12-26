#include "brpch.h"
#include "Logger.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <ctime>
#include <iterator>
#include <limits>
#include <mutex>
#include <stop_token>
#include <thread>
#include <vector>
#include <cstdio>

#if defined(BR_PLATFORM_WINDOWS)
	#ifndef WIN32_LEAN_AND_MEAN
		#define WIN32_LEAN_AND_MEAN
	#endif
	#ifndef NOMINMAX
		#define NOMINMAX
	#endif
	#include <windows.h>
#endif

namespace Bruno
{
	namespace
	{
		void AppendLocalTimestamp(std::string& out, std::chrono::system_clock::time_point tp)
		{
			const auto tpMs = std::chrono::floor<std::chrono::milliseconds>(tp);
			const auto tpSec = std::chrono::floor<std::chrono::seconds>(tpMs);
			const int millis = static_cast<int>((tpMs - tpSec).count());
			const std::time_t rawTime = std::chrono::system_clock::to_time_t(tpSec);

			std::tm timeInfo{};
		#if defined(_WIN32)
			localtime_s(&timeInfo, &rawTime);
		#else
			localtime_r(&rawTime, &timeInfo);
		#endif

			std::format_to(
				std::back_inserter(out),
				"{:04d}-{:02d}-{:02d} {:02d}:{:02d}:{:02d}.{:03d}",
				timeInfo.tm_year + 1900,
				timeInfo.tm_mon + 1,
				timeInfo.tm_mday,
				timeInfo.tm_hour,
				timeInfo.tm_min,
				timeInfo.tm_sec,
				millis);
		}
	}

	uint64_t GetCurrentOSThreadId() noexcept
	{
#if defined(BR_PLATFORM_WINDOWS)
		return static_cast<uint64_t>(::GetCurrentThreadId());
#else
		return static_cast<uint64_t>(std::hash<std::thread::id>{}(std::this_thread::get_id()));
#endif
	}

	void FormatLogRecord(
		const LogRecord& record,
		std::string& out,
		bool includeSourceLocation,
		bool msvcClickableFormat)
	{
		const bool hasLocation =
			record.Location.line() > 0 &&
			record.Location.file_name() &&
			record.Location.file_name()[0] != '\0';

		if (msvcClickableFormat && hasLocation)
		{
			std::format_to(
				std::back_inserter(out),
				"{}({}): [{}] [{}] [T:{}] {}\n",
				record.Location.file_name(),
				record.Location.line(),
				record.Category,
				ToString(record.Level),
				record.ThreadId,
				record.Message);
			return;
		}

		out.push_back('[');
		AppendLocalTimestamp(out, record.Timestamp);
		std::format_to(
			std::back_inserter(out),
			"] [T:{}] [{}] [{}] {}",
			record.ThreadId,
			record.Category,
			ToString(record.Level),
			record.Message);

		if (includeSourceLocation && hasLocation)
		{
			std::format_to(
				std::back_inserter(out),
				" ({}:{})",
				ExtractFileName(record.Location.file_name()),
				record.Location.line());
		}

		out.push_back('\n');
	}

	void WriteEmergencyRecord(const LogRecord& record) noexcept
	{
		try
		{
			std::string line;
			FormatLogRecord(record, line, /*includeSourceLocation=*/true, /*msvcClickableFormat=*/false);
			std::fwrite(line.data(), 1, line.size(), stderr);
			std::fflush(stderr);

#if defined(BR_PLATFORM_WINDOWS)
			line.clear();
			FormatLogRecord(record, line, /*includeSourceLocation=*/true, /*msvcClickableFormat=*/true);
			::OutputDebugStringA(line.c_str());
#endif
		}
		catch (...)
		{
		}
	}

	// =========================================================================
	// Logger::Impl
	// =========================================================================
	struct Logger::Impl
	{
		static constexpr size_t kMaxQueueSize = 8192;

		std::string Category;
		bool Async = true;
		std::atomic<LogLevel> MinLevel{ LogLevel::Trace };

		std::mutex SinksMutex;
		std::vector<std::unique_ptr<ISink>> Sinks;

		std::mutex QueueMutex;
		std::condition_variable_any QueueCv;
		std::condition_variable FlushCv;
		std::vector<LogRecord> Queue;
		std::vector<LogRecord> DrainBatch;
		uint64_t SubmittedSeq = 0;
		uint64_t CompletedSeq = 0;
		uint64_t RequestedFlushSeq = 0;
		uint64_t FlushedSeq = 0;
		size_t DroppedCount = 0;
		bool WorkerExited = false;

		// Siempre al final: solicita stop y hace join antes de destruir colas/sinks
		std::jthread Worker;

		Impl(std::string_view category, bool async)
			: Category(category)
			, Async(async)
		{
			if (Async)
			{
				Queue.reserve(256);
				DrainBatch.reserve(256);
				Worker = std::jthread([this](std::stop_token st) { WorkerLoop(st); });
			}
		}

		~Impl()
		{
			Stop();
		}

		void Stop()
		{
			if (Async && Worker.joinable())
			{
				Worker.request_stop();
				QueueCv.notify_all();
				Worker.join();
			}
			else if (!Async)
			{
				FlushAllSinks();
			}
		}

		void Dispatch(LogRecord&& record)
		{
			if (!Async)
			{
				WriteRecordToSinks(record);
				return;
			}

			{
				std::lock_guard lock(QueueMutex);
				if (WorkerExited)
					return;

				// Backpressure: descarta logs de baja prioridad antes de ahogar RAM; nunca descarta Warn+
				if (Queue.size() >= kMaxQueueSize && record.Level < LogLevel::Warn)
				{
					++DroppedCount;
					return;
				}

				Queue.push_back(std::move(record));
				++SubmittedSeq;
			}
			QueueCv.notify_one();
		}

		void Flush()
		{
			if (!Async)
			{
				FlushAllSinks();
				return;
			}

			std::unique_lock lock(QueueMutex);
			const uint64_t targetSeq = SubmittedSeq;
			if (targetSeq == 0 || FlushedSeq >= targetSeq || WorkerExited)
				return;

			if (targetSeq > RequestedFlushSeq)
				RequestedFlushSeq = targetSeq;

			QueueCv.notify_one();
			FlushCv.wait(lock, [this, targetSeq]
			{
				return FlushedSeq >= targetSeq || WorkerExited;
			});
		}

		void WriteRecordToSinks(const LogRecord& record)
		{
			std::lock_guard lock(SinksMutex);
			for (auto& sink : Sinks)
				sink->Write(record);
		}

		void FlushAllSinks()
		{
			std::lock_guard lock(SinksMutex);
			for (auto& sink : Sinks)
				sink->Flush();
		}

		void WorkerLoop(std::stop_token stopToken)
		{
			for (;;)
			{
				uint64_t batchEndSeq = 0;
				size_t dropped = 0;
				bool doFlush = false;
				bool stopping = false;

				{
					std::unique_lock lock(QueueMutex);
					QueueCv.wait(lock, stopToken, [this]
					{
						return !Queue.empty() || RequestedFlushSeq > FlushedSeq;
					});

					stopping = stopToken.stop_requested();
					if (Queue.empty() && RequestedFlushSeq <= FlushedSeq && stopping)
						break;

					DrainBatch.swap(Queue);
					dropped = DroppedCount;
					DroppedCount = 0;
					batchEndSeq = SubmittedSeq;
					doFlush = (RequestedFlushSeq > FlushedSeq) || (stopping && Queue.empty());
				}

				// Todo I/O ocurre fuera de QueueMutex
				if (dropped > 0)
				{
					LogRecord dropNotice;
					dropNotice.Level = LogLevel::Warn;
					dropNotice.Timestamp = std::chrono::system_clock::now();
					dropNotice.ThreadId = GetCurrentOSThreadId();
					dropNotice.Category = Category;
					dropNotice.Message = std::format(
						"Async queue overflow: {} low-priority message(s) dropped.", dropped);
					WriteRecordToSinks(dropNotice);
				}

				if (!DrainBatch.empty())
				{
					{
						std::lock_guard lock(SinksMutex);
						for (const auto& record : DrainBatch)
						{
							for (auto& sink : Sinks)
								sink->Write(record);
						}
					}
					DrainBatch.clear();
				}

				if (doFlush)
					FlushAllSinks();

				{
					std::lock_guard lock(QueueMutex);
					if (batchEndSeq > CompletedSeq)
						CompletedSeq = batchEndSeq;
					if (doFlush && batchEndSeq > FlushedSeq)
						FlushedSeq = batchEndSeq;
				}

				if (doFlush)
					FlushCv.notify_all();
			}

			FlushAllSinks();
			{
				std::lock_guard lock(QueueMutex);
				FlushedSeq = CompletedSeq;
				WorkerExited = true;
			}
			FlushCv.notify_all();
		}
	};

	// =========================================================================
	// Logger
	// =========================================================================
	Logger::Logger(std::string_view category, bool async)
		: m_impl(std::make_unique<Impl>(category, async))
	{
	}

	Logger::~Logger() = default;

	void Logger::AddSink(std::unique_ptr<ISink> sink)
	{
		if (!sink)
		{
			return;
		}

		std::lock_guard lock(m_impl->SinksMutex);
		m_impl->Sinks.push_back(std::move(sink));
	}

	void Logger::SetMinLevel(LogLevel level) noexcept
	{
		m_impl->MinLevel.store(level, std::memory_order_relaxed);
	}

	LogLevel Logger::GetMinLevel() const noexcept
	{
		return m_impl->MinLevel.load(std::memory_order_relaxed);
	}

	bool Logger::ShouldLog(LogLevel level) const noexcept
	{
		return static_cast<uint8_t>(level) >=
			static_cast<uint8_t>(m_impl->MinLevel.load(std::memory_order_relaxed));
	}

	void Logger::WriteFormatted(
		LogLevel level,
		const std::source_location& loc,
		std::string_view fmt,
		std::format_args args,
		bool bypassFilter)
	{
		if (!bypassFilter && !ShouldLog(level))
		{
			return;
		}

		thread_local std::string scratch;
		scratch.clear();
		std::vformat_to(std::back_inserter(scratch), fmt, args);

		LogRecord record;
		record.Level = level;
		record.Timestamp = std::chrono::system_clock::now();
		record.ThreadId = GetCurrentOSThreadId();
		record.Location = loc;
		record.Category = m_impl->Category;
		record.Message.assign(scratch);

		m_impl->Dispatch(std::move(record));

		// Garantiza volcado a disco/consola en errores y fatales antes de un crash o break
		if (level >= LogLevel::Error)
		{
			Flush();
		}
	}

	void Logger::Flush()
	{
		m_impl->Flush();
	}
}