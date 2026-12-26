#include "brpch.h"
#include "ShaderCompiler.h"

#include <cwctype>
#include <unordered_set>

namespace Bruno
{
    namespace
    {
        std::filesystem::path StripTrailingSeparator(std::filesystem::path path)
        {
            path = path.lexically_normal();
            if (!path.has_filename() && path.has_parent_path())
            {
                path = path.parent_path();
            }
            return path;
        }

        std::filesystem::path NormalizeAbsolutePath(const std::filesystem::path& path)
        {
            if (path.empty())
            {
                return {};
            }

            std::error_code ec;
            const std::filesystem::path absPath = std::filesystem::absolute(path, ec);
            if (ec)
            {
                return StripTrailingSeparator(path);
            }

            const std::filesystem::path canonical = std::filesystem::weakly_canonical(absPath, ec);
            return StripTrailingSeparator(ec ? absPath : canonical);
        }

        bool IsExistingDirectory(const std::filesystem::path& path)
        {
            std::error_code ec;
            return !path.empty() && std::filesystem::is_directory(path, ec) && !ec;
        }

        bool EqualsSegment(std::wstring_view a, std::wstring_view b) noexcept
        {
            if (a.size() != b.size())
            {
                return false;
            }
            for (size_t i = 0; i < a.size(); ++i)
            {
                wchar_t ca = a[i];
                wchar_t cb = b[i];
#ifdef _WIN32
                ca = static_cast<wchar_t>(std::towlower(static_cast<wint_t>(ca)));
                cb = static_cast<wchar_t>(std::towlower(static_cast<wint_t>(cb)));
#endif
                if (ca != cb)
                {
                    return false;
                }
            }
            return true;
        }

        std::wstring MakePathKey(const std::filesystem::path& path)
        {
            std::wstring key = path.lexically_normal().generic_wstring();
#ifdef _WIN32
            for (wchar_t& ch : key)
            {
                ch = static_cast<wchar_t>(std::towlower(static_cast<wint_t>(ch)));
            }
#endif
            return key;
        }

        // Compara por componentes (sin falsos positivos tipo "Content" vs "Content2")
        std::optional<std::filesystem::path> TryStripDirectoryPrefix(
            const std::filesystem::path& candidate,
            const std::filesystem::path& root)
        {
            if (candidate.empty() || root.empty())
            {
                return std::nullopt;
            }

            const std::filesystem::path normCandidate = StripTrailingSeparator(candidate);
            const std::filesystem::path normRoot = StripTrailingSeparator(root);

            auto rIt = normRoot.begin();
            auto cIt = normCandidate.begin();

            while (rIt != normRoot.end())
            {
                if (cIt == normCandidate.end() || !EqualsSegment(cIt->wstring(), rIt->wstring()))
                {
                    return std::nullopt;
                }
                ++rIt;
                ++cIt;
            }

            if (cIt == normCandidate.end())
            {
                return std::nullopt;
            }

            std::filesystem::path relative;
            for (; cIt != normCandidate.end(); ++cIt)
            {
                relative /= *cIt;
            }
            return relative.lexically_normal();
        }

