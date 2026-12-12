#include "pch.hpp"
#include "render/PostFx.hpp"
#include "core/Log.hpp"

#include <d3dcompiler.h>

namespace pc::postfx {
namespace {

template <class T> void rel(T*& p) { if (p) { p->Release(); p = nullptr; } }

constexpr const char* kShader = R"(
struct VO { float4 pos : SV_Position; float2 uv : TEXCOORD0; };
VO vs(uint id : SV_VertexID) {
    VO o;
    o.uv = float2((id << 1) & 2, id & 2);
    o.pos = float4(o.uv * float2(2, -2) + float2(-1, 1), 0, 1);
    return o;
}
cbuffer P : register(b0) { float blend; float hue; float sat; float fry; float flipX; float flipY; float time; float pad0; float2 texel; float2 pad1; };
Texture2D cur : register(t0);
Texture2D hist : register(t1);
SamplerState smp : register(s0);
float3 hueRotate(float3 c, float deg) {
    float a = radians(deg); float s = sin(a), k = cos(a);
    float3 ax = float3(0.57735, 0.57735, 0.57735);
    return c * k + cross(ax, c) * s + ax * dot(ax, c) * (1 - k);
}
float4 ps(VO i) : SV_Target {
    float2 uv = i.uv;
    if (flipX > 0.5) uv.x = 1 - uv.x;
    if (flipY > 0.5) uv.y = 1 - uv.y;
    float3 c = cur.Sample(smp, uv).rgb;
    if (fry > 0) {
        float3 n = cur.Sample(smp, uv + float2(texel.x, 0)).rgb + cur.Sample(smp, uv - float2(texel.x, 0)).rgb
                 + cur.Sample(smp, uv + float2(0, texel.y)).rgb + cur.Sample(smp, uv - float2(0, texel.y)).rgb;
        c = lerp(c, c * 5 - n, fry * 0.6);
        float l = dot(c, float3(0.299, 0.587, 0.114));
        c = lerp(float3(l, l, l), c, 1 + fry * 2.5);
        c = (c - 0.5) * (1 + fry * 1.2) + 0.5 + fry * 0.05;
        float steps = 24 - fry * 16;
        c = floor(saturate(c) * steps) / steps;
        float nz = frac(sin(dot(uv * (time + 1), float2(12.9898, 78.233))) * 43758.5453);
        c += (nz - 0.5) * 0.12 * fry;
    }
    if (hue != 0) c = hueRotate(c, hue);
    if (sat != 1) { float l = dot(c, float3(0.299, 0.587, 0.114)); c = lerp(float3(l, l, l), c, sat); }
    c = saturate(c);
    if (blend > 0) c = lerp(c, hist.Sample(smp, i.uv).rgb, blend);
    return float4(c, 1);
}
)";

struct CB { float blend, hue, sat, fry, flipX, flipY, time, pad0, texelX, texelY, pad1, pad2; };

// Blur for frosted HUD panels: shrink to a quarter (4 bilinear taps = a 4x4 box), then a 9-tap Gaussian across and down.
constexpr const char* kBlurShader = R"(
struct VO { float4 pos : SV_Position; float2 uv : TEXCOORD0; };
VO vs(uint id : SV_VertexID) {
    VO o;
    o.uv = float2((id << 1) & 2, id & 2);
    o.pos = float4(o.uv * float2(2, -2) + float2(-1, 1), 0, 1);
    return o;
}
cbuffer B : register(b0) { float2 texel; float2 dir; };
Texture2D src : register(t0);
SamplerState smp : register(s0);
float4 down(VO i) : SV_Target {
    float2 t = texel;
    float3 c = src.Sample(smp, i.uv + float2(-t.x, -t.y)).rgb + src.Sample(smp, i.uv + float2(t.x, -t.y)).rgb
             + src.Sample(smp, i.uv + float2(-t.x, t.y)).rgb + src.Sample(smp, i.uv + float2(t.x, t.y)).rgb;
    return float4(c * 0.25, 1);
}
float4 blur(VO i) : SV_Target {
    const float w[5] = { 0.2270270, 0.1945946, 0.1216216, 0.0540540, 0.0162162 };
    float3 c = src.Sample(smp, i.uv).rgb * w[0];
    [unroll] for (int k = 1; k < 5; ++k) {
        float2 o = dir * texel * (k * 1.5);
        c += (src.Sample(smp, i.uv + o).rgb + src.Sample(smp, i.uv - o).rgb) * w[k];
    }
    return float4(c, 1);
}
)";
struct BlurCB { float texelX, texelY, dirX, dirY; };

