// srv_ssaa.h - optional supersampling of the server-drawn world (2026-12-31).
//
// The server normally draws directly into the sink's output-size targets. With SSAA on, the scene draws into
// internal colour/depth/overlay targets at (outW * num / den, outH * num / den); resolve() then downsamples the
// colour and the optional fog overlay into the sink's output targets and writes the output-size depth with a
// depth-only fullscreen pass. The sink/compositor protocol keeps its output size, so the 32-bit UI and the
// compositor stay at native resolution. Everything is optional: if the targets or shaders cannot be created,
// ensure() returns false and the host falls back to the output-size path.
#pragma once
#include <d3d11.h>
#include <cstdint>
#include <string>

namespace srvrender {

class Ssaa
{
public:
	Ssaa() = default;
	~Ssaa() { release(); }
	Ssaa(const Ssaa&) = delete;
	Ssaa& operator=(const Ssaa&) = delete;

	// outW/outH: the sink's output targets. num/den: 3/2 (1.5x) or 2/1 (2x). Same device, size and factor:
	// no-op. Creates the internal targets and (first use) the shaders/states. False = why, callers fall back.
	bool ensure(ID3D11Device* dev, uint32_t outW, uint32_t outH, uint32_t num, uint32_t den, std::string& why);
	void release();
	bool ready() const { return colorRtv_ != nullptr; }
	uint32_t width() const { return w_; }
	uint32_t height() const { return h_; }
	uint32_t outputWidth() const { return outW_; }
	uint32_t outputHeight() const { return outH_; }
	ID3D11RenderTargetView* colorRtv() const { return colorRtv_; }
	ID3D11DepthStencilView* depthDsv() const { return depthDsv_; }
	ID3D11RenderTargetView* overlayRtv() const { return overlayRtv_; }

	// Downsample the internal colour (and overlay, when hasOverlay) into the sink targets and write the
	// output-size depth. The context state is left with no pixel shader and no bound SRVs.
	bool resolve(ID3D11DeviceContext* ctx, ID3D11RenderTargetView* outColor, ID3D11DepthStencilView* outDepth,
	             ID3D11RenderTargetView* outOverlay, bool hasOverlay, std::string& why);

private:
	bool ensureShaders(ID3D11Device* dev, std::string& why);
	bool ensureTargets(ID3D11Device* dev, std::string& why);
	void releaseTargets();
	void releaseShaders();
	ID3D11Device* dev_ = nullptr;   // borrowed: the host releases Ssaa before releasing the device
	uint32_t outW_ = 0, outH_ = 0, num_ = 0, den_ = 0, w_ = 0, h_ = 0;
	ID3D11Texture2D* colorTex_ = nullptr;
	ID3D11RenderTargetView* colorRtv_ = nullptr;
	ID3D11ShaderResourceView* colorSrv_ = nullptr;
	ID3D11Texture2D* depthTex_ = nullptr;
	ID3D11DepthStencilView* depthDsv_ = nullptr;
	ID3D11ShaderResourceView* depthSrv_ = nullptr;
	ID3D11Texture2D* overlayTex_ = nullptr;
	ID3D11RenderTargetView* overlayRtv_ = nullptr;
	ID3D11ShaderResourceView* overlaySrv_ = nullptr;
	ID3D11VertexShader* vs_ = nullptr;
	ID3D11PixelShader* colorPs_ = nullptr;
	ID3D11PixelShader* depthPs_ = nullptr;
	ID3D11SamplerState* linear_ = nullptr;
	ID3D11SamplerState* point_ = nullptr;
	ID3D11RasterizerState* raster_ = nullptr;
	ID3D11DepthStencilState* depthWrite_ = nullptr;
};

}  // namespace srvrender