        // Intercepta cada #include resuelto por DXC y aplica precedencia EngineOverrides -> EngineContentDir
        class TrackingIncludeHandler final
            : public Microsoft::WRL::RuntimeClass<
                Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>,
                IDxcIncludeHandler>
        {
        public:
            TrackingIncludeHandler(
                Microsoft::WRL::ComPtr<IDxcUtils> utils,
                Microsoft::WRL::ComPtr<IDxcIncludeHandler> defaultHandler,
                std::filesystem::path baseDirectory,
                std::filesystem::path engineContentDir,
                std::filesystem::path engineOverrideDir)
                : m_utils(std::move(utils))
                , m_defaultHandler(std::move(defaultHandler))
                , m_baseDirectory(std::move(baseDirectory))
                , m_engineContentDir(std::move(engineContentDir))
                , m_engineOverrideDir(std::move(engineOverrideDir))
            {
            }

            HRESULT STDMETHODCALLTYPE LoadSource(
                LPCWSTR pFilename,
                IDxcBlob** ppIncludeSource) override
            {
                if (!m_defaultHandler || !pFilename || !ppIncludeSource)
                {
                    return E_INVALIDARG;
                }

                std::filesystem::path candidate(pFilename);
                if (candidate.is_relative() && !m_baseDirectory.empty())
                {
                    candidate = m_baseDirectory / candidate;
                }
                candidate = candidate.lexically_normal();

                // Redirección transparente si un .hlsli bajo EngineContentDir tiene override en el proyecto
                if (m_utils && !m_engineContentDir.empty() && !m_engineOverrideDir.empty())
                {
                    if (auto relToEngine = TryStripDirectoryPrefix(candidate, m_engineContentDir))
                    {
                        std::error_code ec;
                        const std::filesystem::path overrideCandidate = m_engineOverrideDir / *relToEngine;
                        if (std::filesystem::is_regular_file(overrideCandidate, ec) && !ec)
                        {
                            Microsoft::WRL::ComPtr<IDxcBlobEncoding> overrideBlob;
                            const HRESULT loadHr = m_utils->LoadFile(
                                overrideCandidate.c_str(),
                                nullptr,
                                &overrideBlob);

                            if (SUCCEEDED(loadHr) && overrideBlob)
                            {
                                RecordIncludedFile(NormalizeAbsolutePath(overrideCandidate));
                                return overrideBlob.CopyTo(ppIncludeSource);
                            }
                        }
                    }
                }

                const HRESULT hr = m_defaultHandler->LoadSource(pFilename, ppIncludeSource);
                if (SUCCEEDED(hr))
                {
                    RecordIncludedFile(NormalizeAbsolutePath(candidate));
                }
                return hr;
            }

            const std::vector<std::filesystem::path>& GetIncludedFiles() const noexcept
            {
                return m_includedFiles;
            }

        private:
            void RecordIncludedFile(const std::filesystem::path& path)
            {
                const std::wstring key = MakePathKey(path);
                if (m_seenPaths.insert(key).second)
                {
                    m_includedFiles.push_back(path);
                }
            }

            Microsoft::WRL::ComPtr<IDxcUtils> m_utils;
            Microsoft::WRL::ComPtr<IDxcIncludeHandler> m_defaultHandler;
            std::filesystem::path m_baseDirectory;
            std::filesystem::path m_engineContentDir;
            std::filesystem::path m_engineOverrideDir;
            std::unordered_set<std::wstring> m_seenPaths;
            std::vector<std::filesystem::path> m_includedFiles;
        };
    }
    
    ShaderCompiler::ShaderCompiler()
    {
        // Inicializamos las fábricas de DXC
        DxcCreateInstance(CLSID_DxcUtils, IID_PPV_ARGS(&m_utils));
        DxcCreateInstance(CLSID_DxcCompiler, IID_PPV_ARGS(&m_compiler));
        m_utils->CreateDefaultIncludeHandler(&m_includeHandler);
    }

    void ShaderCompiler::SetIncludeContext(ShaderIncludeContext context)
    {
        context.EngineContentDir = NormalizeAbsolutePath(context.EngineContentDir);
        context.EngineOverrideDir = NormalizeAbsolutePath(context.EngineOverrideDir);
        for (auto& dir : context.AdditionalIncludeDirs)
        {
            dir = NormalizeAbsolutePath(dir);
        }
        m_includeContext = std::move(context);
    }

