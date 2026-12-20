#pragma once

#include <unordered_map>
#include <memory>

namespace Bruno
{
    class IAssetPayloadSerializer;

    class AssetPayloadSerializerRegistry
    {
    public:
        void Register(std::shared_ptr<IAssetPayloadSerializer> serializer);

        const IAssetPayloadSerializer* Find(AssetType type) const;

        template<typename TSerializer, typename... Args>
        void Emplace(Args&&... args)
        {
            Register(std::make_shared<TSerializer>(std::forward<Args>(args)...));
        }

    private:
        std::unordered_map<AssetType, std::shared_ptr<IAssetPayloadSerializer>> m_serializers;
    };
}