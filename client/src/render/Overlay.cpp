#include "pch.hpp"
#include "render/Overlay.hpp"
#include "render/Screenshot.hpp"
#include "core/Hooks.hpp"
#include "core/Log.hpp"

#include "imgui_impl_dx11.h"
#include "imgui_impl_dx12.h"

#pragma comment(lib, "d3d11.lib")
#include "render/PostFx.hpp"
#pragma comment(lib, "d3d12.lib")
#pragma comment(lib, "dxgi.lib")

namespace pc::overlay {
namespace {

// ---------------------------------------------------------------- hook plumbing
using Present_t = HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain*, UINT, UINT);
using Present1_t = HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain1*, UINT, UINT, const DXGI_PRESENT_PARAMETERS*);
using ResizeBuffers_t = HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain*, UINT, UINT, UINT, DXGI_FORMAT, UINT);
using ResizeBuffers1_t = HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain3*, UINT, UINT, UINT, DXGI_FORMAT, UINT, const UINT*, IUnknown* const*);
using ExecuteCommandLists_t = void(STDMETHODCALLTYPE*)(ID3D12CommandQueue*, UINT, ID3D12CommandList* const*);

Present_t o_present[2]{};
Present1_t o_present1[2]{};
ResizeBuffers_t o_resize[2]{};
ResizeBuffers1_t o_resize1[2]{};
ExecuteCommandLists_t o_exec = nullptr;

Callbacks g_cb{};
bool g_setupDone = false;
std::mutex g_captureMutex;
std::wstring g_capturePath;
thread_local int t_depth = 0;
thread_local bool t_inOverlay = false;

std::recursive_mutex g_renderMutex;
std::atomic<bool> g_shutdownRequested{false};
std::atomic<bool> g_shutdownDone{false};
HANDLE g_shutdownEvent = nullptr;
std::atomic<bool> g_hidden{false};
std::atomic<bool> g_screenshotRequested{false};
float g_fpsLimit = 0.f;              // this frame's limit, 0 = none (render thread)
LONGLONG g_pacedAt = 0;              // when the last limited frame was let through

// ---------------------------------------------------------------- captured D3D12 queues
struct QueueSeen { ID3D12CommandQueue* q; uint64_t count; };
std::mutex g_queueMutex;
std::array<QueueSeen, 8> g_queues{};
std::atomic<bool> g_wantQueues{true};

void STDMETHODCALLTYPE hk_ExecuteCommandLists(ID3D12CommandQueue* q, UINT n, ID3D12CommandList* const* lists) {
    if (!t_inOverlay && g_wantQueues.load(std::memory_order_relaxed) && q) {
        const D3D12_COMMAND_QUEUE_DESC d = q->GetDesc();
        if (d.Type == D3D12_COMMAND_LIST_TYPE_DIRECT) {
            std::lock_guard lock(g_queueMutex);
            bool found = false;
            for (auto& e : g_queues) if (e.q == q) { ++e.count; found = true; break; }
            if (!found) for (auto& e : g_queues) if (!e.q) { e.q = q; e.count = 1; break; }
        }
    }
    o_exec(q, n, lists);
}

