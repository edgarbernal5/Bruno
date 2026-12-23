#include "brpch.h"
#include "ShaderLibrary.h"

#include <cwctype>

#include "ShaderCompileDesc.h"
#include "Bruno/Platform/DirectX/Shader.h"
#include "Bruno/Platform/DirectX/ShaderCompiler.h"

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
        
        
        // Shader.h (añadir helper y corregir getters)
        inline ShaderStage DeduceShaderStageFromProfile(std::wstring_view profile)
        {
            if (profile.starts_with(L"vs_")) return ShaderStage::Vertex;
            if (profile.starts_with(L"ps_")) return ShaderStage::Pixel;
            if (profile.starts_with(L"cs_")) return ShaderStage::Compute;
            return ShaderStage::Unknown;
        }
    }

    ShaderLibrary::ShaderMap ShaderLibrary::g_shaderMap;
    ShaderLibrary::PendingMap ShaderLibrary::g_pendingLoads;
    std::unordered_map<ShaderStage, std::shared_ptr<ShaderProgram>> ShaderLibrary::g_fallbacks;
    std::shared_ptr<IShaderProvider> ShaderLibrary::g_provider;
    uint64_t ShaderLibrary::g_epoch = 0;
    std::shared_mutex ShaderLibrary::g_mutex;

    void ShaderLibrary::Initialize(std::shared_ptr<IShaderProvider> provider)
    {
        std::unique_lock lock(g_mutex);
        g_provider = std::move(provider);
        g_shaderMap.clear();
        g_pendingLoads.clear();
        ++g_epoch;
    }

    void ShaderLibrary::Shutdown()
    {
        std::unique_lock lock(g_mutex);
        g_provider.reset();
        g_shaderMap.clear();
        g_pendingLoads.clear();
        g_fallbacks.clear();
        ++g_epoch;
    }

    void ShaderLibrary::SetFallback(ShaderStage stage, std::shared_ptr<ShaderProgram> fallback)
    {
        std::unique_lock lock(g_mutex);
        g_fallbacks[stage] = std::move(fallback);
    }

    std::shared_ptr<ShaderProgram> ShaderLibrary::GetFallbackUnlocked(ShaderStage stage)
    {
        if (auto it = g_fallbacks.find(stage); it != g_fallbacks.end())
        {
            return it->second;
        }
        return nullptr;
    }

    void ShaderLibrary::RegisterProgram(const ShaderCompileDesc& desc, std::shared_ptr<ShaderProgram> program)
    {
        if (!desc || !program || !program->IsValid())
        {
            return;
        }

        const ShaderCompileDesc key = desc.Normalized();
        std::unique_lock lock(g_mutex);
        g_shaderMap[key] = std::move(program);
    }

    std::shared_ptr<ShaderProgram> ShaderLibrary::GetOrLoad(const ShaderCompileDesc& desc)
    {
        if (!desc)
        {
            return nullptr;
        }

        const ShaderCompileDesc key = desc.Normalized();
        const ShaderStage stage = DeduceShaderStageFromProfile(key.Profile);

        // 1. Fast path: múltiples hilos leen en paralelo sin bloquearse
        {
            std::shared_lock readLock(g_mutex);
            if (auto it = g_shaderMap.find(key); it != g_shaderMap.end())
            {
                return it->second;
            }
        }

        // 2. Deduplicación: solo un hilo compila/carga esta clave
        std::promise<std::shared_ptr<ShaderProgram>> promise;
        std::shared_future<std::shared_ptr<ShaderProgram>> waitFuture;
        std::shared_ptr<IShaderProvider> providerCopy;
        uint64_t loadEpoch = 0;
        bool isOwner = false;

        {
            std::unique_lock writeLock(g_mutex);
            if (auto it = g_shaderMap.find(key); it != g_shaderMap.end())
            {
                return it->second;
            }

            if (auto pendingIt = g_pendingLoads.find(key); pendingIt != g_pendingLoads.end())
            {
                waitFuture = pendingIt->second;
            }
            else
            {
                isOwner = true;
                loadEpoch = g_epoch;
                providerCopy = g_provider;
                g_pendingLoads[key] = promise.get_future().share();
            }
        }

        if (!isOwner)
        {
            return waitFuture.get();
        }

        // 3. Compilación / carga FUERA del mutex
        const uint64_t keyHash = key.ComputeHash();
        std::shared_ptr<ShaderProgram> loaded;

        try
        {
            if (providerCopy)
            {
                loaded = providerCopy->LoadOrCompile(key, keyHash);
            }
            else
            {
                BR_CORE_ERROR("ShaderLibrary: no hay IShaderProvider inicializado para {}", key.ComputeHash());
            }
        }
        catch (const std::exception& e)
        {
            BR_CORE_ERROR("ShaderLibrary: fallo al cargar shader (hash {}): {}", keyHash, e.what());
            loaded = nullptr;
        }

        // 4. Registrar resultado solo si es válido y no hubo Clear() intermedio
        std::shared_ptr<ShaderProgram> result;
        {
            std::unique_lock writeLock(g_mutex);
            if (loaded && loaded->IsValid())
            {
                if (loadEpoch == g_epoch)
                {
                    g_shaderMap[key] = loaded;
                }
                result = loaded;
            }
            else
            {
                // No envenenamos la caché con el fallback para permitir reintentos/hot-reload en Editor
                result = GetFallbackUnlocked(stage);
            }

            g_pendingLoads.erase(key);
        }

        // 5. Desbloquear hilos en espera fuera del lock
        promise.set_value(result);
        return result;
    }

    void ShaderLibrary::Clear()
    {
        std::unique_lock lock(g_mutex);
        g_shaderMap.clear();
        g_pendingLoads.clear();
        ++g_epoch;
    }
}