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

	std::string WStringToString(const std::wstring& wstr)
	{
		if (wstr.empty())
		{
			return "";
		}
		
		int sizeNeeded = WideCharToMultiByte(CP_UTF8, 0, wstr.c_str(), static_cast<int>(wstr.size()), nullptr, 0, nullptr, nullptr);
		std::string strTo(sizeNeeded, 0);
		
		WideCharToMultiByte(CP_UTF8, 0, wstr.c_str(), static_cast<int>(wstr.size()), strTo.data(), sizeNeeded, nullptr, nullptr);
		return strTo;
	}
}