#include "brpch.h"
#include "ShaderSerialization.h"

#include "Bruno/Core/BinaryStream.h"
#include "Bruno/Platform/DirectX/Shader.h"

#include <limits>
#include <utility>

#include "Bruno/Core/StringHelpers.h"

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#endif

namespace Bruno
{
    namespace
    {
        constexpr uint32_t kShaderKnownFlagsMask  = 0u;
        constexpr uint32_t kProgramKnownFlagsMask = 0u;

        // Magic(4) + Version(4) + Flags(4) + Reserved(4) + ProgramCount(4)
        constexpr size_t kFixedHeaderWireSize = sizeof(uint32_t) * 5u;

        // Stage(4) + Flags(4) + CompileHash(8) + 3 x StringLen(4) + BytecodeSize(8)
        constexpr size_t kMinProgramWireSize =
            (sizeof(uint32_t) * 5u) + (sizeof(uint64_t) * 2u); // 36 bytes

        bool CheckedAdd(size_t& acc, size_t add) noexcept
        {
            if (add > (std::numeric_limits<size_t>::max)() - acc)
            {
                return false;
            }
            acc += add;
            return true;
        }

        // Extiende este switch si agregas Geometry / Hull / Domain / Mesh / Amplification
        bool IsValidShaderStage(ShaderStage stage, uint32_t& outBit) noexcept
        {
            switch (stage)
            {
            case ShaderStage::Vertex:  outBit = 1u << 0; return true;
            case ShaderStage::Pixel:   outBit = 1u << 1; return true;
            case ShaderStage::Compute: outBit = 1u << 2; return true;
            default:
                return false;
            }
        }

        bool WideToUtf8(std::wstring_view src, std::string& outUtf8)
        {
            outUtf8.clear();
            if (src.empty())
            {
                return true;
            }

#if defined(_WIN32)
            if (src.size() > static_cast<size_t>((std::numeric_limits<int>::max)()))
            {
                return false;
            }

            const int required = WideCharToMultiByte(
                CP_UTF8,
                WC_ERR_INVALID_CHARS,
                src.data(),
                static_cast<int>(src.size()),
                nullptr,
                0,
                nullptr,
                nullptr);
            if (required <= 0)
            {
                return false;
            }

            std::string converted(static_cast<size_t>(required), '\0');
            const int written = WideCharToMultiByte(
                CP_UTF8,
                WC_ERR_INVALID_CHARS,
                src.data(),
                static_cast<int>(src.size()),
                converted.data(),
                required,
                nullptr,
                nullptr);
            if (written != required)
            {
                return false;
            }

            outUtf8 = std::move(converted);
            return true;
#else
            static_assert(sizeof(wchar_t) == 4, "Fallback POSIX asume wchar_t UTF-32.");
            std::string converted;
            converted.reserve(src.size());
            for (wchar_t ch : src)
            {
                const uint32_t cp = static_cast<uint32_t>(ch);
                if (cp < 0x80u)
                {
                    converted.push_back(static_cast<char>(cp));
                }
                else if (cp < 0x800u)
                {
                    converted.push_back(static_cast<char>(0xC0u | (cp >> 6u)));
                    converted.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
                }
                else if (cp < 0x10000u)
                {
                    if (cp >= 0xD800u && cp <= 0xDFFFu) return false;
                    converted.push_back(static_cast<char>(0xE0u | (cp >> 12u)));
                    converted.push_back(static_cast<char>(0x80u | ((cp >> 6u) & 0x3Fu)));
                    converted.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
                }
                else if (cp <= 0x10FFFFu)
                {
                    converted.push_back(static_cast<char>(0xF0u | (cp >> 18u)));
                    converted.push_back(static_cast<char>(0x80u | ((cp >> 12u) & 0x3Fu)));
                    converted.push_back(static_cast<char>(0x80u | ((cp >> 6u) & 0x3Fu)));
                    converted.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
                }
                else
                {
                    return false;
                }
            }
            outUtf8 = std::move(converted);
            return true;
#endif
        }