Params g_params;
std::atomic<uint64_t> g_applied{0};
bool g_d3d11 = false;
bool g_failed = false;
std::string g_status = "not used yet";

ID3D11Device* g_dev = nullptr;
ID3D11VertexShader* g_vs = nullptr;
ID3D11PixelShader* g_ps = nullptr;
ID3D11Buffer* g_cb = nullptr;
ID3D11SamplerState* g_smp = nullptr;
ID3D11BlendState* g_blend = nullptr;
ID3D11RasterizerState* g_rs = nullptr;
ID3D11DepthStencilState* g_ds = nullptr;
ID3D11Texture2D* g_cur = nullptr;  ID3D11ShaderResourceView* g_curSrv = nullptr;
ID3D11Texture2D* g_hist = nullptr; ID3D11ShaderResourceView* g_histSrv = nullptr;
bool g_histValid = false;
UINT g_w = 0, g_h = 0;

// Blur resources (quarter size). Replaced textures live one more frame: this frame's HUD may still point at them.
ID3D11VertexShader* g_bvs = nullptr;
ID3D11PixelShader* g_bDown = nullptr;
ID3D11PixelShader* g_bBlur = nullptr;
ID3D11Buffer* g_bcb = nullptr;
struct BlurTarget { ID3D11Texture2D* tex = nullptr; ID3D11ShaderResourceView* srv = nullptr; ID3D11RenderTargetView* rtv = nullptr; };
BlurTarget g_bA, g_bB;
std::vector<BlurTarget> g_retired;
UINT g_bw = 0, g_bh = 0;
bool g_blurFailed = false;
std::atomic<bool> g_blurWanted{false};
std::atomic<void*> g_blurSrv{nullptr};
std::atomic<uint64_t> g_blurFrames{0};
DXGI_FORMAT g_fmt = DXGI_FORMAT_UNKNOWN;

void fail(const std::string& why) {
    g_failed = true;
    g_status = why;
    log::warn("Screen effects: {}", why);
}

DXGI_FORMAT typed(DXGI_FORMAT f) {
    switch (f) {
    case DXGI_FORMAT_R8G8B8A8_TYPELESS: return DXGI_FORMAT_R8G8B8A8_UNORM;
    case DXGI_FORMAT_B8G8R8A8_TYPELESS: return DXGI_FORMAT_B8G8R8A8_UNORM;
    case DXGI_FORMAT_R10G10B10A2_TYPELESS: return DXGI_FORMAT_R10G10B10A2_UNORM;
    case DXGI_FORMAT_R16G16B16A16_TYPELESS: return DXGI_FORMAT_R16G16B16A16_FLOAT;
    default: return f;
    }
}

using Compile_t = HRESULT(WINAPI*)(LPCVOID, SIZE_T, LPCSTR, const D3D_SHADER_MACRO*, ID3DInclude*, LPCSTR, LPCSTR, UINT, UINT, ID3DBlob**, ID3DBlob**);
Compile_t compiler() {
    static Compile_t c = [] {
        HMODULE dc = LoadLibraryW(L"d3dcompiler_47.dll");
        return dc ? reinterpret_cast<Compile_t>(GetProcAddress(dc, "D3DCompile")) : nullptr;
    }();
    return c;
}