// Looks for one of the captured queue pointers inside the swapchain object (it keeps its present queue).
// Plain function so SEH can be used.
int scanForPointer(const uintptr_t* obj, size_t words, const uintptr_t* wanted, int nWanted) {
    __try {
        for (size_t i = 0; i < words; ++i)
            for (int k = 0; k < nWanted; ++k)
                if (wanted[k] && obj[i] == wanted[k]) return k;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
    return -1;
}

// ---------------------------------------------------------------- render state
enum class Api { None, D3D11, D3D12 };

struct Frame12 {
    ID3D12CommandAllocator* alloc = nullptr;
    ID3D12Resource* buffer = nullptr;
    D3D12_CPU_DESCRIPTOR_HANDLE rtv{};
    UINT64 fence = 0;
};

struct State {
    Api api = Api::None;
    IDXGISwapChain* sc = nullptr;     // identity only, no reference held
    IDXGISwapChain3* sc3 = nullptr;   // referenced while initialised
    HWND hwnd = nullptr;
    UINT width = 0, height = 0, buffers = 0;
    DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
    bool needBuffers = false;
    bool imguiInit = false;

    ID3D11Device* dev11 = nullptr;
    ID3D11DeviceContext* ctx11 = nullptr;
    ID3D11RenderTargetView* rtv11 = nullptr;

    ID3D12Device* dev12 = nullptr;
    ID3D12CommandQueue* queue = nullptr;
    ID3D12DescriptorHeap* rtvHeap = nullptr;
    ID3D12DescriptorHeap* srvHeap = nullptr;
    UINT rtvInc = 0, srvInc = 0;
    std::vector<bool> srvUsed;
    ID3D12GraphicsCommandList* list = nullptr;
    ID3D12Fence* fence = nullptr;
    HANDLE fenceEvent = nullptr;
    UINT64 fenceValue = 0;
    std::vector<Frame12> frames;
} g;

bool g_contextCreated = false;
Status g_status;
std::mutex g_statusMutex;
uint64_t g_frameCount = 0;
LARGE_INTEGER g_qpf{}, g_fpsStart{};
uint64_t g_fpsFrames = 0;
IDXGISwapChain* g_otherSc = nullptr;
uint64_t g_otherScFrames = 0;
ULONGLONG g_lastMainPresent = 0;
bool g_loggedUnsupported = false;

template <class T> void safeRelease(T*& p) { if (p) { p->Release(); p = nullptr; } }

const char* formatName(DXGI_FORMAT f) {
    switch (f) {
    case DXGI_FORMAT_R8G8B8A8_UNORM: return "R8G8B8A8_UNORM";
    case DXGI_FORMAT_B8G8R8A8_UNORM: return "B8G8R8A8_UNORM";
    case DXGI_FORMAT_R10G10B10A2_UNORM: return "R10G10B10A2_UNORM";
    case DXGI_FORMAT_R16G16B16A16_FLOAT: return "R16G16B16A16_FLOAT";
    case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB: return "R8G8B8A8_UNORM_SRGB";
    case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB: return "B8G8R8A8_UNORM_SRGB";
    default: return "other";
    }
}

void setStatus(const std::string& api, const std::string& note = {}) {
    std::lock_guard lock(g_statusMutex);
    g_status.api = api;
    g_status.width = g.width;
    g_status.height = g.height;
    g_status.buffers = g.buffers;
    g_status.format = formatName(g.format);
    g_status.ready = g.api != Api::None;
    if (!note.empty()) g_status.note = note;
}

// ---------------------------------------------------------------- D3D12
void srvAlloc(ImGui_ImplDX12_InitInfo*, D3D12_CPU_DESCRIPTOR_HANDLE* cpu, D3D12_GPU_DESCRIPTOR_HANDLE* gpu) {
    for (size_t i = 0; i < g.srvUsed.size(); ++i) {
        if (!g.srvUsed[i]) {
            g.srvUsed[i] = true;
            cpu->ptr = g.srvHeap->GetCPUDescriptorHandleForHeapStart().ptr + i * g.srvInc;
            gpu->ptr = g.srvHeap->GetGPUDescriptorHandleForHeapStart().ptr + i * g.srvInc;
            return;
        }
    }
    cpu->ptr = 0; gpu->ptr = 0;
    log::error("Overlay: out of SRV descriptors");
}

void srvFree(ImGui_ImplDX12_InitInfo*, D3D12_CPU_DESCRIPTOR_HANDLE cpu, D3D12_GPU_DESCRIPTOR_HANDLE) {
    const size_t i = (cpu.ptr - g.srvHeap->GetCPUDescriptorHandleForHeapStart().ptr) / g.srvInc;
    if (i < g.srvUsed.size()) g.srvUsed[i] = false;
}

void waitGpu12() {
    if (!g.queue || !g.fence) return;
    t_inOverlay = true;
    g.queue->Signal(g.fence, ++g.fenceValue);
    t_inOverlay = false;
    if (g.fence->GetCompletedValue() < g.fenceValue) {
        g.fence->SetEventOnCompletion(g.fenceValue, g.fenceEvent);
        WaitForSingleObject(g.fenceEvent, 2000);
    }
}

void releaseBuffers12() {
    waitGpu12();
    for (auto& f : g.frames) safeRelease(f.buffer);
}

bool acquireBuffers12() {
    for (UINT i = 0; i < g.buffers; ++i) {
        auto& f = g.frames[i];
        if (FAILED(g.sc3->GetBuffer(i, IID_PPV_ARGS(&f.buffer)))) { log::error("Overlay: GetBuffer({}) failed", i); return false; }
        f.rtv.ptr = g.rtvHeap->GetCPUDescriptorHandleForHeapStart().ptr + (SIZE_T)i * g.rtvInc;
        D3D12_RENDER_TARGET_VIEW_DESC rd{};
        rd.Format = g.format;
        rd.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2D;
        g.dev12->CreateRenderTargetView(f.buffer, &rd, f.rtv);
    }
    return true;
}

void destroyFrames12() {
    waitGpu12();
    for (auto& f : g.frames) { safeRelease(f.buffer); safeRelease(f.alloc); }
    g.frames.clear();
    safeRelease(g.rtvHeap);
}

bool createFrames12() {
    D3D12_DESCRIPTOR_HEAP_DESC rh{};
    rh.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
    rh.NumDescriptors = g.buffers;
    if (FAILED(g.dev12->CreateDescriptorHeap(&rh, IID_PPV_ARGS(&g.rtvHeap)))) return false;
    g.rtvInc = g.dev12->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
    g.frames.resize(g.buffers);
    for (auto& f : g.frames)
        if (FAILED(g.dev12->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&f.alloc)))) return false;
    return acquireBuffers12();
}

