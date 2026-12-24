#include "brpch.h"
#include "GraphicsPipelineState.h"

#include "D3DFunctions.h"
#include "RootSignature.h"
#include "GraphicsDevice.h"
#include "Shader.h"
#include "Bruno/Renderer/RHITypes.h"
#include "Bruno/Renderer/ShaderLibrary.h"

namespace Bruno
{
    namespace
    {
        constexpr uint32_t kMaxRenderTargets = 8u;

        inline float NormalizeZero(float v) noexcept
        {
            return (v == 0.0f) ? 0.0f : v;
        }

        inline uint64_t HashAsciiLowerFNV1a64(std::string_view sv) noexcept
        {
            uint64_t h = 14695981039346656037ULL;
            for (unsigned char c : sv)
            {
                if (c >= 'A' && c <= 'Z')
                {
                    c = static_cast<unsigned char>(c - 'A' + 'a');
                }
                h ^= c;
                h *= 1099511628211ULL;
            }
            return h;
        }

        inline bool EqualsAsciiCaseInsensitive(const char* a, const char* b) noexcept
        {
            if (a == b) return true;
            if (!a || !b) return false;
            while (*a && *b)
            {
                unsigned char ca = static_cast<unsigned char>(*a);
                unsigned char cb = static_cast<unsigned char>(*b);
                if (ca >= 'A' && ca <= 'Z') ca = static_cast<unsigned char>(ca - 'A' + 'a');
                if (cb >= 'A' && cb <= 'Z') cb = static_cast<unsigned char>(cb - 'A' + 'a');
                if (ca != cb) return false;
                ++a;
                ++b;
            }
            return *a == *b;
        }

        inline void HashShaderStage(
            size_t& seed,
            const std::shared_ptr<ShaderProgram>& program,
            const ShaderCompileDesc& desc)
        {
            if (program)
            {
                HashCombine(seed, static_cast<uint8_t>(1));
                const uint64_t keyHash = program->GetCompileHash();
                if (keyHash != 0)
                {
                    HashCombine(seed, keyHash);
                }
                else
                {
                    // Fallback seguro para programas sin CompileHash asignado
                    HashCombine(seed, reinterpret_cast<uintptr_t>(program.get()));
                }
                return;
            }

            if (desc)
            {
                HashCombine(seed, static_cast<uint8_t>(2));
                HashCombine(seed, desc.ComputeHash());
                return;
            }

            HashCombine(seed, static_cast<uint8_t>(0));
        }

        inline bool ShaderStagesEqual(
            const std::shared_ptr<ShaderProgram>& progA, const ShaderCompileDesc& descA,
            const std::shared_ptr<ShaderProgram>& progB, const ShaderCompileDesc& descB)
        {
            if (progA || progB)
            {
                if (!progA || !progB) return false;
                if (progA.get() == progB.get()) return true;
                const uint64_t ha = progA->GetCompileHash();
                const uint64_t hb = progB->GetCompileHash();
                return ha != 0 && ha == hb;
            }

            if (static_cast<bool>(descA) != static_cast<bool>(descB)) return false;
            return !descA || (descA.Normalized() == descB.Normalized());
        }
    }
    
    size_t GraphicsPipelineStateDesc::ComputeHash() const
    {
        size_t seed = 0;

        // Puntero del Root Signature 
        // (Es seguro usar la dirección de memoria porque la Library los mantiene vivos siempre)
        HashCombine(seed, reinterpret_cast<size_t>(RootSignature));

        HashShaderStage(seed, VertexShader, VertexShaderDesc);
        HashShaderStage(seed, PixelShader, PixelShaderDesc);

        HashCombine(seed, static_cast<uint32_t>(RasterizerDesc.CullMode));
        HashCombine(seed, static_cast<uint32_t>(RasterizerDesc.FillMode));
        HashCombine(seed, RasterizerDesc.DepthBias);
        HashCombine(seed, NormalizeZero(RasterizerDesc.DepthBiasClamp));
        HashCombine(seed, NormalizeZero(RasterizerDesc.SlopeScaledDepthBias));
        HashCombine(seed, RasterizerDesc.FrontCounterClockwise);
        HashCombine(seed, RasterizerDesc.DepthClipEnable);

        HashCombine(seed, static_cast<uint32_t>(BlendState.Mode));
        HashCombine(seed, static_cast<uint32_t>(DepthState.Mode));
        HashCombine(seed, static_cast<uint32_t>(DepthState.Func));

        HashCombine(seed, static_cast<uint32_t>(Topology));

        const uint32_t rtCount = std::min<uint32_t>(NumRenderTargets, kMaxRenderTargets);
        HashCombine(seed, rtCount);
        for (uint32_t i = 0; i < rtCount; ++i)
        {
            HashCombine(seed, static_cast<uint32_t>(RTVFormats[i]));
        }
        HashCombine(seed, static_cast<uint32_t>(DSVFormat));

        HashCombine(seed, MultiSample.Count);
        HashCombine(seed, MultiSample.Quality);

        HashCombine(seed, InputLayout.size());
        for (const auto& element : InputLayout)
        {
            const std::string_view semantic = element.SemanticName
                ? std::string_view(element.SemanticName)
                : std::string_view{};
            HashCombine(seed, HashAsciiLowerFNV1a64(semantic));
            HashCombine(seed, element.SemanticIndex);
            HashCombine(seed, static_cast<uint32_t>(element.Format));
            HashCombine(seed, element.InputSlot);
            HashCombine(seed, element.AlignedByteOffset);
            HashCombine(seed, static_cast<uint32_t>(element.Classification));
            HashCombine(seed, element.InstanceStepRate);
        }

        return seed;
    }