    Microsoft::WRL::ComPtr<IDxcBlob> ShaderCompiler::CompileFromFile(std::wstring_view filePath, std::wstring_view entryPoint, std::wstring_view targetProfile) 
    {
        // 1. Cargar el archivo fuente
        Microsoft::WRL::ComPtr<IDxcBlobEncoding> sourceBlob;
        HRESULT hr = m_utils->LoadFile(filePath.data(), nullptr, &sourceBlob);
        if (FAILED(hr))
        {
            throw std::runtime_error("Fallo al abrir el archivo del shader.");
        }

        // 2. Configurar los argumentos del compilador (DXC)
        std::vector<LPCWSTR> arguments = {
            filePath.data(),            // Nombre del archivo
            L"-E", entryPoint.data(),   // Entry point (ej: main)
            L"-T", targetProfile.data(),// Target profile (ej: vs_6_0)
            L"-Zi",                     // Habilitar info de debug
            L"-Qstrip_reflect",         // Optimización: quitar reflection del blob principal
            L"-Od"                      // Deshabilitar optimizaciones (útil en Debug)
        };

        DxcBuffer sourceBuffer;
        sourceBuffer.Ptr = sourceBlob->GetBufferPointer();
        sourceBuffer.Size = sourceBlob->GetBufferSize();
        sourceBuffer.Encoding = DXC_CP_ACP; 

        // 3. Compilar
        Microsoft::WRL::ComPtr<IDxcResult> results;
        m_compiler->Compile(
            &sourceBuffer, 
            arguments.data(), 
            static_cast<UINT32>(arguments.size()), 
            m_includeHandler.Get(), 
            IID_PPV_ARGS(&results)
        );

        // 4. Revisar Errores
        Microsoft::WRL::ComPtr<IDxcBlobUtf8> errors = nullptr;
        results->GetOutput(DXC_OUT_ERRORS, IID_PPV_ARGS(&errors), nullptr);
        if (errors != nullptr && errors->GetStringLength() != 0)
        {
            std::cerr << "Shader Compilation Error:\n" << errors->GetStringPointer() << std::endl;
        }

        // 5. Verificar si falló internamente
        results->GetStatus(&hr);
        if (FAILED(hr))
        {
            throw std::runtime_error("El shader falló al compilar.");
        }

        // 6. Extraer el código binario compilado (DXIL)
        Microsoft::WRL::ComPtr<IDxcBlob> shaderCode;
        results->GetOutput(DXC_OUT_OBJECT, IID_PPV_ARGS(&shaderCode), nullptr);

        return shaderCode;
    }

