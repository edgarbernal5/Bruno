#include "brpch.h"
#include "AssetPayloadSerializerRegistry.h"

#include "EnumTypes.h"

namespace Bruno
{
    void AssetPayloadSerializerRegistry::Register(std::shared_ptr<IAssetPayloadSerializer> serializer)
    {
        if (!serializer)
        {
            return;
        }
        
        m_serializers[serializer->GetTargetAssetType()] = std::move(serializer);
    }

    const IAssetPayloadSerializer* AssetPayloadSerializerRegistry::Find(AssetType type) const
    {
        auto it = m_serializers.find(type);
        if (it == m_serializers.end())
        {
            return nullptr;
        }
        
        return it->second.get();
    }
}