bool buildShaders(ID3D11Device* dev) {
    auto compile = compiler();
    if (!compile) { fail("d3dcompiler_47.dll / D3DCompile not found"); return false; }
    ID3DBlob *vsb = nullptr, *psb = nullptr, *err = nullptr;
    const size_t len = strlen(kShader);
    if (FAILED(compile(kShader, len, "postfx", nullptr, nullptr, "vs", "vs_4_0", 0, 0, &vsb, &err))) {
        fail(std::format("vertex shader: {}", err ? (const char*)err->GetBufferPointer() : "?")); rel(err); return false;
    }
    if (FAILED(compile(kShader, len, "postfx", nullptr, nullptr, "ps", "ps_4_0", 0, 0, &psb, &err))) {
        fail(std::format("pixel shader: {}", err ? (const char*)err->GetBufferPointer() : "?")); rel(err); rel(vsb); return false;
    }
    bool ok = SUCCEEDED(dev->CreateVertexShader(vsb->GetBufferPointer(), vsb->GetBufferSize(), nullptr, &g_vs));
    ok &= SUCCEEDED(dev->CreatePixelShader(psb->GetBufferPointer(), psb->GetBufferSize(), nullptr, &g_ps));
    rel(vsb); rel(psb);
    D3D11_BUFFER_DESC bd{ sizeof(CB), D3D11_USAGE_DYNAMIC, D3D11_BIND_CONSTANT_BUFFER, D3D11_CPU_ACCESS_WRITE, 0, 0 };
    ok &= SUCCEEDED(dev->CreateBuffer(&bd, nullptr, &g_cb));
    D3D11_SAMPLER_DESC sd{};
    sd.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    sd.MaxLOD = D3D11_FLOAT32_MAX;
    ok &= SUCCEEDED(dev->CreateSamplerState(&sd, &g_smp));
    D3D11_BLEND_DESC bl{};
    bl.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    ok &= SUCCEEDED(dev->CreateBlendState(&bl, &g_blend));
    D3D11_RASTERIZER_DESC rd{};
    rd.FillMode = D3D11_FILL_SOLID; rd.CullMode = D3D11_CULL_NONE; rd.DepthClipEnable = TRUE;
    ok &= SUCCEEDED(dev->CreateRasterizerState(&rd, &g_rs));
    D3D11_DEPTH_STENCIL_DESC dsd{};
    dsd.DepthEnable = FALSE; dsd.StencilEnable = FALSE;
    ok &= SUCCEEDED(dev->CreateDepthStencilState(&dsd, &g_ds));
    if (!ok) { fail("couldn't create the effect objects"); return false; }
    return true;
}

bool ensureTargets(ID3D11Device* dev, ID3D11Texture2D* bb) {
    D3D11_TEXTURE2D_DESC td;
    bb->GetDesc(&td);
    if (td.SampleDesc.Count > 1) { fail("the game draws with multisampling"); return false; }
    if (g_cur && td.Width == g_w && td.Height == g_h && td.Format == g_fmt) return true;
    rel(g_curSrv); rel(g_cur); rel(g_histSrv); rel(g_hist);
    g_histValid = false;
    D3D11_TEXTURE2D_DESC d = td;
    d.Usage = D3D11_USAGE_DEFAULT; d.BindFlags = D3D11_BIND_SHADER_RESOURCE; d.CPUAccessFlags = 0; d.MiscFlags = 0;
    d.MipLevels = 1; d.ArraySize = 1;
    D3D11_SHADER_RESOURCE_VIEW_DESC sv{};
    sv.Format = typed(td.Format);
    sv.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
    sv.Texture2D.MipLevels = 1;
    if (FAILED(dev->CreateTexture2D(&d, nullptr, &g_cur)) || FAILED(dev->CreateShaderResourceView(g_cur, &sv, &g_curSrv)) ||
        FAILED(dev->CreateTexture2D(&d, nullptr, &g_hist)) || FAILED(dev->CreateShaderResourceView(g_hist, &sv, &g_histSrv))) {
        fail(std::format("can't copy the frame (format {})", (int)td.Format));
        return false;
    }
    g_w = td.Width; g_h = td.Height; g_fmt = td.Format;
    log::info("Screen effects: ready ({}x{}, format {})", g_w, g_h, (int)g_fmt);
    g_status = "ready";
    return true;
}

// The pipeline state we change, put back afterwards so the game never notices.
struct Backup {
    ID3D11RenderTargetView* rtv[D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT]{};
    ID3D11DepthStencilView* dsv = nullptr;
    D3D11_VIEWPORT vp[D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE]{}; UINT vpCount = D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE;
    ID3D11RasterizerState* rs = nullptr;
    ID3D11BlendState* blend = nullptr; FLOAT blendFactor[4]{}; UINT sampleMask = 0;
    ID3D11DepthStencilState* ds = nullptr; UINT stencilRef = 0;
    ID3D11ShaderResourceView* srv[2]{};
    ID3D11SamplerState* smp = nullptr;
    ID3D11PixelShader* ps = nullptr; ID3D11ClassInstance* psInst[256]{}; UINT psInstCount = 256;
    ID3D11VertexShader* vs = nullptr; ID3D11ClassInstance* vsInst[256]{}; UINT vsInstCount = 256;
    ID3D11GeometryShader* gs = nullptr; ID3D11ClassInstance* gsInst[256]{}; UINT gsInstCount = 256;
    ID3D11Buffer* psCb = nullptr;
    D3D11_PRIMITIVE_TOPOLOGY topo{};
    ID3D11InputLayout* layout = nullptr;

