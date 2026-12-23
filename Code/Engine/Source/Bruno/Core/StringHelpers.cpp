#include "brpch.h"
#include "StringHelpers.h"

namespace Bruno
{
	std::wstring StringToWString(const std::string& utf8Str)
	{
		if (utf8Str.empty())
		{
			return L"";
		}
		
		int sizeNeeded = MultiByteToWideChar(CP_UTF8, 0, utf8Str.c_str(), static_cast<int>(utf8Str.size()), nullptr, 0);
		std::wstring wstrTo(sizeNeeded, 0);
	
		MultiByteToWideChar(CP_UTF8, 0, utf8Str.c_str(), static_cast<int>(utf8Str.size()), wstrTo.data(), sizeNeeded);
		return wstrTo;
	}

	std::string ToUtf8(const std::wstring& wide)
	{
		if (wide.empty())
		{
			return {};
		}
		
#if defined(BR_PLATFORM_WINDOWS)
		if (wide.size() > static_cast<size_t>((std::numeric_limits<int>::max)()))
		{
			return {};
		}

		const int srcLen = static_cast<int>(wide.size());
		const int needed = ::WideCharToMultiByte(
			CP_UTF8, 0, wide.data(), srcLen, nullptr, 0, nullptr, nullptr);
		if (needed <= 0)
			return {};

		std::string result(static_cast<size_t>(needed), '\0');
		::WideCharToMultiByte(
			CP_UTF8, 0, wide.data(), srcLen, result.data(), needed, nullptr, nullptr);
		return result;
#else
		std::string result;
		result.reserve(wide.size());
		for (wchar_t ch : wide)
			result.push_back(ch < 128 ? static_cast<char>(ch) : '?');
		return result;
#endif
	}
}