        bool Utf8ToWide(std::string_view src, std::wstring& outWide)
        {
            outWide.clear();
            if (src.empty())
            {
                return true;
            }

#if defined(_WIN32)
            if (src.size() > static_cast<size_t>((std::numeric_limits<int>::max)()))
            {
                return false;
            }

            const int required = MultiByteToWideChar(
                CP_UTF8,
                MB_ERR_INVALID_CHARS,
                src.data(),
                static_cast<int>(src.size()),
                nullptr,
                0);
            if (required <= 0)
            {
                return false;
            }

            std::wstring converted(static_cast<size_t>(required), L'\0');
            const int written = MultiByteToWideChar(
                CP_UTF8,
                MB_ERR_INVALID_CHARS,
                src.data(),
                static_cast<int>(src.size()),
                converted.data(),
                required);
            if (written != required)
            {
                return false;
            }

            outWide = std::move(converted);
            return true;
#else
            static_assert(sizeof(wchar_t) == 4, "Fallback POSIX asume wchar_t UTF-32.");
            std::wstring converted;
            converted.reserve(src.size());
            size_t i = 0u;
            while (i < src.size())
            {
                const uint8_t b0 = static_cast<uint8_t>(src[i]);
                if (b0 < 0x80u)
                {
                    converted.push_back(static_cast<wchar_t>(b0));
                    ++i;
                }
                else if ((b0 & 0xE0u) == 0xC0u)
                {
                    if (i + 1u >= src.size()) return false;
                    const uint8_t b1 = static_cast<uint8_t>(src[i + 1u]);
                    if ((b1 & 0xC0u) != 0x80u) return false;
                    const uint32_t cp = ((b0 & 0x1Fu) << 6u) | (b1 & 0x3Fu);
                    if (cp < 0x80u) return false;
                    converted.push_back(static_cast<wchar_t>(cp));
                    i += 2u;
                }
                else if ((b0 & 0xF0u) == 0xE0u)
                {
                    if (i + 2u >= src.size()) return false;
                    const uint8_t b1 = static_cast<uint8_t>(src[i + 1u]);
                    const uint8_t b2 = static_cast<uint8_t>(src[i + 2u]);
                    if ((b1 & 0xC0u) != 0x80u || (b2 & 0xC0u) != 0x80u) return false;
                    const uint32_t cp =
                        ((b0 & 0x0Fu) << 12u) | ((b1 & 0x3Fu) << 6u) | (b2 & 0x3Fu);
                    if (cp < 0x800u || (cp >= 0xD800u && cp <= 0xDFFFu)) return false;
                    converted.push_back(static_cast<wchar_t>(cp));
                    i += 3u;
                }
                else if ((b0 & 0xF8u) == 0xF0u)
                {
                    if (i + 3u >= src.size()) return false;
                    const uint8_t b1 = static_cast<uint8_t>(src[i + 1u]);
                    const uint8_t b2 = static_cast<uint8_t>(src[i + 2u]);
                    const uint8_t b3 = static_cast<uint8_t>(src[i + 3u]);
                    if ((b1 & 0xC0u) != 0x80u || (b2 & 0xC0u) != 0x80u || (b3 & 0xC0u) != 0x80u)
                    {
                        return false;
                    }
                    const uint32_t cp =
                        ((b0 & 0x07u) << 18u) |
                        ((b1 & 0x3Fu) << 12u) |
                        ((b2 & 0x3Fu) << 6u) |
                        (b3 & 0x3Fu);
                    if (cp < 0x10000u || cp > 0x10FFFFu) return false;
                    converted.push_back(static_cast<wchar_t>(cp));
                    i += 4u;
                }
                else
                {
                    return false;
                }
            }
            outWide = std::move(converted);
            return true;
#endif
        }

        void TryPushShaderProgramView(
            const ShaderProgram* program,
            std::vector<ShaderProgramPayloadView>& outViews)
        {
            if (!program)
            {
                return;
            }

            const void* bytecodePtr = program->GetBytecodeView().Data;
            const size_t bytecodeSize = program->GetBytecodeView().Size;
            if (!bytecodePtr || bytecodeSize == 0u)
            {
                return;
            }

            ShaderProgramPayloadView view{};
            view.Stage       = program->GetStage();
            view.EntryPoint  = program->GetEntryPoint();
            view.Profile     = program->GetProfile();
            view.SourcePath  = program->GetSourcePath();
            view.CompileHash = program->GetCompileHash();
            view.Bytecode    = std::span<const uint8_t>(static_cast<const uint8_t*>(bytecodePtr), bytecodeSize);
            outViews.push_back(view);
        }
    }

