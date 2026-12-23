#pragma once
#include <cstdint>
#include <string>
#include <string_view>

namespace Bruno
{
    struct ShaderCompileDesc
    {
        std::wstring FilePath;
        std::wstring EntryPoint;
        std::wstring Profile; // "vs_6_0" o "ps_6_0"

        operator bool() const;
        
        ShaderCompileDesc Normalized() const;
        uint64_t ComputeHash() const;

        bool operator==(const ShaderCompileDesc& other) const
        {
            return FilePath == other.FilePath && 
                   EntryPoint == other.EntryPoint && 
                   Profile == other.Profile;
        }
    };
    
    struct ShaderCompileDescHasher
    {
        size_t operator()(const ShaderCompileDesc& desc) const noexcept
        {
            return static_cast<size_t>(desc.ComputeHash());
        }
    };
    
    struct ShaderBytecodeView
    {
        const uint8_t* Data = nullptr;
        size_t Size = 0;
    };
}