bool initImGui12() {
    ImGui_ImplDX12_InitInfo ii;
    ii.Device = g.dev12;
    ii.CommandQueue = g.queue;
    ii.NumFramesInFlight = (int)g.buffers;
    ii.RTVFormat = g.format;
    ii.DSVFormat = DXGI_FORMAT_UNKNOWN;
    ii.SrvDescriptorHeap = g.srvHeap;
    ii.SrvDescriptorAllocFn = &srvAlloc;
    ii.SrvDescriptorFreeFn = &srvFree;
    t_inOverlay = true;
    const bool ok = ImGui_ImplDX12_Init(&ii);
    t_inOverlay = false;
    return ok;
}

ID3D12CommandQueue* pickQueue(IDXGISwapChain* sc) {
    std::array<QueueSeen, 8> qs;
    { std::lock_guard lock(g_queueMutex); qs = g_queues; }
    uintptr_t wanted[8]{};
    int n = 0;
    for (auto& e : qs) if (e.q) wanted[n++] = (uintptr_t)e.q;
    if (!n) return nullptr;
    const int hit = scanForPointer(reinterpret_cast<const uintptr_t*>(sc), 1024, wanted, n);
    if (hit >= 0) { log::info("Overlay: present queue found inside the swapchain ({} candidates)", n); return reinterpret_cast<ID3D12CommandQueue*>(wanted[hit]); }
    // Fallback: the busiest direct queue on the same device.
    ID3D12CommandQueue* best = nullptr; uint64_t bestCount = 0;
    for (auto& e : qs) {
        if (!e.q) continue;
        ID3D12Device* d = nullptr;
        if (SUCCEEDED(e.q->GetDevice(IID_PPV_ARGS(&d)))) {
            if (d == g.dev12 && e.count > bestCount) { best = e.q; bestCount = e.count; }
            d->Release();
        }
    }
    if (best) log::info("Overlay: using busiest direct queue ({} submits)", bestCount);
    return best;
}

bool init12(IDXGISwapChain* sc) {
    if (!g.queue) {
        g.queue = pickQueue(sc);
        if (!g.queue) return false;   // try again next frame
        g.queue->AddRef();
    }
    D3D12_DESCRIPTOR_HEAP_DESC sh{};
    sh.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
    sh.NumDescriptors = 64;
    sh.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
    if (FAILED(g.dev12->CreateDescriptorHeap(&sh, IID_PPV_ARGS(&g.srvHeap)))) return false;
    g.srvInc = g.dev12->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    g.srvUsed.assign(64, false);
    if (FAILED(g.dev12->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&g.fence)))) return false;
    g.fenceEvent = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (!createFrames12()) return false;
    ID3D12CommandAllocator* a = g.frames[0].alloc;
    if (FAILED(g.dev12->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, a, nullptr, IID_PPV_ARGS(&g.list)))) return false;
    g.list->Close();
    if (!initImGui12()) return false;
    g_wantQueues = false;
    return true;
}

void barrier(ID3D12Resource* r, D3D12_RESOURCE_STATES from, D3D12_RESOURCE_STATES to) {
    D3D12_RESOURCE_BARRIER b{};
    b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    b.Transition.pResource = r;
    b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    b.Transition.StateBefore = from;
    b.Transition.StateAfter = to;
    g.list->ResourceBarrier(1, &b);
}

