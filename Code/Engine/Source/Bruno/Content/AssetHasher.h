#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <span>

namespace Bruno
{
    inline uint64_t HashBytesFNV1a64(std::span<const uint8_t> data, uint64_t seed = 14695981039346656037ull)
    {
        uint64_t hash = seed;
        for (uint8_t byte : data)
        {
            hash ^= static_cast<uint64_t>(byte);
            hash *= 1099511628211ull;
        }
        return hash;
    }

    inline uint64_t ComputeFileContentHash(const std::filesystem::path& filepath, uint64_t seed = 14695981039346656037ull)
    {
        std::ifstream file(filepath, std::ios::binary);
        if (!file.is_open())
        {
            return 0;
        }

        uint64_t hash = seed;
        std::array<uint8_t, 64 * 1024> chunk{};

        while (file.read(reinterpret_cast<char*>(chunk.data()), chunk.size()) || file.gcount() > 0)
        {
            const auto bytesRead = static_cast<size_t>(file.gcount());
            hash = HashBytesFNV1a64(std::span<const uint8_t>(chunk.data(), bytesRead), hash);
        }

        return hash;
    }

    // Para shaders HLSL: combina el hash del archivo principal + todos sus #include
    inline uint64_t ComputeShaderDependencyHash(
        const std::filesystem::path& mainHlslPath,
        const std::vector<std::filesystem::path>& includedFiles)
    {
        uint64_t hash = ComputeFileContentHash(mainHlslPath);
        for (const auto& inc : includedFiles)
        {
            hash = ComputeFileContentHash(inc, hash);
        }
        return hash;
    }
}