    void save(ID3D11DeviceContext* c) {
        c->OMGetRenderTargets(D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT, rtv, &dsv);
        c->RSGetViewports(&vpCount, vp);
        c->RSGetState(&rs);
        c->OMGetBlendState(&blend, blendFactor, &sampleMask);
        c->OMGetDepthStencilState(&ds, &stencilRef);
        c->PSGetShaderResources(0, 2, srv);
        c->PSGetSamplers(0, 1, &smp);
        c->PSGetShader(&ps, psInst, &psInstCount);
        c->VSGetShader(&vs, vsInst, &vsInstCount);
        c->GSGetShader(&gs, gsInst, &gsInstCount);
        c->PSGetConstantBuffers(0, 1, &psCb);
        c->IAGetPrimitiveTopology(&topo);
        c->IAGetInputLayout(&layout);
    }
    void restore(ID3D11DeviceContext* c) {
        c->OMSetRenderTargets(D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT, rtv, dsv);
        c->RSSetViewports(vpCount, vp);
        c->RSSetState(rs);
        c->OMSetBlendState(blend, blendFactor, sampleMask);
        c->OMSetDepthStencilState(ds, stencilRef);
        c->PSSetShaderResources(0, 2, srv);
        c->PSSetSamplers(0, 1, &smp);
        c->PSSetShader(ps, psInst, psInstCount);
        c->VSSetShader(vs, vsInst, vsInstCount);
        c->GSSetShader(gs, gsInst, gsInstCount);
        c->PSSetConstantBuffers(0, 1, &psCb);
        c->IASetPrimitiveTopology(topo);
        c->IASetInputLayout(layout);
        for (auto*& r : rtv) rel(r);
        rel(dsv); rel(rs); rel(blend); rel(ds); rel(srv[0]); rel(srv[1]); rel(smp); rel(ps); rel(vs); rel(gs); rel(psCb); rel(layout);
        for (UINT i = 0; i < psInstCount; ++i) rel(psInst[i]);
        for (UINT i = 0; i < vsInstCount; ++i) rel(vsInst[i]);
        for (UINT i = 0; i < gsInstCount; ++i) rel(gsInst[i]);
    }
};

void releaseTarget(BlurTarget& t) { rel(t.rtv); rel(t.srv); rel(t.tex); }

bool buildBlur(ID3D11Device* dev) {
    auto compile = compiler();
    if (!compile) return false;
    const size_t len = strlen(kBlurShader);
    ID3DBlob *vsb = nullptr, *db = nullptr, *bb = nullptr, *err = nullptr;
    bool ok = SUCCEEDED(compile(kBlurShader, len, "hudblur", nullptr, nullptr, "vs", "vs_4_0", 0, 0, &vsb, &err));
    rel(err);
    ok = ok && SUCCEEDED(compile(kBlurShader, len, "hudblur", nullptr, nullptr, "down", "ps_4_0", 0, 0, &db, &err));
    rel(err);
    ok = ok && SUCCEEDED(compile(kBlurShader, len, "hudblur", nullptr, nullptr, "blur", "ps_4_0", 0, 0, &bb, &err));
    if (err) { log::warn("HUD blur: shader: {}", (const char*)err->GetBufferPointer()); rel(err); }
    ok = ok && SUCCEEDED(dev->CreateVertexShader(vsb->GetBufferPointer(), vsb->GetBufferSize(), nullptr, &g_bvs));
    ok = ok && SUCCEEDED(dev->CreatePixelShader(db->GetBufferPointer(), db->GetBufferSize(), nullptr, &g_bDown));
    ok = ok && SUCCEEDED(dev->CreatePixelShader(bb->GetBufferPointer(), bb->GetBufferSize(), nullptr, &g_bBlur));
    rel(vsb); rel(db); rel(bb);
    D3D11_BUFFER_DESC bd{ sizeof(BlurCB), D3D11_USAGE_DYNAMIC, D3D11_BIND_CONSTANT_BUFFER, D3D11_CPU_ACCESS_WRITE, 0, 0 };
    ok = ok && SUCCEEDED(dev->CreateBuffer(&bd, nullptr, &g_bcb));
    return ok;
}

