#pragma once
#include <d3d11.h>
#include <dxgi.h>
#include <string>

// Screen effects drawn over the game's finished frame, before the HUD (DirectX 11 only):
// motion blur, hue and saturation, deep fry, upside down / mirrored.
namespace pc::postfx {

struct Params {
    float motionBlur = 0;     // 0..0.95: how much of the previous frame stays
    float hue = 0;            // degrees
    float saturation = 1;     // 1 = unchanged
    float fry = 0;            // 0..1
    bool flipX = false, flipY = false;
    bool any() const { return motionBlur > 0.001f || hue != 0 || saturation != 1 || fry > 0.001f || flipX || flipY; }
};

// Features add their effect every frame (render thread); the overlay applies the result and clears it.
Params& frameParams();
bool supported();             // false on DirectX 12 or when the effect shaders couldn't be built
std::string status();
uint64_t appliedFrames();     // frames an effect was drawn on (self-test)

// Frosted HUD panels: a blurred quarter-size copy of the finished frame (DirectX 11). The HUD asks while building the
// frame and gets last frame's texture (an ImTextureID, i.e. an ID3D11ShaderResourceView*) or nullptr; asking also makes
// the overlay refresh it right before the HUD is drawn, so it shows this frame.
void* blurTexture();
uint64_t blurFrames();        // frames the blur was made (self-test)

// Overlay internals (D3D11 path).
void apply11(ID3D11Device* dev, ID3D11DeviceContext* ctx, IDXGISwapChain* sc, ID3D11RenderTargetView* rtv);
void blur11(ID3D11Device* dev, ID3D11DeviceContext* ctx, IDXGISwapChain* sc);   // after apply11, before the HUD
void release11();
void setApi(bool d3d11);

} // namespace pc::postfx
