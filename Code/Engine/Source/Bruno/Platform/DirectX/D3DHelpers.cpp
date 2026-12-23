#include "brpch.h"
#include "D3DHelpers.h"

#include "GraphicsDevice.h"
#include "Berta/Core/Base.h"
#include "Berta/Core/Log.h"
#include "Bruno/Core/StringHelpers.h"

namespace Bruno
{
    void ThrowIfFailed(HRESULT hr)
    {
#if BR_DEBUG
        if (hr == DXGI_ERROR_DEVICE_REMOVED ||
            hr == DXGI_ERROR_DEVICE_HUNG ||
            hr == DXGI_ERROR_DEVICE_RESET ||
            hr == DXGI_ERROR_DRIVER_INTERNAL_ERROR)
        {
            auto nativeDevice = Graphics::GetDevice()->GetNativeDevice();
            
            const HRESULT reason = nativeDevice->GetDeviceRemovedReason();
            auto safeUtf8 = [](const wchar_t* wstr) -> std::string
            {
                return (wstr && wstr[0] != L'\0')
                    ? Bruno::ToUtf8(wstr)
                    : std::string("Unnamed");
            };
            std::string report;
            report.reserve(1024);
            std::format_to(
                std::back_inserter(report),
                "[DRED] Device removed (hr=0x{:08X}, reason=0x{:08X})",
                static_cast<uint32_t>(hr),
                static_cast<uint32_t>(reason));
            
            Microsoft::WRL::ComPtr<ID3D12DeviceRemovedExtendedData> dred;
            if (SUCCEEDED(nativeDevice->QueryInterface(IID_PPV_ARGS(&dred))))
            {
                D3D12_DRED_AUTO_BREADCRUMBS_OUTPUT breadcrumbs = {};
                if (SUCCEEDED(dred->GetAutoBreadcrumbsOutput(&breadcrumbs)))
                {
                    for (const auto* node = breadcrumbs.pHeadAutoBreadcrumbNode; node != nullptr; node = node->pNext)
                    {
                        const UINT32 lastOp = node->pLastBreadcrumbValue ? *node->pLastBreadcrumbValue : 0;

                        // Opcional: omite command lists completadas para no enterrar la que falló con GBV
                        if (node->BreadcrumbCount > 0 && lastOp >= node->BreadcrumbCount)
                            continue;
                        
                        std::format_to(
                            std::back_inserter(report),
                            "\n  [DRED] CmdList: {} | Ultimo comando ejecutado: {}/{}",
                            safeUtf8(node->pCommandListDebugNameW),
                            lastOp,
                            node->BreadcrumbCount);
                        if (node->pCommandHistory && node->BreadcrumbCount > 0)
                        {
                            const UINT32 clampedLast = (std::min)(lastOp, node->BreadcrumbCount);
                            const UINT32 start = (clampedLast > 5) ? (clampedLast - 5) : 0;
                            const UINT32 end = (std::min)(node->BreadcrumbCount, clampedLast + 3);

                            for (UINT32 i = start; i < end; ++i)
                            {
                                std::format_to(
                                    std::back_inserter(report),
                                    "\n     Op[{}] = {}",
                                    i,
                                    static_cast<int>(node->pCommandHistory[i]));
                            }
                        }
                    }
                }

                D3D12_DRED_PAGE_FAULT_OUTPUT pageFault = {};
                if (SUCCEEDED(dred->GetPageFaultAllocationOutput(&pageFault)) && pageFault.PageFaultVA != 0)
                {
                    std::format_to(
                        std::back_inserter(report),
                        "\n  [DRED] PageFaultVA: 0x{:016X}",
                        pageFault.PageFaultVA);

                    for (const auto* n = pageFault.pHeadExistingAllocationNode;
                         n != nullptr;
                         n = n->pNext)
                    {
                        if (n->ObjectNameW)
                        {
                            std::format_to(
                                std::back_inserter(report),
                                "\n     [Existente] {}",
                                safeUtf8(n->ObjectNameW));
                        }
                    }

                    for (const auto* n = pageFault.pHeadRecentFreedAllocationNode;
                         n != nullptr;
                         n = n->pNext)
                    {
                        if (n->ObjectNameW)
                        {
                            std::format_to(
                                std::back_inserter(report),
                                "\n     [Liberado]  {}",
                                safeUtf8(n->ObjectNameW));
                        }
                    }
                }

                // Un único evento atómico + Flush() automático antes de lanzar la excepción
                BR_CORE_ERROR("{}", report);
            }
        }
#endif
        
        if (FAILED(hr))
        {
            throw com_exception(hr);
        }
    }
}