bool makeTarget(ID3D11Device* dev, UINT w, UINT h, BlurTarget& t) {
    D3D11_TEXTURE2D_DESC d{};
    d.Width = w; d.Height = h; d.MipLevels = 1; d.ArraySize = 1; d.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    d.SampleDesc.Count = 1; d.Usage = D3D11_USAGE_DEFAULT; d.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
    return SUCCEEDED(dev->CreateTexture2D(&d, nullptr, &t.tex)) && SUCCEEDED(dev->CreateShaderResourceView(t.tex, nullptr, &t.srv)) &&
           SUCCEEDED(dev->CreateRenderTargetView(t.tex, nullptr, &t.rtv));
}

void blurPass(ID3D11DeviceContext* ctx, ID3D11PixelShader* ps, ID3D11ShaderResourceView* src, const BlurTarget& dst, float tx, float ty, float dx, float dy) {
    D3D11_MAPPED_SUBRESOURCE m{};
    if (SUCCEEDED(ctx->Map(g_bcb, 0, D3D11_MAP_WRITE_DISCARD, 0, &m))) {
        const BlurCB cb{ tx, ty, dx, dy };
        memcpy(m.pData, &cb, sizeof(cb));
        ctx->Unmap(g_bcb, 0);
    }
    ID3D11ShaderResourceView* none[1]{};
    ctx->PSSetShaderResources(0, 1, none);
    ctx->OMSetRenderTargets(1, &dst.rtv, nullptr);
    ctx->PSSetShaderResources(0, 1, &src);
    ctx->PSSetShader(ps, nullptr, 0);
    ctx->Draw(3, 0);
}

} // namespace

void* blurTexture() {
    if (!g_d3d11 || g_blurFailed) return nullptr;
    g_blurWanted = true;
    return g_blurSrv.load();
}
uint64_t blurFrames() { return g_blurFrames; }

void blur11(ID3D11Device* dev, ID3D11DeviceContext* ctx, IDXGISwapChain* sc) {
    for (auto& t : g_retired) releaseTarget(t);
    g_retired.clear();
    if (!g_blurWanted.exchange(false) || g_blurFailed) return;
    if (dev != g_dev) { release11(); g_dev = dev; }
    if (!g_vs && !buildShaders(dev)) { g_blurFailed = true; return; }
    if (!g_bvs && !buildBlur(dev)) { g_blurFailed = true; log::warn("HUD blur: couldn't build the blur; panels stay plain"); return; }
    ID3D11Texture2D* bb = nullptr;
    if (FAILED(sc->GetBuffer(0, IID_PPV_ARGS(&bb)))) return;
    if (!ensureTargets(dev, bb)) { rel(bb); g_blurFailed = true; return; }
    const UINT w = std::max(1u, g_w / 4), h = std::max(1u, g_h / 4);
    if (!g_bA.tex || w != g_bw || h != g_bh) {
        if (g_bA.tex) { g_retired.push_back(g_bA); g_retired.push_back(g_bB); g_bA = {}; g_bB = {}; }
        if (!makeTarget(dev, w, h, g_bA) || !makeTarget(dev, w, h, g_bB)) {
            releaseTarget(g_bA); releaseTarget(g_bB); g_blurFailed = true; g_blurSrv = nullptr; rel(bb);
            log::warn("HUD blur: couldn't make the blur textures; panels stay plain");
            return;
        }
        g_bw = w; g_bh = h;
        log::info("HUD blur: ready ({}x{})", w, h);
    }
    ctx->CopyResource(g_cur, bb);
    rel(bb);
    Backup b;
    b.save(ctx);
    const D3D11_VIEWPORT vp{ 0, 0, (float)w, (float)h, 0, 1 };
    ctx->RSSetViewports(1, &vp);
    ctx->RSSetState(g_rs);
    const float bf[4]{};
    ctx->OMSetBlendState(g_blend, bf, 0xFFFFFFFF);
    ctx->OMSetDepthStencilState(g_ds, 0);
    ctx->PSSetSamplers(0, 1, &g_smp);
    ctx->PSSetConstantBuffers(0, 1, &g_bcb);
    ctx->VSSetShader(g_bvs, nullptr, 0);
    ctx->GSSetShader(nullptr, nullptr, 0);
    ctx->IASetInputLayout(nullptr);
    ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    blurPass(ctx, g_bDown, g_curSrv, g_bA, 1.f / g_w, 1.f / g_h, 0, 0);
    for (int i = 0; i < 2; ++i) {
        blurPass(ctx, g_bBlur, g_bA.srv, g_bB, 1.f / w, 1.f / h, 1, 0);
        blurPass(ctx, g_bBlur, g_bB.srv, g_bA, 1.f / w, 1.f / h, 0, 1);
    }
    ID3D11ShaderResourceView* none[2]{};
    ctx->PSSetShaderResources(0, 2, none);
    b.restore(ctx);
    g_blurSrv = g_bA.srv;
    ++g_blurFrames;
}

