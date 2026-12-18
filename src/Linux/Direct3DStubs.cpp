// The shared presenter still contains its Direct3D 12 path. Linux never selects
// it (hwModernGraphicsGetGraphicsApi() is always Vulkan), so device creation
// fails cleanly and the vendor upscaling SDK wrappers report "unavailable".
#include <windows.h>
#include <d3d12.h>
#include <dxgi1_6.h>
#include <d3dcompiler.h>
#include <dxguids/dxguids.h>
#include "ModernDlaa.h"
#include "ModernUpscaler.h"
#include "ModernFrameGeneration.h"
#include "GpuMemoryAllocator.h"

extern "C" {
HRESULT WINAPI D3D12CreateDevice(IUnknown *, D3D_FEATURE_LEVEL, REFIID, void **device)
{
    if (device) *device = nullptr;
    return E_NOTIMPL;
}
HRESULT WINAPI D3D12SerializeRootSignature(const D3D12_ROOT_SIGNATURE_DESC *, D3D_ROOT_SIGNATURE_VERSION,
    ID3DBlob **blob, ID3DBlob **)
{
    if (blob) *blob = nullptr;
    return E_NOTIMPL;
}
HRESULT WINAPI CreateDXGIFactory1(REFIID, void **factory) { if (factory) *factory = nullptr; return E_NOTIMPL; }
HRESULT WINAPI CreateDXGIFactory2(UINT, REFIID, void **factory) { if (factory) *factory = nullptr; return E_NOTIMPL; }
HRESULT WINAPI D3DCreateBlob(SIZE_T, ID3DBlob **blob) { if (blob) *blob = nullptr; return E_NOTIMPL; }
HRESULT WINAPI D3DCompile(LPCVOID, SIZE_T, LPCSTR, const D3D_SHADER_MACRO *, ID3DInclude *, LPCSTR, LPCSTR,
    UINT, UINT, ID3DBlob **code, ID3DBlob **)
{
    if (code) *code = nullptr;
    return E_NOTIMPL;
}
}

namespace hwmodern {
namespace { const char unavailable[] = "not available on Linux"; }

void dlaaEarlyInitialize() {}
void dlaaSetMode(int) {}
void dlaaSetRayReconstructionEnabled(bool) {}
void dlaaSetCameraHistory(const float[16], float, float, const float[16], float, float) {}
void dlaaSetFrameGenerationEnabled(bool) {}
bool dlaaFrameGenerationAvailable() { return false; }
bool dlaaFrameGenerationActive() { return false; }
bool dlaaFrameGenerationFailed() { return false; }
bool dlaaFrameGenerationDisableFailed() { return false; }
const char *dlaaFrameGenerationReason() { return unavailable; }
unsigned long long dlaaFrameGenerationPresentedFrames() { return 0; }
unsigned long long dlaaFrameGenerationApplicationFrames() { return 0; }
void dlaaFrameGenerationBeginFrame(unsigned long long) {}
bool dlaaFrameGenerationPrepare(ID3D12GraphicsCommandList *, ID3D12Resource *, ID3D12Resource *, ID3D12Resource *,
    unsigned, unsigned, unsigned, unsigned, float, float, float, bool, D3D12_RESOURCE_STATES,
    D3D12_RESOURCE_STATES, D3D12_RESOURCE_STATES) { return false; }
void dlaaFrameGenerationPresentBegin() {}
void dlaaFrameGenerationPresentEnd(bool) {}
bool dlaaSetDevice(ID3D12Device *, IDXGIAdapter1 *) { return false; }
void dlaaReleaseDevice() {}
bool dlaaEvaluateRayReconstruction(ID3D12GraphicsCommandList *, ID3D12Resource *, unsigned, unsigned, DXGI_FORMAT,
    ID3D12Resource *, ID3D12Resource *, ID3D12Resource *, ID3D12Resource *, ID3D12Resource *,
    float, float, float, float, bool) { return false; }
bool dlaaAvailable() { return false; }
bool dlaaActive() { return false; }
bool dlaaRayReconstructionAvailable() { return false; }

void upscalerSetRequestedMode(int) {}
bool upscalerSetDevice(ID3D12Device *, IDXGIAdapter1 *) { return false; }
void upscalerReleaseDevice() {}
bool upscalerCreateOutput(ID3D12DescriptorHeap *, unsigned, unsigned, unsigned, unsigned) { return false; }
void upscalerReleaseOutput() {}
bool upscalerGetRenderSize(int, unsigned width, unsigned height, unsigned *renderWidth, unsigned *renderHeight)
{
    if (renderWidth) *renderWidth = width;
    if (renderHeight) *renderHeight = height;
    return false;
}
bool upscalerEvaluate(ID3D12GraphicsCommandList *, ID3D12Resource *, unsigned, unsigned, DXGI_FORMAT,
    ID3D12Resource *, ID3D12Resource *, ID3D12Resource *, float, float, float, float, bool) { return false; }
bool upscalerAvailableForMode(int) { return false; }
bool upscalerActive() { return false; }
UpscalerBackend upscalerResolvedBackend() { return UpscalerBackend::None; }
const char *upscalerResolvedName() { return unavailable; }
ID3D12Resource *upscalerOutputResource() { return nullptr; }

bool fsrFrameGenerationCreateSwapchain(IDXGIFactory *, ID3D12CommandQueue *, HWND, const DXGI_SWAP_CHAIN_DESC1 *,
    IDXGISwapChain4 **) { return false; }
void fsrFrameGenerationRelease() {}
void fsrFrameGenerationSetEnabled(bool) {}
void fsrFrameGenerationSuspend() {}
bool fsrFrameGenerationPrepare(ID3D12GraphicsCommandList *, IDXGISwapChain4 *, ID3D12Resource *, ID3D12Resource *,
    ID3D12Resource *, unsigned, unsigned, unsigned, unsigned, float, float, float, float, bool, unsigned long long,
    const FsrFrameGenerationCamera *) { return false; }
bool fsrFrameGenerationAvailable() { return false; }
bool fsrFrameGenerationActive() { return false; }
bool fsrFrameGenerationFailed() { return false; }
bool fsrFrameGenerationDisableFailed() { return false; }
const char *fsrFrameGenerationReason() { return unavailable; }
FsrFrameGenerationStats fsrFrameGenerationStats() { return {}; }

namespace detail { struct GpuMemoryAllocatorState {}; }
HRESULT GpuMemoryAllocator::initialize(ID3D12Device *, IDXGIAdapter *) { return E_NOTIMPL; }
HRESULT GpuMemoryAllocator::createResource(const D3D12_HEAP_PROPERTIES &, D3D12_HEAP_FLAGS,
    const D3D12_RESOURCE_DESC &, D3D12_RESOURCE_STATES, const D3D12_CLEAR_VALUE *,
    Microsoft::WRL::ComPtr<ID3D12Resource> &, GpuMemoryInitialization) const { return E_NOTIMPL; }
GpuMemoryAllocatorStatistics GpuMemoryAllocator::statistics() const { return {}; }
void GpuMemoryAllocator::setCurrentFrameIndex(unsigned) const {}
GpuMemoryResourceInfo gpuMemoryResourceInfo(ID3D12Resource *) noexcept { return {}; }
}
