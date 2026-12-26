#include "brpch.h"
#include "RuntimeShaderProvider.h"

#include <array>

#include "RuntimeAssetManager.h"
#include "Bruno/Platform/DirectX/Shader.h"

namespace Bruno
{
    namespace
    {
        std::wstring Utf8ToWide(std::string_view utf8)
        {
            if (utf8.empty())
            {
                return {};
            }
#ifdef _WIN32
            const int len = MultiByteToWideChar(
                CP_UTF8, 0,
                utf8.data(), static_cast<int>(utf8.size()),
                nullptr, 0);
            if (len <= 0)
            {
                return {};
            }
            std::wstring result(static_cast<size_t>(len), L'\0');
            MultiByteToWideChar(
                CP_UTF8, 0,
                utf8.data(), static_cast<int>(utf8.size()),
                result.data(), len);
            return result;
#else
            return std::wstring(utf8.begin(), utf8.end());
#endif
        }

        std::wstring DefaultNormalizePath(std::wstring_view rawPath)
        {
            std::wstring out(rawPath);
            for (wchar_t& ch : out)
            {
                if (ch == L'\\') ch = L'/';
            }
            while (out.starts_with(L"./"))
            {
                out.erase(0, 2);
            }
            return out;
        }
    }
    
    RuntimeShaderProvider::RuntimeShaderProvider(RuntimeAssetManager& assetManager)
        : m_assetManager(assetManager)
        , m_pathNormalizer(DefaultNormalizePath)
    {
    }

    void RuntimeShaderProvider::SetPathNormalizer(PathNormalizerFn normalizer)
    {
        std::unique_lock lock(m_indexMutex);
        m_pathNormalizer = normalizer ? std::move(normalizer) : DefaultNormalizePath;
    }

    std::wstring RuntimeShaderProvider::NormalizeSourcePath(std::wstring_view rawPath) const
    {
        // Copia local opcional si el normalizador se reemplaza en caliente
        std::shared_lock lock(m_indexMutex);
        PathNormalizerFn fn = m_pathNormalizer;
        lock.unlock();
        return fn ? fn(rawPath) : DefaultNormalizePath(rawPath);
    }

    void RuntimeShaderProvider::IndexEntry(const ShaderCompileDesc& desc, AssetHandle handle, ShaderStage stage)
    {
        if (!desc || handle == 0)
        {
            return;
        }

        const ShaderCompileDesc key = desc.Normalized();
        std::unique_lock lock(m_indexMutex);
        m_shaderIndex[key] = ShaderAssetRef{ handle, stage };
    }

    size_t RuntimeShaderProvider::RegisterShaderAsset(
        AssetHandle handle,
        const std::shared_ptr<Shader>& shader,
        bool registerInLibrary)
    {
        if (!shader || handle == 0)
        {
            return 0;
        }

        static constexpr std::array<ShaderStage, 3> kSupportedStages = {
            ShaderStage::Vertex,
            ShaderStage::Pixel,
            ShaderStage::Compute
        };

        size_t registeredCount = 0;

        for (ShaderStage stage : kSupportedStages)
        {
            std::shared_ptr<ShaderProgram> program = shader->GetProgramShared(stage);
            if (!program || !program->IsValid())
            {
                continue;
            }

            if (program->GetSourcePath().empty() ||
                program->GetEntryPoint().empty() ||
                program->GetProfile().empty())
            {
                BR_CORE_WARN(
                    "RuntimeShaderProvider: Shader '{}' (handle {}, stage {}) no trae SourcePath/EntryPoint/Profile en SHD1; no se registró en ShaderLibrary.",
                    shader->GetName(),
                    handle.Value(),
                    static_cast<uint32_t>(stage));
                continue;
            }

            ShaderCompileDesc desc{};
            desc.FilePath = NormalizeSourcePath(program->GetSourcePath());
            desc.EntryPoint = Utf8ToWide(program->GetEntryPoint());
            desc.Profile = program->GetProfile();
            const ShaderCompileDesc key = desc.Normalized();

            {
                std::unique_lock lock(m_indexMutex);
                m_shaderIndex[key] = ShaderAssetRef{ handle, stage };
            }

            if (registerInLibrary)
            {
                // Llamado fuera de m_indexMutex y m_assetMutex -> cero riesgo de deadlock
                ShaderLibrary::RegisterProgram(key, program);
            }

            ++registeredCount;
        }

        return registeredCount;
    }

    void RuntimeShaderProvider::RemoveByHandle(AssetHandle handle)
    {
        std::unique_lock lock(m_indexMutex);
        for (auto it = m_shaderIndex.begin(); it != m_shaderIndex.end();)
        {
            it = (it->second.Handle == handle) ? m_shaderIndex.erase(it) : ++it;
        }
    }

    void RuntimeShaderProvider::ClearIndex()
    {
        std::unique_lock lock(m_indexMutex);
        m_shaderIndex.clear();
    }

    std::shared_ptr<ShaderProgram> RuntimeShaderProvider::LoadOrCompile(
        const ShaderCompileDesc& normalizedDesc,
        uint64_t keyHash)
    {
        ShaderAssetRef target{};
        {
            std::shared_lock lock(m_indexMutex);
            auto it = m_shaderIndex.find(normalizedDesc);
            if (it == m_shaderIndex.end())
            {
                BR_CORE_ERROR(
                    "RuntimeShaderProvider: shader no encontrado en el .pak (hash {}). No se permite compilar HLSL en Runtime.",
                    keyHash);
                BR_ASSERT(false, "Falta un shader precompilado en el .pak de Runtime.");
                return nullptr;
            }
            target = it->second;
        }

        // Invocar RuntimeAssetManager SIN sostener m_indexMutex
        auto shaderAsset = m_assetManager.GetAsset<Shader>(target.Handle);
        if (!shaderAsset)
        {
            BR_CORE_ERROR(
                "RuntimeShaderProvider: no se pudo cargar Asset Shader (handle {}) desde el .pak.",
                target.Handle.Value());
            return nullptr;
        }

        auto program = shaderAsset->GetProgramShared(target.Stage);
        if (!program || !program->IsValid())
        {
            BR_CORE_ERROR(
                "RuntimeShaderProvider: etapa {} inválida o ausente en Shader '{}' (handle {}).",
                static_cast<uint32_t>(target.Stage),
                shaderAsset->GetName(),
                target.Handle.Value());
            return nullptr;
        }

        return program;
    }
}