    ShaderCompileResult ShaderCompiler::CompileFromFileWithDependencies(const std::filesystem::path& filePath, std::wstring_view entryPoint, std::wstring_view profile, const ShaderIncludeContext* includeContextOverride) const
    {
        ShaderCompileResult output{};

        const std::filesystem::path absFilePath = NormalizeAbsolutePath(filePath);
        const std::wstring absFileStr = absFilePath.wstring();

        Microsoft::WRL::ComPtr<IDxcBlobEncoding> sourceBlob;
        if (FAILED(m_utils->LoadFile(absFileStr.c_str(), nullptr, &sourceBlob)) || !sourceBlob)
        {
            BR_CORE_ERROR("ShaderCompiler: No se pudo leer '{}'.", absFilePath.string());
            return output;
        }

        Microsoft::WRL::ComPtr<IDxcIncludeHandler> defaultInclude;
        if (FAILED(m_utils->CreateDefaultIncludeHandler(&defaultInclude)) || !defaultInclude)
        {
            return output;
        }

        const ShaderIncludeContext& activeCtx = includeContextOverride
            ? *includeContextOverride
            : m_includeContext;

        const std::filesystem::path baseDir = absFilePath.parent_path();
        const std::filesystem::path normEngineContent = NormalizeAbsolutePath(activeCtx.EngineContentDir);
        const std::filesystem::path normEngineOverride = NormalizeAbsolutePath(activeCtx.EngineOverrideDir);

        auto trackingHandler = Microsoft::WRL::Make<TrackingIncludeHandler>(
            m_utils,
            defaultInclude,
            baseDir,
            normEngineContent,
            normEngineOverride);

        // Construir y deduplicar todas las rutas -I antes de guardar sus .c_str() en args
        std::vector<std::wstring> ownedIncludeDirs;
        std::unordered_set<std::wstring> seenIncludeKeys;

        auto pushIncludeDir = [&](const std::filesystem::path& dir)
        {
            if (!IsExistingDirectory(dir))
            {
                return;
            }
            const std::filesystem::path normDir = NormalizeAbsolutePath(dir);
            if (seenIncludeKeys.insert(MakePathKey(normDir)).second)
            {
                ownedIncludeDirs.push_back(normDir.wstring());
            }
        };

        // Precedencia: 1) carpeta del shader, 2) EngineOverrides/Shaders, 3) EngineContentDir/Shaders, 4) extras
        pushIncludeDir(baseDir);
        if (!normEngineOverride.empty())
        {
            pushIncludeDir(normEngineOverride / L"Shaders");
        }
        if (!normEngineContent.empty())
        {
            pushIncludeDir(normEngineContent / L"Shaders");
        }
        for (const auto& extraDir : activeCtx.AdditionalIncludeDirs)
        {
            pushIncludeDir(extraDir);
        }

        const std::wstring entryStr(entryPoint);
        const std::wstring profileStr(profile);

        std::vector<LPCWSTR> args;
        args.reserve(10u + ownedIncludeDirs.size() * 2u);
        args.push_back(absFileStr.c_str());
        args.push_back(L"-E");
        args.push_back(entryStr.c_str());
        args.push_back(L"-T");
        args.push_back(profileStr.c_str());

        for (const std::wstring& includeDir : ownedIncludeDirs)
        {
            args.push_back(L"-I");
            args.push_back(includeDir.c_str());
        }

#ifdef _DEBUG
        args.push_back(DXC_ARG_DEBUG);
        args.push_back(DXC_ARG_SKIP_OPTIMIZATIONS);
#else
        args.push_back(DXC_ARG_OPTIMIZATION_LEVEL3);
#endif

        BOOL encodingKnown = FALSE;
        UINT32 detectedEncoding = DXC_CP_ACP;
        sourceBlob->GetEncoding(&encodingKnown, &detectedEncoding);

        DxcBuffer sourceBuffer{};
        sourceBuffer.Ptr = sourceBlob->GetBufferPointer();
        sourceBuffer.Size = sourceBlob->GetBufferSize();
        sourceBuffer.Encoding = encodingKnown ? detectedEncoding : DXC_CP_ACP;

        Microsoft::WRL::ComPtr<IDxcResult> compileResult;
        const HRESULT compileHr = m_compiler->Compile(
            &sourceBuffer,
            args.data(),
            static_cast<UINT32>(args.size()),
            trackingHandler.Get(),
            IID_PPV_ARGS(&compileResult));

        if (FAILED(compileHr) || !compileResult)
        {
            BR_CORE_ERROR("ShaderCompiler: Error interno DXC compilando '{}'.", absFilePath.string());
            return output;
        }

        Microsoft::WRL::ComPtr<IDxcBlobUtf8> errors;
        compileResult->GetOutput(DXC_OUT_ERRORS, IID_PPV_ARGS(&errors), nullptr);
        if (errors && errors->GetStringLength() > 0)
        {
            BR_CORE_ERROR("ShaderCompiler ({}):\n{}", absFilePath.string(), errors->GetStringPointer());
        }

        HRESULT status = E_FAIL;
        compileResult->GetStatus(&status);
        if (FAILED(status))
        {
            return output;
        }

        if (FAILED(compileResult->GetOutput(DXC_OUT_OBJECT, IID_PPV_ARGS(&output.Bytecode), nullptr)) ||
            !output.Bytecode || output.Bytecode->GetBufferSize() == 0)
        {
            return output;
        }

        output.IncludedFiles = trackingHandler->GetIncludedFiles();
        output.Success = true;
        return output;
    }
}
