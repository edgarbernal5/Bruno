#pragma once

#include <string>

namespace Bruno
{
	std::wstring StringToWString(const std::string& utf8Str);
	std::string WStringToString(const std::wstring& wstr);
}
