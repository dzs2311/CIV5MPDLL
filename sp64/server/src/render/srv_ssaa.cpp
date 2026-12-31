// srv_ssaa.cpp - internal supersampling for the server-drawn world. See srv_ssaa.h.
#include "srv_ssaa.h"

#include <d3dcompiler.h>
#include <algorithm>
#include <cfloat>
#include <cstdio>
#include <cstring>
#include <vector>

namespace srvrender {

namespace {

template <class T>
void relT(T*& p)
{
	if(p)
		p->Release();
	p = nullptr;
}

// One fullscreen triangle, UV (0,0) at the top left. Both pixel shaders use the same vertex program.
const char* const kVs =
	"struct O { float4 p : SV_Position; float2 uv : TEXCOORD0; };"
	"O main(uint id : SV_VertexID) {"
	"  O o; float2 t = float2((id << 1) & 2, id & 2);"
	"  o.uv = t; o.p = float4(t.x * 2.0 - 1.0, 1.0 - t.y * 2.0, 0.0, 1.0);"
	"  return o;"
	"}";
const char* const kColorPs =
	"Texture2D src : register(t0); SamplerState lin : register(s0);"
	"float4 main(float4 p : SV_Position, float2 uv : TEXCOORD0) : SV_Target { return src.Sample(lin, uv); }";
const char* const kDepthPs =
	"Texture2D<float> src : register(t0); SamplerState pt : register(s0);"
	"float main(float4 p : SV_Position, float2 uv : TEXCOORD0) : SV_Depth { return src.SampleLevel(pt, uv, 0); }";

}  // namespace

namespace {

bool compileAt(ID3D11Device* dev, const char* src, const char* profile, ID3DBlob** out, std::string& why)
{
	ID3DBlob* errors = nullptr;
	const HRESULT hr = D3DCompile(src, std::strlen(src), "srv_ssaa", nullptr, nullptr, "main", profile, 0, 0, out, &errors);
	if(FAILED(hr))
	{
		char b[64];
		std::snprintf(b, sizeof b, "D3DCompile(%s) 0x%08lX", profile, (unsigned long)hr);
		why = b;
		if(errors)
		{
			const char* e = static_cast<const char*>(errors->GetBufferPointer());
			if(e && errors->GetBufferSize())
				why += std::string(": ") + std::string(e, (std::min)(errors->GetBufferSize(), size_t(512)));
		}
		if(errors)
			errors->Release();
		return false;
	}
	if(errors)
		errors->Release();
	return true;
}

}  // namespace

void Ssaa::releaseTargets()
{
	relT(colorSrv_);
	relT(colorRtv_);
	relT(colorTex_);
	relT(depthSrv_);
	relT(depthDsv_);
	relT(depthTex_);
	relT(overlaySrv_);
	relT(overlayRtv_);
	relT(overlayTex_);
}

void Ssaa::releaseShaders()
{
	relT(vs_);
	relT(colorPs_);
	relT(depthPs_);
	relT(linear_);
	relT(point_);
	relT(raster_);
	relT(depthWrite_);
}

void Ssaa::release()
{
	releaseTargets();
	releaseShaders();
	dev_ = nullptr;
	outW_ = outH_ = num_ = den_ = w_ = h_ = 0;
}

bool Ssaa::ensureShaders(ID3D11Device* dev, std::string& why)
{
	if(vs_ && colorPs_ && depthPs_ && linear_ && point_ && raster_ && depthWrite_)
		return true;
	ID3DBlob* vsb = nullptr;
	ID3DBlob* cpsb = nullptr;
	ID3DBlob* dpsb = nullptr;
	if(!compileAt(dev, kVs, "vs_5_0", &vsb, why) || !compileAt(dev, kColorPs, "ps_5_0", &cpsb, why) ||
	   !compileAt(dev, kDepthPs, "ps_5_0", &dpsb, why))
	{
		relT(vsb);
		relT(cpsb);
		relT(dpsb);
		return false;
	}
	bool ok = SUCCEEDED(dev->CreateVertexShader(vsb->GetBufferPointer(), vsb->GetBufferSize(), nullptr, &vs_)) &&
	          SUCCEEDED(dev->CreatePixelShader(cpsb->GetBufferPointer(), cpsb->GetBufferSize(), nullptr, &colorPs_)) &&
	          SUCCEEDED(dev->CreatePixelShader(dpsb->GetBufferPointer(), dpsb->GetBufferSize(), nullptr, &depthPs_));
	relT(vsb);
	relT(cpsb);
	relT(dpsb);
	if(!ok)
	{
		why = "CreateVertexShader/CreatePixelShader failed";
		return false;
	}
	D3D11_SAMPLER_DESC sd = {};
	sd.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
	sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
	sd.MaxAnisotropy = 1;
	sd.ComparisonFunc = D3D11_COMPARISON_NEVER;
	sd.MinLOD = 0;
	sd.MaxLOD = FLT_MAX;
	ok = SUCCEEDED(dev->CreateSamplerState(&sd, &linear_));
	sd.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT;
	ok = ok && SUCCEEDED(dev->CreateSamplerState(&sd, &point_));
	D3D11_RASTERIZER_DESC rd = {};
	rd.FillMode = D3D11_FILL_SOLID;
	rd.CullMode = D3D11_CULL_NONE;
	rd.DepthClipEnable = FALSE;
	ok = ok && SUCCEEDED(dev->CreateRasterizerState(&rd, &raster_));
	D3D11_DEPTH_STENCIL_DESC dd = {};
	dd.DepthEnable = TRUE;
	dd.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL;
	dd.DepthFunc = D3D11_COMPARISON_ALWAYS;
	dd.StencilEnable = FALSE;
	ok = ok && SUCCEEDED(dev->CreateDepthStencilState(&dd, &depthWrite_));
	if(!ok)
	{
		why = "creating the SSAA samplers/states failed";
		releaseShaders();
		return false;
	}
	return true;
}

bool Ssaa::ensureTargets(ID3D11Device* dev, std::string& why)
{
	releaseTargets();
	D3D11_TEXTURE2D_DESC td = {};
	td.Width = w_;
	td.Height = h_;
	td.MipLevels = td.ArraySize = 1;
	td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
	td.SampleDesc.Count = 1;
	td.Usage = D3D11_USAGE_DEFAULT;
	td.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
	HRESULT hr = dev->CreateTexture2D(&td, nullptr, &colorTex_);
	const char* step = "color tex";
	if(SUCCEEDED(hr))
	{
		step = "color rtv";
		hr = dev->CreateRenderTargetView(colorTex_, nullptr, &colorRtv_);
	}
	if(SUCCEEDED(hr))
	{
		step = "color srv";
		hr = dev->CreateShaderResourceView(colorTex_, nullptr, &colorSrv_);
	}
	if(SUCCEEDED(hr))
	{
		step = "overlay tex";
		hr = dev->CreateTexture2D(&td, nullptr, &overlayTex_);
	}
	if(SUCCEEDED(hr))
	{
		step = "overlay rtv";
		hr = dev->CreateRenderTargetView(overlayTex_, nullptr, &overlayRtv_);
	}
	if(SUCCEEDED(hr))
	{
		step = "overlay srv";
		hr = dev->CreateShaderResourceView(overlayTex_, nullptr, &overlaySrv_);
	}
	if(SUCCEEDED(hr))
	{
		D3D11_TEXTURE2D_DESC d = {};
		d.Width = w_;
		d.Height = h_;
		d.MipLevels = d.ArraySize = 1;
		d.Format = DXGI_FORMAT_R32_TYPELESS;
		d.SampleDesc.Count = 1;
		d.Usage = D3D11_USAGE_DEFAULT;
		d.BindFlags = D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE;
		step = "depth tex";
		hr = dev->CreateTexture2D(&d, nullptr, &depthTex_);
		if(SUCCEEDED(hr))
		{
			D3D11_DEPTH_STENCIL_VIEW_DESC dv = {};
			dv.Format = DXGI_FORMAT_D32_FLOAT;
			dv.ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D;
			step = "depth dsv";
			hr = dev->CreateDepthStencilView(depthTex_, &dv, &depthDsv_);
		}
		if(SUCCEEDED(hr))
		{
			D3D11_SHADER_RESOURCE_VIEW_DESC sv = {};
			sv.Format = DXGI_FORMAT_R32_FLOAT;
			sv.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
			sv.Texture2D.MipLevels = 1;
			step = "depth srv";
			hr = dev->CreateShaderResourceView(depthTex_, &sv, &depthSrv_);
		}
	}
	if(FAILED(hr))
	{
		char b[64];
		std::snprintf(b, sizeof b, "0x%08lX", (unsigned long)hr);
		why = std::string("creating the SSAA targets failed (") + step + ") " + b;
		releaseTargets();
		return false;
	}
	return true;
}

bool Ssaa::ensure(ID3D11Device* dev, uint32_t outW, uint32_t outH, uint32_t num, uint32_t den, std::string& why)
{
	if(!dev || !outW || !outH || !num || !den)
	{
		why = "bad SSAA arguments";
		return false;
	}
	if(dev_ == dev && outW_ == outW && outH_ == outH && num_ == num && den_ == den && ready())
		return true;
	release();
	const uint32_t w = (outW * num + den - 1) / den;
	const uint32_t h = (outH * num + den - 1) / den;
	if(!w || !h || w > D3D11_REQ_TEXTURE2D_U_OR_V_DIMENSION || h > D3D11_REQ_TEXTURE2D_U_OR_V_DIMENSION)
	{
		why = "SSAA target exceeds the D3D11 texture limit";
		return false;
	}
	if(!ensureShaders(dev, why))
		return false;
	dev_ = dev;
	outW_ = outW;
	outH_ = outH;
	num_ = num;
	den_ = den;
	w_ = w;
	h_ = h;
	if(!ensureTargets(dev, why))
	{
		dev_ = nullptr;
		outW_ = outH_ = num_ = den_ = w_ = h_ = 0;
		return false;
	}
	return true;
}

bool Ssaa::resolve(ID3D11DeviceContext* ctx, ID3D11RenderTargetView* outColor, ID3D11DepthStencilView* outDepth,
                   ID3D11RenderTargetView* outOverlay, bool hasOverlay, std::string& why)
{
	if(!ctx || !ready() || !outColor || !outDepth)
	{
		why = "SSAA resolve: not ready or missing output targets";
		return false;
	}
	ctx->IASetInputLayout(nullptr);
	ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
	ctx->VSSetShader(vs_, nullptr, 0);
	ctx->GSSetShader(nullptr, nullptr, 0);
	ctx->HSSetShader(nullptr, nullptr, 0);
	ctx->DSSetShader(nullptr, nullptr, 0);
	ctx->RSSetState(raster_);
	ctx->OMSetBlendState(nullptr, nullptr, 0xFFFFFFFF);
	D3D11_VIEWPORT vp = {0, 0, (float)outW_, (float)outH_, 0, 1};
	ctx->RSSetViewports(1, &vp);
	// colour (and the fog overlay): one bilinear tap at the output pixel centre. For 2x this is the exact 2x2 box;
	// for 1.5x it is a smooth bilinear reduction.
	ID3D11RenderTargetView* rt = outColor;
	ID3D11ShaderResourceView* sr = colorSrv_;
	for(int pass = 0; pass < 2; ++pass)
	{
		if(pass == 1)
		{
			if(!hasOverlay || !outOverlay)
				break;
			rt = outOverlay;
			sr = overlaySrv_;
		}
		ctx->OMSetDepthStencilState(nullptr, 0);
		ctx->OMSetRenderTargets(1, &rt, nullptr);
		ctx->PSSetShader(colorPs_, nullptr, 0);
		ctx->PSSetShaderResources(0, 1, &sr);
		ctx->PSSetSamplers(0, 1, &linear_);
		ctx->Draw(3, 0);
	}
	// depth: write one source sample per output pixel through the sink's DSV (a depth-only PS, no colour target).
	ctx->OMSetBlendState(nullptr, nullptr, 0xFFFFFFFF);
	ctx->OMSetDepthStencilState(depthWrite_, 0);
	ctx->OMSetRenderTargets(0, nullptr, outDepth);
	ctx->PSSetShader(depthPs_, nullptr, 0);
	ctx->PSSetShaderResources(0, 1, &depthSrv_);
	ctx->PSSetSamplers(0, 1, &point_);
	ctx->Draw(3, 0);
	ID3D11ShaderResourceView* nulls[1] = {nullptr};
	ctx->PSSetShaderResources(0, 1, nulls);
	ctx->OMSetRenderTargets(0, nullptr, nullptr);
	ctx->PSSetShader(nullptr, nullptr, 0);
	return true;
}

}  // namespace srvrender
