#include "brpch.h"
#include "ShaderCompiler.h"

#include <unordered_set>

namespace Bruno
{
    namespace
    {
        // Intercepta cada #include que resuelve DXC (incluyendo anidados e #ifdef)
        class TrackingIncludeHandler final
            : public Microsoft::WRL::RuntimeClass<
                Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>,
                IDxcIncludeHandler>
        {
        public:
            TrackingIncludeHandler(
                Microsoft::WRL::ComPtr<IDxcIncludeHandler> defaultHandler,
                std::filesystem::path baseDirectory)
                : m_defaultHandler(std::move(defaultHandler))
                , m_baseDirectory(std::move(baseDirectory))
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

                const HRESULT hr = m_defaultHandler->LoadSource(pFilename, ppIncludeSource);
                if (SUCCEEDED(hr))
                {
                    std::error_code ec;
                    std::filesystem::path resolved(pFilename);
                    if (resolved.is_relative())
                    {
                        resolved = m_baseDirectory / resolved;
                    }
                    const auto canonical = std::filesystem::weakly_canonical(resolved, ec);
                    const std::filesystem::path finalPath = ec ? resolved.lexically_normal() : canonical;

                    const std::wstring key = finalPath.wstring();
                    if (m_seenPaths.insert(key).second)
                    {
                        m_includedFiles.push_back(finalPath);
                    }
                }
                return hr;
            }

            const std::vector<std::filesystem::path>& GetIncludedFiles() const
            {
                return m_includedFiles;
            }

        private:
            Microsoft::WRL::ComPtr<IDxcIncludeHandler> m_defaultHandler;
            std::filesystem::path m_baseDirectory;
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

    ShaderCompileResult ShaderCompiler::CompileFromFileWithDependencies(const std::filesystem::path& filePath, std::wstring_view entryPoint, std::wstring_view profile) const
    {
        ShaderCompileResult output{};

        Microsoft::WRL::ComPtr<IDxcBlobEncoding> sourceBlob;
        if (FAILED(m_utils->LoadFile(filePath.c_str(), nullptr, &sourceBlob)) || !sourceBlob)
        {
            //BT_CORE_ERROR("ShaderCompiler: No se pudo leer '{}'.", filePath.string());
            return output;
        }

        Microsoft::WRL::ComPtr<IDxcIncludeHandler> defaultInclude;
        if (FAILED(m_utils->CreateDefaultIncludeHandler(&defaultInclude)) || !defaultInclude)
        {
            return output;
        }

        const std::filesystem::path baseDir = filePath.parent_path();
        auto trackingHandler = Microsoft::WRL::Make<TrackingIncludeHandler>(defaultInclude, baseDir);

        const std::wstring entryStr(entryPoint);
        const std::wstring profileStr(profile);
        const std::wstring includeDirStr = baseDir.wstring();

        std::vector<LPCWSTR> args;
        args.push_back(filePath.c_str());
        args.push_back(L"-E");
        args.push_back(entryStr.c_str());
        args.push_back(L"-T");
        args.push_back(profileStr.c_str());
        if (!includeDirStr.empty())
        {
            args.push_back(L"-I");
            args.push_back(includeDirStr.c_str());
        }
#ifdef _DEBUG
        args.push_back(DXC_ARG_DEBUG);
        args.push_back(DXC_ARG_SKIP_OPTIMIZATIONS);
#else
        args.push_back(DXC_ARG_OPTIMIZATION_LEVEL3);
#endif

        DxcBuffer sourceBuffer{};
        sourceBuffer.Ptr = sourceBlob->GetBufferPointer();
        sourceBuffer.Size = sourceBlob->GetBufferSize();
        sourceBuffer.Encoding = DXC_CP_ACP;

        Microsoft::WRL::ComPtr<IDxcResult> compileResult;
        const HRESULT compileHr = m_compiler->Compile(
            &sourceBuffer,
            args.data(),
            static_cast<UINT32>(args.size()),
            trackingHandler.Get(),
            IID_PPV_ARGS(&compileResult));

        if (FAILED(compileHr) || !compileResult)
        {
            //BT_CORE_ERROR("ShaderCompiler: Error interno DXC compilando '{}'.", filePath.string());
            return output;
        }

        Microsoft::WRL::ComPtr<IDxcBlobUtf8> errors;
        compileResult->GetOutput(DXC_OUT_ERRORS, IID_PPV_ARGS(&errors), nullptr);
        if (errors && errors->GetStringLength() > 0)
        {
            //BT_CORE_ERROR("ShaderCompiler ({}):\n{}", filePath.string(), errors->GetStringPointer());
        }

        HRESULT status = E_FAIL;
        compileResult->GetStatus(&status);
        if (FAILED(status))
        {
            return output;
        }

        if (FAILED(compileResult->GetOutput(DXC_OUT_OBJECT, IID_PPV_ARGS(&output.Bytecode), nullptr))
            || !output.Bytecode || output.Bytecode->GetBufferSize() == 0)
        {
            return output;
        }

        output.IncludedFiles = trackingHandler->GetIncludedFiles();
        output.Success = true;
        return output;
    }
}
