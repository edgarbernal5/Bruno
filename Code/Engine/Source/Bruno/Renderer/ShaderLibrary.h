#pragma once
#include <future>
#include <shared_mutex>

namespace Bruno
{
    struct ShaderCompileDescHasher;
    enum class ShaderStage : uint8_t;
    class ShaderProgram;
    struct ShaderCompileDesc;
    class Shader;

    // Contrato agnóstico entre Editor (DXC/CookedCache) y Runtime (.pak SHD1)
    class IShaderProvider
    {
    public:
        virtual ~IShaderProvider() = default;
        virtual std::shared_ptr<ShaderProgram> LoadOrCompile(
            const ShaderCompileDesc& normalizedDesc,
            uint64_t keyHash) = 0;
    };

    class ShaderLibrary
    {
    public:
        static void Initialize(std::shared_ptr<IShaderProvider> provider);
        static void Shutdown();

        // Renombrado desde GetOrCompile: en Runtime resuelve bytecode precompilado
        static std::shared_ptr<ShaderProgram> GetOrLoad(const ShaderCompileDesc& desc);

        // Permite precargar etapas desde EditorAssetManager / RuntimeAssetManager sin duplicar
        static void RegisterProgram(const ShaderCompileDesc& desc, std::shared_ptr<ShaderProgram> program);

        // Fallback opcional por etapa (ej. error shader magenta en Debug/Editor)
        static void SetFallback(ShaderStage stage, std::shared_ptr<ShaderProgram> fallback);

        static void Clear();

    private:
        static std::shared_ptr<ShaderProgram> GetFallbackUnlocked(ShaderStage stage);

        using ShaderMap = std::unordered_map<ShaderCompileDesc, std::shared_ptr<ShaderProgram>, ShaderCompileDescHasher>;
        using PendingMap = std::unordered_map<ShaderCompileDesc, std::shared_future<std::shared_ptr<ShaderProgram>>, ShaderCompileDescHasher>;

        static ShaderMap g_shaderMap;
        static PendingMap g_pendingLoads;
        static std::unordered_map<ShaderStage, std::shared_ptr<ShaderProgram>> g_fallbacks;
        static std::shared_ptr<IShaderProvider> g_provider;
        static uint64_t g_epoch;
        static std::shared_mutex g_mutex;
    };
}
