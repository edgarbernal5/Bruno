#pragma once

#include <string>

namespace Bruno
{
	std::wstring StringToWString(const std::string& utf8Str);
	std::string ToUtf8(const std::wstring& wide);
}