void render12(bool wantScreenshot) {
    const UINT idx = g.sc3->GetCurrentBackBufferIndex();
    if (idx >= g.frames.size() || !g.frames[idx].buffer) return;
    Frame12& f = g.frames[idx];
    if (f.fence && g.fence->GetCompletedValue() < f.fence) {
        g.fence->SetEventOnCompletion(f.fence, g.fenceEvent);
        WaitForSingleObject(g.fenceEvent, 1000);
    }
    f.alloc->Reset();
    g.list->Reset(f.alloc, nullptr);
    barrier(f.buffer, D3D12_RESOURCE_STATE_PRESENT, D3D12_RESOURCE_STATE_RENDER_TARGET);

    ID3D12Resource* readback = nullptr;
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT fp{};
    if (wantScreenshot) {
        const D3D12_RESOURCE_DESC bd = f.buffer->GetDesc();
        UINT64 total = 0;
        g.dev12->GetCopyableFootprints(&bd, 0, 1, 0, &fp, nullptr, nullptr, &total);
        D3D12_HEAP_PROPERTIES hp{}; hp.Type = D3D12_HEAP_TYPE_READBACK;
        D3D12_RESOURCE_DESC rd{};
        rd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        rd.Width = total; rd.Height = 1; rd.DepthOrArraySize = 1; rd.MipLevels = 1;
        rd.SampleDesc.Count = 1; rd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        if (SUCCEEDED(g.dev12->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &rd, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&readback)))) {
            barrier(f.buffer, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_SOURCE);
            D3D12_TEXTURE_COPY_LOCATION dst{}; dst.pResource = readback; dst.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT; dst.PlacedFootprint = fp;
            D3D12_TEXTURE_COPY_LOCATION src{}; src.pResource = f.buffer; src.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX; src.SubresourceIndex = 0;
            g.list->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
            barrier(f.buffer, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET);
        }
    }

    ImDrawData* dd = ImGui::GetDrawData();
    if (dd && dd->CmdListsCount > 0) {
        g.list->OMSetRenderTargets(1, &f.rtv, FALSE, nullptr);
        g.list->SetDescriptorHeaps(1, &g.srvHeap);
        t_inOverlay = true;
        ImGui_ImplDX12_RenderDrawData(dd, g.list);
        t_inOverlay = false;
    }
    barrier(f.buffer, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PRESENT);
    g.list->Close();
    t_inOverlay = true;
    ID3D12CommandList* lists[] = { g.list };
    g.queue->ExecuteCommandLists(1, lists);
    g.queue->Signal(g.fence, ++g.fenceValue);
    t_inOverlay = false;
    f.fence = g.fenceValue;

    if (readback) {
        g.fence->SetEventOnCompletion(f.fence, g.fenceEvent);
        WaitForSingleObject(g.fenceEvent, 2000);
        void* mapped = nullptr;
        D3D12_RANGE range{ 0, (SIZE_T)fp.Footprint.RowPitch * fp.Footprint.Height };
        if (SUCCEEDED(readback->Map(0, &range, &mapped))) {
            screenshot::saveAsync(static_cast<const uint8_t*>(mapped) + fp.Offset, fp.Footprint.Width, fp.Footprint.Height, fp.Footprint.RowPitch, g.format);
            D3D12_RANGE none{ 0, 0 };
            readback->Unmap(0, &none);
        }
        readback->Release();
    }
}

// ---------------------------------------------------------------- D3D11
bool ensureRtv11() {
    if (g.rtv11) return true;
    ID3D11Texture2D* bb = nullptr;
    if (FAILED(g.sc->GetBuffer(0, IID_PPV_ARGS(&bb)))) return false;
    const HRESULT hr = g.dev11->CreateRenderTargetView(bb, nullptr, &g.rtv11);
    bb->Release();
    return SUCCEEDED(hr);
}

