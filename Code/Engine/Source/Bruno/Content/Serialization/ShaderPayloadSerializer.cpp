#include "brpch.h"
#include "ShaderPayloadSerializer.h"
#include "Bruno/Platform/DirectX/Shader.h"

namespace Bruno
{
    namespace
    {
        constexpr uint32_t kShdPayloadMagic   = 0x53484431u; // "SHD1"
        constexpr uint32_t kShdPayloadVersion = 1u;
    }

    AssetType ShaderPayloadSerializer::GetTargetAssetType() const
    {
        return AssetType::Shader;
    }

    bool ShaderPayloadSerializer::Serialize(const Asset& asset, std::vector<uint8_t>& outPayload, AssetSerializeOptions& outOptions) const
    {
        const auto* shader = dynamic_cast<const Shader*>(&asset);
        if (!shader)
        {
            return false;
        }

        const uint8_t* bytecodePtr = shader->GetBytecodeData();
        const size_t bytecodeSize = shader->GetBytecodeSize();
        if (!bytecodePtr || bytecodeSize == 0)
        {
            return false;
        }

        const uint32_t stage = static_cast<uint32_t>(shader->GetStage());
        const uint32_t shaderModel = shader->GetShaderModelVersion(); // Ej. 60 para 6_0
        const std::string& entryPoint = shader->GetEntryPoint();

        outPayload.clear();
        outOptions = {};
        outOptions.PreferCompression = true;

        AppendUint32(outPayload, kShdPayloadMagic);
        AppendUint32(outPayload, kShdPayloadVersion);
        AppendUint32(outPayload, stage);
        AppendUint32(outPayload, shaderModel);

        AppendUint32(outPayload, static_cast<uint32_t>(entryPoint.size()));
        if (!entryPoint.empty())
        {
            AppendBytes(outPayload, entryPoint.data(), entryPoint.size());
        }

        AppendUint64(outPayload, static_cast<uint64_t>(bytecodeSize));
        AppendBytes(outPayload, bytecodePtr, bytecodeSize);

        return true;
    }
}