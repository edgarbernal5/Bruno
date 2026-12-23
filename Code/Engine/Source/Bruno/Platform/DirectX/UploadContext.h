#pragma once

#include "CommandContext.h"

namespace Bruno
{
    class UploadContext : public CommandContext
    {
    public:
        UploadContext(GraphicsDevice& device);
        
        // Subir un buffer genérico (Vertex, Index, etc)
        void UploadBuffer(ID3D12Resource* destBuffer, const void* data, size_t size);
        
        // Subir una textura 2D manejando automáticamente los 256-bytes de alineación
        void UploadTexture(ID3D12Resource* destTexture, const D3D12_SUBRESOURCE_DATA& subResourceData);
        
        // Subir uno o varios subrecursos (mipmaps, texture arrays, cubemaps)
        // manejando alineación de filas (256 B) y entre subrecursos (512 B)
        void UploadTexture(
            ID3D12Resource* destTexture,
            const D3D12_SUBRESOURCE_DATA* subResourceData,
            uint32_t subResourceCount,
            uint32_t firstSubresource = 0);
        
        // ¡Se llama cuando la GPU ya avisó (Fence) que terminó de leer todo!
        void ClearGarbage();
        
    private:
        // Helper interno para crear memoria Upload visible a la CPU
        Microsoft::WRL::ComPtr<ID3D12Resource> CreateIntermediateBuffer(UINT64 sizeInBytes);

        // Aquí guardamos los búferes hasta que sea seguro borrarlos
        std::vector<Microsoft::WRL::ComPtr<ID3D12Resource>> m_intermediateBuffers;
    };
}