void render11(bool wantScreenshot) {
    if (!ensureRtv11()) return;
    if (wantScreenshot) {
        ID3D11Texture2D* bb = nullptr;
        if (SUCCEEDED(g.sc->GetBuffer(0, IID_PPV_ARGS(&bb)))) {
            D3D11_TEXTURE2D_DESC td; bb->GetDesc(&td);
            td.Usage = D3D11_USAGE_STAGING; td.BindFlags = 0; td.CPUAccessFlags = D3D11_CPU_ACCESS_READ; td.MiscFlags = 0;
            td.SampleDesc.Count = 1; td.SampleDesc.Quality = 0; td.MipLevels = 1; td.ArraySize = 1;
            ID3D11Texture2D* staging = nullptr;
            if (SUCCEEDED(g.dev11->CreateTexture2D(&td, nullptr, &staging))) {
                g.ctx11->CopyResource(staging, bb);
                D3D11_MAPPED_SUBRESOURCE m{};
                if (SUCCEEDED(g.ctx11->Map(staging, 0, D3D11_MAP_READ, 0, &m))) {
                    screenshot::saveAsync(static_cast<const uint8_t*>(m.pData), td.Width, td.Height, m.RowPitch, td.Format);
                    g.ctx11->Unmap(staging, 0);
                }
                staging->Release();
            }
            bb->Release();
        }
    }
    postfx::apply11(g.dev11, g.ctx11, g.sc, g.rtv11);   // screen effects, under the HUD
    postfx::blur11(g.dev11, g.ctx11, g.sc);             // frosted HUD panels (only when the HUD asked this frame)
    ImDrawData* dd = ImGui::GetDrawData();
    if (dd && dd->CmdListsCount > 0) {
        ID3D11RenderTargetView* oldRtv = nullptr; ID3D11DepthStencilView* oldDsv = nullptr;
        g.ctx11->OMGetRenderTargets(1, &oldRtv, &oldDsv);
        g.ctx11->OMSetRenderTargets(1, &g.rtv11, nullptr);
        ImGui_ImplDX11_RenderDrawData(dd);
        g.ctx11->OMSetRenderTargets(1, &oldRtv, oldDsv);
        safeRelease(oldRtv); safeRelease(oldDsv);
    }
    // Self-test capture: the finished frame, HUD included.
    std::wstring capture;
    { std::lock_guard lock(g_captureMutex); capture.swap(g_capturePath); }
    if (!capture.empty()) {
        ID3D11Texture2D* bb = nullptr;
        if (SUCCEEDED(g.sc->GetBuffer(0, IID_PPV_ARGS(&bb)))) {
            D3D11_TEXTURE2D_DESC td; bb->GetDesc(&td);
            td.Usage = D3D11_USAGE_STAGING; td.BindFlags = 0; td.CPUAccessFlags = D3D11_CPU_ACCESS_READ; td.MiscFlags = 0;
            td.SampleDesc.Count = 1; td.SampleDesc.Quality = 0; td.MipLevels = 1; td.ArraySize = 1;
            ID3D11Texture2D* staging = nullptr;
            if (SUCCEEDED(g.dev11->CreateTexture2D(&td, nullptr, &staging))) {
                g.ctx11->CopyResource(staging, bb);
                D3D11_MAPPED_SUBRESOURCE m{};
                if (SUCCEEDED(g.ctx11->Map(staging, 0, D3D11_MAP_READ, 0, &m))) {
                    screenshot::saveAsyncTo(static_cast<const uint8_t*>(m.pData), td.Width, td.Height, m.RowPitch, td.Format, capture);
                    g.ctx11->Unmap(staging, 0);
                }
                staging->Release();
            }
            bb->Release();
        }
    }
}

// ---------------------------------------------------------------- lifecycle
void teardown() {
    if (g.imguiInit) {
        if (g.api == Api::D3D12) { waitGpu12(); ImGui_ImplDX12_Shutdown(); }
        if (g.api == Api::D3D11) { ImGui_ImplDX11_Shutdown(); postfx::release11(); }
        g.imguiInit = false;
    }
    if (g.api == Api::D3D12) destroyFrames12();
    safeRelease(g.list);
    safeRelease(g.srvHeap);
    safeRelease(g.fence);
    if (g.fenceEvent) { CloseHandle(g.fenceEvent); g.fenceEvent = nullptr; }
    safeRelease(g.queue);
    safeRelease(g.dev12);
    safeRelease(g.rtv11);
    safeRelease(g.ctx11);
    safeRelease(g.dev11);
    safeRelease(g.sc3);
    g.api = Api::None;
    g.sc = nullptr;
    g_wantQueues = true;
}

bool initFor(IDXGISwapChain* sc) {
    DXGI_SWAP_CHAIN_DESC desc{};
    if (FAILED(sc->GetDesc(&desc))) return false;
    if (desc.BufferDesc.Width < 200 || desc.BufferDesc.Height < 150) return false;   // ignore tiny helper swapchains

    g.sc = sc;
    g.hwnd = desc.OutputWindow;
    g.width = desc.BufferDesc.Width;
    g.height = desc.BufferDesc.Height;
    g.buffers = desc.BufferCount;
    g.format = desc.BufferDesc.Format;
    sc->QueryInterface(IID_PPV_ARGS(&g.sc3));

    if (!g_contextCreated) {
        IMGUI_CHECKVERSION();
        ImGui::CreateContext();
        ImGuiIO& io = ImGui::GetIO();
        io.IniFilename = nullptr;
        io.LogFilename = nullptr;
        io.ConfigFlags |= ImGuiConfigFlags_NoMouseCursorChange;
        g_contextCreated = true;
    }

    if (SUCCEEDED(sc->GetDevice(IID_PPV_ARGS(&g.dev12)))) {
        g.api = Api::D3D12;
        if (!init12(sc)) {
            // queue not captured yet, or a resource failed; retry next frame from a clean slate
            const bool waitingForQueue = !g.queue;
            teardown();
            if (!waitingForQueue) setStatus("D3D12 (setup failed)", "D3D12 setup failed, retrying");
            return false;
        }
        g.imguiInit = true;
        setStatus("Direct3D 12");
    } else if (SUCCEEDED(sc->GetDevice(IID_PPV_ARGS(&g.dev11)))) {
        g.api = Api::D3D11;
        postfx::setApi(true);
        g.dev11->GetImmediateContext(&g.ctx11);
        if (!ImGui_ImplDX11_Init(g.dev11, g.ctx11)) { teardown(); return false; }
        g.imguiInit = true;
        setStatus("Direct3D 11");
    } else {
        if (!g_loggedUnsupported) { log::error("Overlay: swapchain device is neither D3D12 nor D3D11"); g_loggedUnsupported = true; }
        teardown();
        return false;
    }
    log::info("Overlay: ready on {} {}x{} {} buffers {} window 0x{:X}", g.api == Api::D3D12 ? "D3D12" : "D3D11",
              g.width, g.height, g.buffers, formatName(g.format), (uintptr_t)g.hwnd);
    return true;
}