    bool GraphicsPipelineStateDesc::operator==(const GraphicsPipelineStateDesc& other) const
    {
        if (RootSignature != other.RootSignature) return false;
        if (!ShaderStagesEqual(VertexShader, VertexShaderDesc, other.VertexShader, other.VertexShaderDesc)) return false;
        if (!ShaderStagesEqual(PixelShader, PixelShaderDesc, other.PixelShader, other.PixelShaderDesc)) return false;

        if (RasterizerDesc.CullMode != other.RasterizerDesc.CullMode ||
            RasterizerDesc.FillMode != other.RasterizerDesc.FillMode ||
            RasterizerDesc.DepthBias != other.RasterizerDesc.DepthBias ||
            RasterizerDesc.DepthBiasClamp != other.RasterizerDesc.DepthBiasClamp ||
            RasterizerDesc.SlopeScaledDepthBias != other.RasterizerDesc.SlopeScaledDepthBias ||
            RasterizerDesc.FrontCounterClockwise != other.RasterizerDesc.FrontCounterClockwise ||
            RasterizerDesc.DepthClipEnable != other.RasterizerDesc.DepthClipEnable)
        {
            return false;
        }

        if (BlendState.Mode != other.BlendState.Mode ||
            DepthState.Mode != other.DepthState.Mode ||
            DepthState.Func != other.DepthState.Func ||
            Topology != other.Topology)
        {
            return false;
        }

        const uint32_t rtCount = std::min<uint32_t>(NumRenderTargets, kMaxRenderTargets);
        const uint32_t otherRtCount = std::min<uint32_t>(other.NumRenderTargets, kMaxRenderTargets);
        if (rtCount != otherRtCount) return false;
        for (uint32_t i = 0; i < rtCount; ++i)
        {
            if (RTVFormats[i] != other.RTVFormats[i]) return false;
        }

        if (DSVFormat != other.DSVFormat ||
            MultiSample.Count != other.MultiSample.Count ||
            MultiSample.Quality != other.MultiSample.Quality)
        {
            return false;
        }

        if (InputLayout.size() != other.InputLayout.size()) return false;
        for (size_t i = 0; i < InputLayout.size(); ++i)
        {
            const auto& a = InputLayout[i];
            const auto& b = other.InputLayout[i];
            if (!EqualsAsciiCaseInsensitive(a.SemanticName, b.SemanticName) ||
                a.SemanticIndex != b.SemanticIndex ||
                a.Format != b.Format ||
                a.InputSlot != b.InputSlot ||
                a.AlignedByteOffset != b.AlignedByteOffset ||
                a.Classification != b.Classification ||
                a.InstanceStepRate != b.InstanceStepRate)
            {
                return false;
            }
        }

        return true;
    }

    GraphicsPipelineState::GraphicsPipelineState(GraphicsDevice& device) :
        m_device(device)
    {
    }

