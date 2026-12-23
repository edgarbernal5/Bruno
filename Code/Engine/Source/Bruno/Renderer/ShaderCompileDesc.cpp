#include "brpch.h"
#include "ShaderCompileDesc.h"

#include <algorithm>
#include <cwctype>

namespace Bruno
{
    namespace
    {
        uint64_t HashWStringFNV1a64(uint64_t hash, std::wstring_view str)
        {
            constexpr uint64_t kPrime = 1099511628211ULL;
            for (wchar_t ch : str)
            {
                const uint64_t v = static_cast<uint64_t>(ch);
                hash ^= (v & 0xFFULL);
                hash *= kPrime;
                hash ^= ((v >> 8) & 0xFFULL);
                hash *= kPrime;
            }
            // Separador de campo para evitar colisiones como ("ab","c") vs ("a","bc")
            hash ^= 0xFFULL;
            hash *= kPrime;
            return hash;
        }
    }
    ShaderCompileDesc::operator bool() const
    {
        return !FilePath.empty() && !EntryPoint.empty() && !Profile.empty();
    }

    ShaderCompileDesc ShaderCompileDesc::Normalized() const
    {
        ShaderCompileDesc result = *this;
        for (wchar_t& ch : result.FilePath)
        {
            if (ch == L'\\') ch = L'/';
            else ch = static_cast<wchar_t>(std::towlower(ch));
        }
        std::transform(result.Profile.begin(), result.Profile.end(), result.Profile.begin(),
            [](wchar_t ch) { return static_cast<wchar_t>(std::towlower(ch)); });
        // EntryPoint NO se convierte a minúsculas (HLSL es case-sensitive)
        return result;
    }

    uint64_t ShaderCompileDesc::ComputeHash() const
    {
        const ShaderCompileDesc norm = Normalized();
        uint64_t hash = 14695981039346656037ULL;
        hash = HashWStringFNV1a64(hash, norm.FilePath);
        hash = HashWStringFNV1a64(hash, norm.EntryPoint);
        hash = HashWStringFNV1a64(hash, norm.Profile);
        return hash;
    }
}