    bool SerializeShaderPayloadViews(
        std::string_view shaderName,
        std::span<const ShaderProgramPayloadView> programs,
        std::vector<uint8_t>& outPayload)
    {
        outPayload.clear();

        if (shaderName.size() > kMaxShaderNameLength ||
            programs.empty() ||
            programs.size() > kMaxShaderPrograms)
        {
            return false;
        }

        struct EncodedProgram
        {
            ShaderStage Stage = static_cast<ShaderStage>(0);
            uint64_t CompileHash = 0u;
            std::string_view EntryPoint;
            std::string ProfileUtf8;
            std::string SourcePathUtf8;
            std::span<const uint8_t> Bytecode;
        };

        std::vector<EncodedProgram> encodedPrograms;
        encodedPrograms.reserve(programs.size());

        size_t reserveBytes = kFixedHeaderWireSize + sizeof(uint32_t) + shaderName.size();
        uint32_t seenStageMask = 0u;
        uint64_t totalBytecodeBytes = 0u;

        // Fase 1: Validar todo y codificar metadatos UTF-8 antes de escribir en outPayload
        for (const auto& prog : programs)
        {
            uint32_t stageBit = 0u;
            if (!IsValidShaderStage(prog.Stage, stageBit) || (seenStageMask & stageBit) != 0u)
            {
                return false;
            }
            seenStageMask |= stageBit;

            if (prog.EntryPoint.size() > kMaxShaderEntryPointLength ||
                prog.Bytecode.empty() ||
                !prog.Bytecode.data())
            {
                return false;
            }

            const uint64_t bcSize = static_cast<uint64_t>(prog.Bytecode.size());
            if (bcSize > kMaxShaderBytecodeBytes ||
                bcSize > kMaxTotalShaderBytecodeBytes - totalBytecodeBytes)
            {
                return false;
            }
            totalBytecodeBytes += bcSize;

            EncodedProgram ep{};
            ep.Stage       = prog.Stage;
            ep.CompileHash = prog.CompileHash;
            ep.EntryPoint  = prog.EntryPoint;
            ep.Bytecode    = prog.Bytecode;

            if (!WideToUtf8(prog.Profile, ep.ProfileUtf8) ||
                ep.ProfileUtf8.size() > kMaxShaderProfileLength)
            {
                return false;
            }

            if (!WideToUtf8(prog.SourcePath, ep.SourcePathUtf8) ||
                ep.SourcePathUtf8.size() > kMaxShaderSourcePathLength)
            {
                return false;
            }

            if (!CheckedAdd(reserveBytes, kMinProgramWireSize) ||
                !CheckedAdd(reserveBytes, ep.EntryPoint.size()) ||
                !CheckedAdd(reserveBytes, ep.ProfileUtf8.size()) ||
                !CheckedAdd(reserveBytes, ep.SourcePathUtf8.size()) ||
                !CheckedAdd(reserveBytes, kShaderBytecodeAlignment - 1u) ||
                !CheckedAdd(reserveBytes, ep.Bytecode.size()))
            {
                return false;
            }

            encodedPrograms.push_back(std::move(ep));
        }

        // Fase 2: Escritura binaria
        BinaryWriter writer(outPayload);
        writer.Reserve(reserveBytes);

        writer.WriteHeader(kShaderPayloadMagic, kShaderPayloadVersion);
        writer.Write<uint32_t>(static_cast<uint32_t>(ShaderPayloadFlags::None));
        writer.Write<uint32_t>(0u); // Reserved
        writer.Write<uint32_t>(static_cast<uint32_t>(encodedPrograms.size()));

        if (!writer.WriteString(shaderName))
        {
            outPayload.clear();
            return false;
        }

        for (const auto& ep : encodedPrograms)
        {
            writer.Write<uint32_t>(static_cast<uint32_t>(ep.Stage));
            writer.Write<uint32_t>(0u); // ProgramFlags
            writer.Write<uint64_t>(ep.CompileHash);

            if (!writer.WriteString(ep.EntryPoint) ||
                !writer.WriteString(ep.ProfileUtf8) ||
                !writer.WriteString(ep.SourcePathUtf8))
            {
                outPayload.clear();
                return false;
            }

            writer.Write<uint64_t>(static_cast<uint64_t>(ep.Bytecode.size()));
            if (!writer.Align(kShaderBytecodeAlignment) || !writer.WriteSpan(ep.Bytecode))
            {
                outPayload.clear();
                return false;
            }
        }

        return true;
    }

    bool SerializeShaderPayloadData(
        const ShaderPayloadData& data,
        std::vector<uint8_t>& outPayload)
    {
        if (data.Programs.empty())
        {
            outPayload.clear();
            return false;
        }

        std::vector<ShaderProgramPayloadView> views;
        views.reserve(data.Programs.size());

        for (const auto& prog : data.Programs)
        {
            ShaderProgramPayloadView view{};
            view.Stage       = prog.Stage;
            view.EntryPoint  = prog.EntryPoint;
            view.Profile     = prog.Profile;
            view.SourcePath  = prog.SourcePath;
            view.CompileHash = prog.CompileHash;
            view.Bytecode    = prog.Bytecode;
            views.push_back(view);
        }

        return SerializeShaderPayloadViews(data.Name, views, outPayload);
    }

    bool SerializeShaderToPayload(
        const Shader& shader,
        std::vector<uint8_t>& outPayload)
    {
        std::vector<ShaderProgramPayloadView> views;
        views.reserve(3);

        TryPushShaderProgramView(shader.GetVertexProgram(), views);
        TryPushShaderProgramView(shader.GetPixelProgram(), views);
        TryPushShaderProgramView(shader.GetComputeProgram(), views);

        if (views.empty())
        {
            outPayload.clear();
            return false;
        }

        return SerializeShaderPayloadViews(shader.GetName(), views, outPayload);
    }