void refreshBuffers() {
    DXGI_SWAP_CHAIN_DESC desc{};
    if (FAILED(g.sc->GetDesc(&desc))) return;
    g.width = desc.BufferDesc.Width;
    g.height = desc.BufferDesc.Height;
    g.format = desc.BufferDesc.Format;
    if (g.api == Api::D3D12) {
        // Rebuild per-frame resources and the backend (its frames-in-flight count must match).
        ImGui_ImplDX12_Shutdown();
        g.imguiInit = false;
        destroyFrames12();
        g.buffers = desc.BufferCount;
        if (!createFrames12() || !initImGui12()) { log::error("Overlay: rebuild after resize failed"); teardown(); return; }
        g.imguiInit = true;
    } else {
        g.buffers = desc.BufferCount;
    }
    setStatus(g.api == Api::D3D12 ? "Direct3D 12" : "Direct3D 11");
    log::info("Overlay: resized to {}x{} ({} buffers)", g.width, g.height, g.buffers);
}

void onPresent(IDXGISwapChain* sc, UINT flags) {
    if (flags & DXGI_PRESENT_TEST) return;
    std::lock_guard lock(g_renderMutex);

    if (g_shutdownRequested) {
        if (!g_shutdownDone) {
            teardown();
            if (g_contextCreated) { ImGui::DestroyContext(); g_contextCreated = false; g_setupDone = false; }
            g_shutdownDone = true;
            SetEvent(g_shutdownEvent);
        }
        return;
    }

    const ULONGLONG now = GetTickCount64();
    if (g.api != Api::None && sc != g.sc) {
        // Another swapchain presents. Switch only if ours has gone quiet (the game recreated it).
        if (sc != g_otherSc) { g_otherSc = sc; g_otherScFrames = 0; }
        if (++g_otherScFrames > 60 && now - g_lastMainPresent > 1500) {
            log::info("Overlay: game swapchain changed, re-initialising");
            teardown();
        } else {
            return;
        }
    }

    if (g.api == Api::None) {
        if (!initFor(sc)) return;
    }
    g_lastMainPresent = now;

    if (g.needBuffers) {
        g.needBuffers = false;
        refreshBuffers();
        if (g.api == Api::None) return;
    }

    // FPS of the game itself
    ++g_frameCount; ++g_fpsFrames;
    LARGE_INTEGER t; QueryPerformanceCounter(&t);
    if (!g_fpsStart.QuadPart) g_fpsStart = t;
    const double el = double(t.QuadPart - g_fpsStart.QuadPart) / double(g_qpf.QuadPart);
    if (el >= 0.5) {
        std::lock_guard sl(g_statusMutex);
        g_status.fps = float(g_fpsFrames / el);
        g_status.frames = g_frameCount;
        g_fpsFrames = 0;
        g_fpsStart = t;
    }

    ImGuiIO& io = ImGui::GetIO();
    io.DisplaySize = ImVec2((float)g.width, (float)g.height);
    if (g.api == Api::D3D12) ImGui_ImplDX12_NewFrame(); else ImGui_ImplDX11_NewFrame();

    if (!g_setupDone) {
        g_setupDone = true;
        if (g_cb.setup) g_cb.setup(g.hwnd);
    }
    if (g_cb.preFrame) g_cb.preFrame();
    const bool wantShot = g_screenshotRequested.exchange(false);
    ImGui::NewFrame();
    if (g_cb.frame) g_cb.frame();   // the UI decides what to hide
    ImGui::Render();

    if (g.api == Api::D3D12) render12(wantShot); else render11(wantShot);
}