    void GraphicsPipelineState::Initialize(const GraphicsPipelineStateDesc& psoDesc)
    {
        if (!psoDesc.RootSignature)
        {
            BR_CORE_ERROR("GraphicsPipelineState::Initialize: RootSignature es nullptr.");
            return;
        }
        
        D3D12_GRAPHICS_PIPELINE_STATE_DESC d3dDesc = {};
        
        std::vector<D3D12_INPUT_ELEMENT_DESC> dx12Layout;
        dx12Layout.reserve(psoDesc.InputLayout.size());
        
        for (const auto& element : psoDesc.InputLayout)
        {
            D3D12_INPUT_ELEMENT_DESC dxDesc = {};
            dxDesc.SemanticName = element.SemanticName;
            dxDesc.SemanticIndex = element.SemanticIndex;
            dxDesc.Format = D3DFunctions::GetDX12VertexFormat(element.Format);
            dxDesc.InputSlot = element.InputSlot;
    
            dxDesc.AlignedByteOffset = (element.AlignedByteOffset == AppendAlignedElement) 
                                        ? D3D12_APPEND_ALIGNED_ELEMENT 
                                        : element.AlignedByteOffset;
                                
            dxDesc.InputSlotClass = (element.Classification == InputClassification::PerVertex)
                                        ? D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA
                                        : D3D12_INPUT_CLASSIFICATION_PER_INSTANCE_DATA;
                                
            dxDesc.InstanceDataStepRate = element.InstanceStepRate;
    
            dx12Layout.push_back(dxDesc);
        }
        
        d3dDesc.InputLayout = { dx12Layout.data(), static_cast<UINT>(dx12Layout.size()) };
        d3dDesc.pRootSignature = psoDesc.RootSignature->GetNative();
        
        // Mantenemos vivos los shared_ptr hasta que CreateGraphicsPipelineState retorne
        std::shared_ptr<ShaderProgram> vertexShader = psoDesc.VertexShader
            ? psoDesc.VertexShader
            : (psoDesc.VertexShaderDesc ? ShaderLibrary::GetOrLoad(psoDesc.VertexShaderDesc) : nullptr);

        std::shared_ptr<ShaderProgram> pixelShader = psoDesc.PixelShader
            ? psoDesc.PixelShader
            : (psoDesc.PixelShaderDesc ? ShaderLibrary::GetOrLoad(psoDesc.PixelShaderDesc) : nullptr);

        if (!vertexShader || !vertexShader->IsValid())
        {
            BR_CORE_ERROR("GraphicsPipelineState::Initialize: VertexShader inválido o faltante.");
            return;
        }
        d3dDesc.VS = vertexShader->GetNativeByteCode();

        // PixelShader es opcional (ej. pase de sombras CSM solo profundidad)
        if (psoDesc.PixelShader || psoDesc.PixelShaderDesc)
        {
            if (!pixelShader || !pixelShader->IsValid())
            {
                BR_CORE_ERROR("GraphicsPipelineState::Initialize: PixelShader inválido o faltante.");
                return;
            }
            d3dDesc.PS = pixelShader->GetNativeByteCode();
        }
        
        d3dDesc.RasterizerState = D3DFunctions::GetDX12RasterizerState(psoDesc.RasterizerDesc);
        d3dDesc.DepthStencilState = D3DFunctions::GetDX12DepthState(psoDesc.DepthState.Mode, psoDesc.DepthState.Func);
        d3dDesc.BlendState = D3DFunctions::GetDX12BlendState(psoDesc.BlendState.Mode);
        
        d3dDesc.PrimitiveTopologyType = D3DFunctions::GetPrimitiveTopologyType(psoDesc.Topology);
        
        d3dDesc.NumRenderTargets = psoDesc.NumRenderTargets;
        for (uint32_t i = 0; i < psoDesc.NumRenderTargets; ++i)
        {
            d3dDesc.RTVFormats[i] = D3DFunctions::GetDX12Format(psoDesc.RTVFormats[i]);
        }
        d3dDesc.DSVFormat = D3DFunctions::GetDX12Format(psoDesc.DSVFormat);
        d3dDesc.SampleDesc.Count = psoDesc.MultiSample.Count;
        d3dDesc.SampleDesc.Quality = psoDesc.MultiSample.Quality;
        d3dDesc.SampleMask = UINT_MAX;
        
        // Le pasamos el descriptor directamente a la API gráfica
        HRESULT hr = m_device.GetNativeDevice()->CreateGraphicsPipelineState(
            &d3dDesc, 
            IID_PPV_ARGS(&m_pso)
        );

        if (FAILED(hr))
        {
            // Aquí podrías agregar logs más detallados en el futuro
            throw std::runtime_error("Fallo al crear el Graphics Pipeline State.");
        }
    }
}