    bool ParseShaderPayloadView(
        std::span<const uint8_t> payload,
        ShaderPayloadReadView& outView)
    {
        if (payload.empty())
        {
            return false;
        }

        BinaryReader reader(payload);
        if (!reader.ValidateHeader(kShaderPayloadMagic, kShaderPayloadVersion))
        {
            return false;
        }

        uint32_t rawFlags     = 0u;
        uint32_t reserved     = 0u;
        uint32_t programCount = 0u;

        if (!reader.Read(rawFlags) ||
            !reader.Read(reserved) ||
            !reader.Read(programCount))
        {
            return false;
        }

        if (reserved != 0u ||
            (rawFlags & ~kShaderKnownFlagsMask) != 0u ||
            programCount == 0u ||
            programCount > kMaxShaderPrograms)
        {
            return false;
        }

        ShaderPayloadReadView parsed{};
        parsed.Flags = static_cast<ShaderPayloadFlags>(rawFlags);

        if (!reader.ReadStringView(parsed.Name, kMaxShaderNameLength))
        {
            return false;
        }

        // Fail-fast antes de reservar la lista de programas
        const size_t minProgramsBytes = static_cast<size_t>(programCount) * kMinProgramWireSize;
        if (reader.GetRemaining() < minProgramsBytes)
        {
            return false;
        }

        parsed.Programs.reserve(programCount);
        uint32_t seenStageMask = 0u;
        uint64_t totalBytecodeBytes = 0u;

        for (uint32_t i = 0u; i < programCount; ++i)
        {
            uint32_t rawStage        = 0u;
            uint32_t rawProgramFlags = 0u;
            uint64_t compileHash     = 0u;

            if (!reader.Read(rawStage) ||
                !reader.Read(rawProgramFlags) ||
                !reader.Read(compileHash))
            {
                return false;
            }

            if (rawProgramFlags != kProgramKnownFlagsMask)
            {
                return false;
            }

            const auto stage = static_cast<ShaderStage>(rawStage);
            uint32_t stageBit = 0u;
            if (!IsValidShaderStage(stage, stageBit) || (seenStageMask & stageBit) != 0u)
            {
                return false;
            }
            seenStageMask |= stageBit;

            ShaderProgramPayloadReadView prog{};
            prog.Stage       = stage;
            prog.Flags       = rawProgramFlags;
            prog.CompileHash = compileHash;

            if (!reader.ReadStringView(prog.EntryPoint, kMaxShaderEntryPointLength) ||
                !reader.ReadWStringView(prog.Profile, kMaxShaderProfileLength) ||
                !reader.ReadWStringView(prog.SourcePath, kMaxShaderSourcePathLength))
            {
                return false;
            }

            uint64_t bytecodeSize = 0u;
            if (!reader.Read(bytecodeSize) ||
                bytecodeSize == 0u ||
                bytecodeSize > kMaxShaderBytecodeBytes ||
                bytecodeSize > kMaxTotalShaderBytecodeBytes - totalBytecodeBytes)
            {
                return false;
            }

            if (!reader.Align(kShaderBytecodeAlignment))
            {
                return false;
            }

            if (bytecodeSize > reader.GetRemaining())
            {
                return false;
            }

            if (!reader.ReadSpan(static_cast<size_t>(bytecodeSize), prog.Bytecode))
            {
                return false;
            }

            totalBytecodeBytes += bytecodeSize;
            parsed.Programs.push_back(prog);
        }

        if (!reader.IsAtEnd())
        {
            return false;
        }

        // Commit-on-success
        outView = std::move(parsed);
        return true;
    }

    bool ParseShaderPayload(
        std::span<const uint8_t> payload,
        ShaderPayloadData& outData)
    {
        ShaderPayloadReadView view{};
        if (!ParseShaderPayloadView(payload, view))
        {
            return false;
        }

        ShaderPayloadData result{};
        result.Name.assign(view.Name);
        result.Programs.reserve(view.Programs.size());

        for (const auto& pv : view.Programs)
        {
            ShaderProgramPayloadData prog{};
            prog.Stage       = pv.Stage;
            prog.CompileHash = pv.CompileHash;
            prog.EntryPoint.assign(pv.EntryPoint);

            prog.Profile = std::wstring(pv.Profile);
            prog.SourcePath = std::wstring(pv.SourcePath);
            /*if (!Utf8ToWide(pv.Profile, prog.Profile) ||
                !Utf8ToWide(pv.SourcePath, prog.SourcePath))
            {
                return false;
            }*/

            prog.Bytecode.assign(pv.Bytecode.begin(), pv.Bytecode.end());
            result.Programs.push_back(std::move(prog));
        }

        // Commit-on-success
        outData = std::move(result);
        return true;
    }
}