// Waits until the next frame is due when a feature asked for a limit. Runs after onPresent, so no lock is held.
void paceFrame() {
    const float fps = std::exchange(g_fpsLimit, 0.f);
    LARGE_INTEGER t;
    QueryPerformanceCounter(&t);
    if (fps <= 0.f) { g_pacedAt = 0; return; }
    if (g_pacedAt) {
        const LONGLONG period = (LONGLONG)(g_qpf.QuadPart / std::clamp(fps, 5.f, 240.f)), due = g_pacedAt + period;
        while (t.QuadPart < due && !g_shutdownRequested) {
            const DWORD ms = (DWORD)((due - t.QuadPart) * 1000 / g_qpf.QuadPart);
            Sleep(std::clamp<DWORD>(ms, 1, 50));
            QueryPerformanceCounter(&t);
        }
        // Sleep() can wake up late: count from when the frame was due, so the average still matches the limit.
        if (t.QuadPart - due < period) { g_pacedAt = due; return; }
    }
    g_pacedAt = t.QuadPart;
}

template <int N>
HRESULT STDMETHODCALLTYPE hk_Present(IDXGISwapChain* sc, UINT sync, UINT flags) {
    if (++t_depth == 1) { onPresent(sc, flags); paceFrame(); }
    const HRESULT hr = o_present[N](sc, sync, flags);
    --t_depth;
    return hr;
}

template <int N>
HRESULT STDMETHODCALLTYPE hk_Present1(IDXGISwapChain1* sc, UINT sync, UINT flags, const DXGI_PRESENT_PARAMETERS* p) {
    if (++t_depth == 1) { onPresent(sc, flags); paceFrame(); }
    const HRESULT hr = o_present1[N](sc, sync, flags, p);
    --t_depth;
    return hr;
}

void beforeResize(IDXGISwapChain* sc) {
    std::lock_guard lock(g_renderMutex);
    if (sc != g.sc || g.api == Api::None) return;
    if (g.api == Api::D3D12) releaseBuffers12();
    else { safeRelease(g.rtv11); postfx::release11(); }
    g.needBuffers = true;
}

template <int N>
HRESULT STDMETHODCALLTYPE hk_ResizeBuffers(IDXGISwapChain* sc, UINT count, UINT w, UINT h, DXGI_FORMAT fmt, UINT flags) {
    beforeResize(sc);
    return o_resize[N](sc, count, w, h, fmt, flags);
}

template <int N>
HRESULT STDMETHODCALLTYPE hk_ResizeBuffers1(IDXGISwapChain3* sc, UINT count, UINT w, UINT h, DXGI_FORMAT fmt, UINT flags, const UINT* mask, IUnknown* const* queues) {
    beforeResize(sc);
    return o_resize1[N](sc, count, w, h, fmt, flags, mask, queues);
}

// ---------------------------------------------------------------- vtable discovery
struct Targets {
    void* present[2]{};
    void* present1[2]{};
    void* resize[2]{};
    void* resize1[2]{};
    void* exec = nullptr;
};

void* vfn(void* obj, int index) { return (*reinterpret_cast<void***>(obj))[index]; }

