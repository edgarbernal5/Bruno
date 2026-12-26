#pragma once


#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace Bruno
{
    enum class ShaderStage : uint8_t;
    class Shader;

    inline constexpr uint32_t kShaderPayloadMagic         = 0x53484431u; // "SHD1"
    inline constexpr uint32_t kShaderPayloadVersion       = 1u;
    inline constexpr size_t   kShaderBytecodeAlignment    = 16u;

    // Sanity guards
    inline constexpr uint32_t kMaxShaderNameLength        = 256u;
    inline constexpr uint32_t kMaxShaderEntryPointLength  = 256u;
    inline constexpr uint32_t kMaxShaderProfileLength     = 64u;
    inline constexpr uint32_t kMaxShaderSourcePathLength  = 4096u;
    inline constexpr uint32_t kMaxShaderPrograms          = 16u;
    inline constexpr uint64_t kMaxShaderBytecodeBytes     = 64ull * 1024ull * 1024ull;  // 64 MiB por etapa
    inline constexpr uint64_t kMaxTotalShaderBytecodeBytes = 256ull * 1024ull * 1024ull; // 256 MiB total

    enum class ShaderPayloadFlags : uint32_t
    {
        None = 0u
    };

    // DTOs propietarios (compatibles con consumidores existentes)
    struct ShaderProgramPayloadData
    {
        ShaderStage Stage = static_cast<ShaderStage>(0);
        std::string EntryPoint;
        std::wstring Profile;
        std::wstring SourcePath;
        uint64_t CompileHash = 0;
        std::vector<uint8_t> Bytecode;
    };

    struct ShaderPayloadData
    {
        std::string Name;
        std::vector<ShaderProgramPayloadData> Programs;
    };

    // Vista de entrada para cocinar desde IDxcBlob sin copiar bytecode (compatible con ShaderImporter)
    struct ShaderProgramPayloadView
    {
        ShaderStage Stage = static_cast<ShaderStage>(0);
        std::string_view EntryPoint;
        std::wstring_view Profile;
        std::wstring_view SourcePath;
        uint64_t CompileHash = 0;
        std::span<const uint8_t> Bytecode;
    };

    // Vistas zero-copy de salida (todas las cadenas en UTF-8 y Bytecode alineado a 16 bytes)
    struct ShaderProgramPayloadReadView
    {
        ShaderStage Stage    = static_cast<ShaderStage>(0);
        uint32_t Flags       = 0u;
        uint64_t CompileHash = 0u;
        std::string_view EntryPoint;
        std::wstring_view Profile;
        std::wstring_view SourcePath;
        std::span<const uint8_t> Bytecode;
    };

    struct ShaderPayloadReadView
    {
        ShaderPayloadFlags Flags = ShaderPayloadFlags::None;
        std::string_view Name;
        std::vector<ShaderProgramPayloadReadView> Programs;
    };

    bool SerializeShaderPayloadViews(
        std::string_view shaderName,
        std::span<const ShaderProgramPayloadView> programs,
        std::vector<uint8_t>& outPayload);

    bool SerializeShaderPayloadData(
        const ShaderPayloadData& data,
        std::vector<uint8_t>& outPayload);

    bool SerializeShaderToPayload(
        const Shader& shader,
        std::vector<uint8_t>& outPayload);

    // Zero-copy: outView solo es válido mientras viva el span 'payload'
    bool ParseShaderPayloadView(
        std::span<const uint8_t> payload,
        ShaderPayloadReadView& outView);

    // Conveniencia propietaria (valida UTF-8 -> wstring y copia Bytecode)
    bool ParseShaderPayload(
        std::span<const uint8_t> payload,
        ShaderPayloadData& outData);
}