Params& frameParams() { return g_params; }
bool supported() { return g_d3d11 && !g_failed; }
std::string status() { return !g_d3d11 ? "needs DirectX 11 (the game is on DirectX 12)" : g_status; }
void setApi(bool d3d11) { g_d3d11 = d3d11; }
uint64_t appliedFrames() { return g_applied; }

void apply11(ID3D11Device* dev, ID3D11DeviceContext* ctx, IDXGISwapChain* sc, ID3D11RenderTargetView* rtv) {
    const Params p = g_params;
    g_params = Params{};
    if (!p.any() || g_failed) { g_histValid = false; return; }
    if (dev != g_dev) { release11(); g_dev = dev; }
    if (!g_vs && !buildShaders(dev)) return;
    ID3D11Texture2D* bb = nullptr;
    if (FAILED(sc->GetBuffer(0, IID_PPV_ARGS(&bb)))) return;
    if (!ensureTargets(dev, bb)) { rel(bb); return; }
    ctx->CopyResource(g_cur, bb);

    const float blend = g_histValid ? std::clamp(p.motionBlur, 0.f, 0.95f) : 0.f;
    D3D11_MAPPED_SUBRESOURCE m{};
    if (SUCCEEDED(ctx->Map(g_cb, 0, D3D11_MAP_WRITE_DISCARD, 0, &m))) {
        CB cb{ blend, p.hue, p.saturation, std::clamp(p.fry, 0.f, 1.f), p.flipX ? 1.f : 0.f, p.flipY ? 1.f : 0.f,
               (float)(GetTickCount64() % 100000) / 1000.f, 0, 1.f / g_w, 1.f / g_h, 0, 0 };
        memcpy(m.pData, &cb, sizeof(cb));
        ctx->Unmap(g_cb, 0);
    }

    Backup b;
    b.save(ctx);
    const D3D11_VIEWPORT vp{ 0, 0, (float)g_w, (float)g_h, 0, 1 };
    ctx->OMSetRenderTargets(1, &rtv, nullptr);
    ctx->RSSetViewports(1, &vp);
    ctx->RSSetState(g_rs);
    const float bf[4]{};
    ctx->OMSetBlendState(g_blend, bf, 0xFFFFFFFF);
    ctx->OMSetDepthStencilState(g_ds, 0);
    ID3D11ShaderResourceView* srvs[2] = { g_curSrv, g_histSrv };
    ctx->PSSetShaderResources(0, 2, srvs);
    ctx->PSSetSamplers(0, 1, &g_smp);
    ctx->PSSetConstantBuffers(0, 1, &g_cb);
    ctx->VSSetShader(g_vs, nullptr, 0);
    ctx->PSSetShader(g_ps, nullptr, 0);
    ctx->GSSetShader(nullptr, nullptr, 0);
    ctx->IASetInputLayout(nullptr);
    ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ctx->Draw(3, 0);
    ++g_applied;
    ID3D11ShaderResourceView* none[2]{};
    ctx->PSSetShaderResources(0, 2, none);
    b.restore(ctx);

    // Motion blur blends with what we showed last frame.
    if (p.motionBlur > 0.001f) { ctx->CopyResource(g_hist, bb); g_histValid = true; }
    else g_histValid = false;
    rel(bb);
}

void release11() {
    g_blurSrv = nullptr;
    for (auto& t : g_retired) releaseTarget(t);
    g_retired.clear();
    releaseTarget(g_bA); releaseTarget(g_bB);
    rel(g_bvs); rel(g_bDown); rel(g_bBlur); rel(g_bcb);
    g_bw = g_bh = 0;
    rel(g_curSrv); rel(g_cur); rel(g_histSrv); rel(g_hist);
    rel(g_vs); rel(g_ps); rel(g_cb); rel(g_smp); rel(g_blend); rel(g_rs); rel(g_ds);
    g_histValid = false;
    g_w = g_h = 0;
    g_dev = nullptr;
}

} // namespace pc::postfx