bool findTargets(Targets& t) {
    WNDCLASSEXW wc{ sizeof(wc) };
    wc.lpfnWndProc = DefWindowProcW;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"ParasiteClientDummy";
    RegisterClassExW(&wc);
    HWND hwnd = CreateWindowExW(0, wc.lpszClassName, L"", WS_OVERLAPPEDWINDOW, 0, 0, 256, 256, nullptr, nullptr, wc.hInstance, nullptr);
    if (!hwnd) { log::error("Overlay: dummy window failed"); return false; }

    IDXGIFactory4* factory = nullptr;
    if (FAILED(CreateDXGIFactory2(0, IID_PPV_ARGS(&factory)))) { DestroyWindow(hwnd); log::error("Overlay: DXGI factory failed"); return false; }

    DXGI_SWAP_CHAIN_DESC1 sd{};
    sd.Width = 256; sd.Height = 256;
    sd.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    sd.SampleDesc.Count = 1;
    sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.BufferCount = 2;
    sd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;

    // D3D12 swapchain (the game's normal path)
    {
        ID3D12Device* dev = nullptr;
        if (SUCCEEDED(D3D12CreateDevice(nullptr, D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&dev)))) {
            D3D12_COMMAND_QUEUE_DESC qd{}; qd.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
            ID3D12CommandQueue* q = nullptr;
            if (SUCCEEDED(dev->CreateCommandQueue(&qd, IID_PPV_ARGS(&q)))) {
                t.exec = vfn(q, 10);
                IDXGISwapChain1* sc = nullptr;
                if (SUCCEEDED(factory->CreateSwapChainForHwnd(q, hwnd, &sd, nullptr, nullptr, &sc))) {
                    t.present[0] = vfn(sc, 8);
                    t.resize[0] = vfn(sc, 13);
                    t.present1[0] = vfn(sc, 22);
                    t.resize1[0] = vfn(sc, 39);
                    sc->Release();
                }
                q->Release();
            }
            dev->Release();
        } else {
            log::warn("Overlay: no D3D12 dummy device");
        }
    }
    // D3D11 swapchain (fallback renderer)
    {
        ID3D11Device* dev = nullptr; ID3D11DeviceContext* ctx = nullptr;
        if (SUCCEEDED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &dev, nullptr, &ctx))) {
            IDXGISwapChain1* sc = nullptr;
            if (SUCCEEDED(factory->CreateSwapChainForHwnd(dev, hwnd, &sd, nullptr, nullptr, &sc))) {
                t.present[1] = vfn(sc, 8);
                t.resize[1] = vfn(sc, 13);
                t.present1[1] = vfn(sc, 22);
                t.resize1[1] = vfn(sc, 39);
                sc->Release();
            }
            ctx->Release();
            dev->Release();
        }
    }
    factory->Release();
    DestroyWindow(hwnd);
    UnregisterClassW(wc.lpszClassName, wc.hInstance);

    // Identical implementations only need one hook.
    if (t.present[1] == t.present[0]) t.present[1] = nullptr;
    if (t.present1[1] == t.present1[0]) t.present1[1] = nullptr;
    if (t.resize[1] == t.resize[0]) t.resize[1] = nullptr;
    if (t.resize1[1] == t.resize1[0]) t.resize1[1] = nullptr;
    return t.present[0] || t.present[1];
}

} // namespace

bool install(const Callbacks& callbacks) {
    g_cb = callbacks;
    QueryPerformanceFrequency(&g_qpf);
    g_shutdownEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    Targets t;
    if (!findTargets(t)) { log::error("Overlay: could not find DXGI functions"); return false; }
    bool ok = true;
    if (t.exec) ok &= hooks::create("D3D12 ExecuteCommandLists", t.exec, &hk_ExecuteCommandLists, &o_exec);
    if (t.present[0]) ok &= hooks::create("DXGI Present", t.present[0], &hk_Present<0>, &o_present[0]);
    if (t.present[1]) ok &= hooks::create("DXGI Present (D3D11)", t.present[1], &hk_Present<1>, &o_present[1]);
    if (t.present1[0]) ok &= hooks::create("DXGI Present1", t.present1[0], &hk_Present1<0>, &o_present1[0]);
    if (t.present1[1]) ok &= hooks::create("DXGI Present1 (D3D11)", t.present1[1], &hk_Present1<1>, &o_present1[1]);
    if (t.resize[0]) ok &= hooks::create("DXGI ResizeBuffers", t.resize[0], &hk_ResizeBuffers<0>, &o_resize[0]);
    if (t.resize[1]) ok &= hooks::create("DXGI ResizeBuffers (D3D11)", t.resize[1], &hk_ResizeBuffers<1>, &o_resize[1]);
    if (t.resize1[0]) ok &= hooks::create("DXGI ResizeBuffers1", t.resize1[0], &hk_ResizeBuffers1<0>, &o_resize1[0]);
    if (t.resize1[1]) ok &= hooks::create("DXGI ResizeBuffers1 (D3D11)", t.resize1[1], &hk_ResizeBuffers1<1>, &o_resize1[1]);
    return ok;
}

void requestShutdown() { g_shutdownRequested = true; }
void requestFpsLimit(float fps) { if (fps > 0.f) g_fpsLimit = g_fpsLimit > 0.f ? std::min(g_fpsLimit, fps) : fps; }

bool waitShutdown(DWORD timeoutMs) {
    if (!g_shutdownEvent) return true;
    if (!g_contextCreated && g.api == Api::None) return true;
    return WaitForSingleObject(g_shutdownEvent, timeoutMs) == WAIT_OBJECT_0;
}

void removeHooks() { /* hooks are removed centrally by hooks::removeAll() */ }

Status status() {
    std::lock_guard lock(g_statusMutex);
    return g_status;
}

HWND window() { return g.hwnd; }

void requestScreenshot() { g_screenshotRequested = true; }
void requestCapture(std::wstring file) { std::lock_guard lock(g_captureMutex); g_capturePath = std::move(file); }
void setHidden(bool h) { g_hidden = h; }
bool hidden() { return g_hidden; }

} // namespace pc::overlay
