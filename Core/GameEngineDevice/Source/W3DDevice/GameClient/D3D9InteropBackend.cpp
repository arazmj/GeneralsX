/*
**	This program is free software: you can redistribute it and/or modify
**	it under the terms of the GNU General Public License as published by
**	the Free Software Foundation, either version 3 of the License, or
**	(at your option) any later version.
*/

#include "W3DDevice/GameClient/D3D9InteropBackend.h"
#include "W3DDevice/GameClient/D3D9StateGuard.h"
#include "W3DDevice/GameClient/ModernGraphicsMath.h"
#include "W3DDevice/GameClient/ModernGraphicsSettings.h"

#include <cstring>

#if defined(GENERALSX_D3D9_INTEROP_AVAILABLE)

#include <algorithm>
#ifdef D3DCURSOR_IMMEDIATE_UPDATE
#undef D3DCURSOR_IMMEDIATE_UPDATE
#endif
#include <d3d9.h>
#define GENERALSX_D3D8_INTEROP_IUNKNOWN_DEFINED
#include <generalsx_d3d8_interop.h>
#undef GENERALSX_D3D8_INTEROP_IUNKNOWN_DEFINED

#include "Shaders/WorldBloomBlurPSBytecode.h"
#include "Shaders/WorldBloomExtractPSBytecode.h"
#include "Shaders/WorldCompositePSBytecode.h"

static const GUID kIIDDirect3DTexture9 = {
	0x85c31227, 0x3de5, 0x4f00, { 0x9b, 0x3a, 0xf1, 0x1a, 0xc3, 0x8c, 0x18, 0xb5 }
};

template <typename T> static void ReleaseBackendCom(T *&object)
{
	if (object != nullptr) {
		object->Release();
		object = nullptr;
	}
}

struct WorldPostProcessVertex
{
	float x;
	float y;
	float z;
	float rhw;
	float sceneU;
	float sceneV;
	float bloomU;
	float bloomV;
};

class D3D9InteropBackend::Impl
{
public:
	enum
	{
		TIMER_SLOT_COUNT = 4,
		TIMING_SAMPLE_COUNT = 32
	};

	struct TimerSlot
	{
		TimerSlot() :
			disjoint(nullptr),
			frequency(nullptr),
			start(nullptr),
			end(nullptr),
			pending(false)
		{
		}

		IDirect3DQuery9 *disjoint;
		IDirect3DQuery9 *frequency;
		IDirect3DQuery9 *start;
		IDirect3DQuery9 *end;
		Bool pending;
	};

	Impl() :
		interop(nullptr),
		sourceTexture(nullptr),
		sourceSurface(nullptr),
		compositePixelShader(nullptr),
		bloomExtractPixelShader(nullptr),
		bloomBlurPixelShader(nullptr),
		sourceWidth(0),
		sourceHeight(0),
		sourceFormat(D3DFMT_UNKNOWN),
		bloomWidth(0),
		bloomHeight(0),
		bloomFormat(D3DFMT_UNKNOWN),
		available(false),
		timingAvailable(false),
		ssaoAvailable(false),
		budgetExceeded(false),
		fxaaEnabled(false),
		toneMappingEnabled(false),
		colorGradingEnabled(false),
		bloomQuality(ModernGraphicsSettings::BLOOM_OFF),
		bloomIntensity(0.0f),
		bloomThreshold(0.70f),
		colorExposure(1.0f),
		colorContrast(1.0f),
		colorSaturation(1.0f),
		gpuBudgetMs(1.5f),
		timingWriteSlot(0),
		activeTimingSlot(-1),
		timingSampleCount(0),
		overBudgetWindows(0),
		lastMedianMs(0.0f),
		lastP95Ms(0.0f)
	{
		bloomTextures[0] = nullptr;
		bloomTextures[1] = nullptr;
		bloomSurfaces[0] = nullptr;
		bloomSurfaces[1] = nullptr;
		setError("D3D9 interop is not initialized");
		setSsaoStatus("SSAO capability has not been inspected");
	}

	~Impl()
	{
		shutdown();
	}

	void setError(const char *message)
	{
		if (message == nullptr) {
			message = "unknown modern graphics error";
		}
		std::strncpy(lastError, message, sizeof(lastError) - 1);
		lastError[sizeof(lastError) - 1] = '\0';
	}

	void setSsaoStatus(const char *message)
	{
		if (message == nullptr) {
			message = "SSAO is unavailable for an unknown reason";
		}
		std::strncpy(ssaoStatusReason, message, sizeof(ssaoStatusReason) - 1);
		ssaoStatusReason[sizeof(ssaoStatusReason) - 1] = '\0';
	}

	Bool initialize(void *d3d8Device, const ModernGraphicsSettings &settings)
	{
		shutdown();
		fxaaEnabled = settings.isFxaaEnabled();
		toneMappingEnabled = settings.isToneMappingEnabled();
		colorGradingEnabled = settings.isColorGradingEnabled();
		bloomQuality = settings.getBloomQuality();
		bloomIntensity = settings.getBloomIntensity();
		bloomThreshold = settings.getBloomThreshold();
		colorExposure = settings.getColorExposure();
		colorContrast = settings.getColorContrast();
		colorSaturation = settings.getColorSaturation();
		gpuBudgetMs = settings.getGpuBudgetMs();

		if (d3d8Device == nullptr) {
			setError("the Direct3D 8 device is unavailable");
			return false;
		}

		IUnknown *unknown = static_cast<IUnknown *>(d3d8Device);
		HRESULT result = unknown->QueryInterface(
			IID_IGeneralsXD3D8Interop,
			reinterpret_cast<void **>(&interop));
		if (FAILED(result) || interop == nullptr) {
			setError("the active Direct3D 8 backend does not expose the GeneralsX bridge");
			return false;
		}
		if (interop->GetAbiVersion() != GENERALSX_D3D8_INTEROP_ABI_VERSION) {
			setError("the GeneralsX D3D8 bridge ABI version is incompatible");
			shutdown();
			return false;
		}

		IDirect3DDevice9 *device9 = nullptr;
		result = interop->BeginD3D9Interop(&device9);
		if (FAILED(result) || device9 == nullptr) {
			setError("the D3D8 bridge could not acquire its D3D9 device");
			shutdown();
			return false;
		}

		Bool capabilitiesOk = true;
		detectSsaoCapabilities(device9);
		if (settings.hasColorEffects()) {
			capabilitiesOk = checkCapabilities(device9);
		}
		if (capabilitiesOk && settings.hasColorEffects()) {
			// GeneralsX @feature Copilot 25/08/2026 Treat shader creation as the authoritative SM3 capability check.
			result = device9->CreatePixelShader(
				reinterpret_cast<const DWORD *>(g_worldCompositePsBytecode),
				&compositePixelShader);
			if (FAILED(result) || compositePixelShader == nullptr) {
				setError("the D3D9 backend rejected the checked-in world composite shader");
				capabilitiesOk = false;
			}
		}
		if (capabilitiesOk && settings.isBloomEnabled()) {
			result = device9->CreatePixelShader(
				reinterpret_cast<const DWORD *>(g_worldBloomExtractPsBytecode),
				&bloomExtractPixelShader);
			if (FAILED(result) || bloomExtractPixelShader == nullptr) {
				setError("the D3D9 backend rejected the checked-in bloom extraction shader");
				capabilitiesOk = false;
			}
		}
		if (capabilitiesOk && settings.isBloomEnabled()) {
			result = device9->CreatePixelShader(
				reinterpret_cast<const DWORD *>(g_worldBloomBlurPsBytecode),
				&bloomBlurPixelShader);
			if (FAILED(result) || bloomBlurPixelShader == nullptr) {
				setError("the D3D9 backend rejected the checked-in bloom blur shader");
				capabilitiesOk = false;
			}
		}
		if (capabilitiesOk && settings.hasColorEffects()) {
			timingAvailable = createTimingQueries(device9);
		}

		HRESULT endResult = interop->EndD3D9Interop();
		ReleaseBackendCom(device9);
		if (FAILED(endResult)) {
			setError("the D3D8 bridge rejected a balanced interop scope");
			capabilitiesOk = false;
		}

		if (!capabilitiesOk) {
			shutdown();
			return false;
		}

		available = true;
		setError("");
		return true;
	}

	void shutdown()
	{
		releaseTimingQueries();
		ReleaseBackendCom(bloomBlurPixelShader);
		ReleaseBackendCom(bloomExtractPixelShader);
		ReleaseBackendCom(compositePixelShader);
		releaseBloomResources();
		ReleaseBackendCom(sourceSurface);
		ReleaseBackendCom(sourceTexture);
		ReleaseBackendCom(interop);
		sourceWidth = 0;
		sourceHeight = 0;
		sourceFormat = D3DFMT_UNKNOWN;
		available = false;
		timingAvailable = false;
		ssaoAvailable = false;
		budgetExceeded = false;
		fxaaEnabled = false;
		toneMappingEnabled = false;
		colorGradingEnabled = false;
		bloomQuality = ModernGraphicsSettings::BLOOM_OFF;
		bloomIntensity = 0.0f;
		bloomThreshold = 0.70f;
		colorExposure = 1.0f;
		colorContrast = 1.0f;
		colorSaturation = 1.0f;
		timingWriteSlot = 0;
		activeTimingSlot = -1;
		timingSampleCount = 0;
		overBudgetWindows = 0;
		lastMedianMs = 0.0f;
		lastP95Ms = 0.0f;
		setSsaoStatus("SSAO capability has not been inspected");
	}

	// GeneralsX @feature Copilot 25/08/2026 Detect whether the bridge exposes a depth texture safe for SSAO.
	void detectSsaoCapabilities(IDirect3DDevice9 *device9)
	{
		ssaoAvailable = false;
		IDirect3DSurface9 *depthSurface = nullptr;
		if (device9 == nullptr ||
			FAILED(device9->GetDepthStencilSurface(&depthSurface)) ||
			depthSurface == nullptr) {
			ReleaseBackendCom(depthSurface);
			setSsaoStatus("SSAO disabled: no active D3D9 depth-stencil surface is exposed");
			return;
		}

		D3DSURFACE_DESC depthDesc;
		if (FAILED(depthSurface->GetDesc(&depthDesc))) {
			ReleaseBackendCom(depthSurface);
			setSsaoStatus("SSAO disabled: the active depth-stencil surface cannot be inspected");
			return;
		}
		if (depthDesc.MultiSampleType != D3DMULTISAMPLE_NONE) {
			ReleaseBackendCom(depthSurface);
			setSsaoStatus("SSAO disabled: the active depth-stencil surface is multisampled and cannot be sampled directly");
			return;
		}

		IDirect3DTexture9 *depthTexture = nullptr;
		HRESULT containerResult = depthSurface->GetContainer(
			kIIDDirect3DTexture9,
			reinterpret_cast<void **>(&depthTexture));
		ReleaseBackendCom(depthSurface);
		if (FAILED(containerResult) || depthTexture == nullptr) {
			ReleaseBackendCom(depthTexture);
			setSsaoStatus("SSAO disabled: the bridge exposes a depth surface, not a sampleable depth texture");
			return;
		}
		ReleaseBackendCom(depthTexture);

		setSsaoStatus(
			"SSAO disabled: bridge ABI 1 does not guarantee depth-texture sampling or projection linearization");
	}

	Bool checkCapabilities(IDirect3DDevice9 *device9)
	{
		IDirect3DSurface9 *renderTarget = nullptr;
		D3DSURFACE_DESC targetDesc;
		if (FAILED(device9->GetRenderTarget(0, &renderTarget)) ||
			renderTarget == nullptr ||
			FAILED(renderTarget->GetDesc(&targetDesc))) {
			ReleaseBackendCom(renderTarget);
			setError("the D3D9 world render target is unavailable");
			return false;
		}
		ReleaseBackendCom(renderTarget);

		IDirect3D9 *direct3d = nullptr;
		D3DDEVICE_CREATION_PARAMETERS creation;
		D3DDISPLAYMODE displayMode;
		if (FAILED(device9->GetDirect3D(&direct3d)) ||
			direct3d == nullptr ||
			FAILED(device9->GetCreationParameters(&creation)) ||
			FAILED(direct3d->GetAdapterDisplayMode(creation.AdapterOrdinal, &displayMode))) {
			ReleaseBackendCom(direct3d);
			setError("the D3D9 adapter capabilities are unavailable");
			return false;
		}

		HRESULT renderTargetResult = direct3d->CheckDeviceFormat(
			creation.AdapterOrdinal,
			creation.DeviceType,
			displayMode.Format,
			D3DUSAGE_RENDERTARGET,
			D3DRTYPE_TEXTURE,
			targetDesc.Format);
		HRESULT srgbReadResult = direct3d->CheckDeviceFormat(
			creation.AdapterOrdinal,
			creation.DeviceType,
			displayMode.Format,
			D3DUSAGE_QUERY_SRGBREAD,
			D3DRTYPE_TEXTURE,
			targetDesc.Format);
		HRESULT srgbWriteResult = direct3d->CheckDeviceFormat(
			creation.AdapterOrdinal,
			creation.DeviceType,
			displayMode.Format,
			D3DUSAGE_QUERY_SRGBWRITE,
			D3DRTYPE_TEXTURE,
			targetDesc.Format);
		ReleaseBackendCom(direct3d);

		if (FAILED(renderTargetResult) || FAILED(srgbReadResult) || FAILED(srgbWriteResult)) {
			setError("the active color format lacks render-target or sRGB support");
			return false;
		}
		return true;
	}

	Bool ensureSource(IDirect3DDevice9 *device9, const D3DSURFACE_DESC &targetDesc)
	{
		if (sourceTexture != nullptr &&
			sourceWidth == targetDesc.Width &&
			sourceHeight == targetDesc.Height &&
			sourceFormat == targetDesc.Format) {
			return true;
		}

		ReleaseBackendCom(sourceSurface);
		ReleaseBackendCom(sourceTexture);
		sourceWidth = 0;
		sourceHeight = 0;
		sourceFormat = D3DFMT_UNKNOWN;

		HRESULT result = device9->CreateTexture(
			targetDesc.Width,
			targetDesc.Height,
			1,
			D3DUSAGE_RENDERTARGET,
			targetDesc.Format,
			D3DPOOL_DEFAULT,
			&sourceTexture,
			nullptr);
		if (FAILED(result) || sourceTexture == nullptr ||
			FAILED(sourceTexture->GetSurfaceLevel(0, &sourceSurface)) ||
			sourceSurface == nullptr) {
			ReleaseBackendCom(sourceSurface);
			ReleaseBackendCom(sourceTexture);
			setError("the world post-process source render target could not be created");
			return false;
		}

		sourceWidth = targetDesc.Width;
		sourceHeight = targetDesc.Height;
		sourceFormat = targetDesc.Format;
		return true;
	}

	void releaseBloomResources()
	{
		for (Int i = 0; i < 2; ++i) {
			ReleaseBackendCom(bloomSurfaces[i]);
			ReleaseBackendCom(bloomTextures[i]);
		}
		bloomWidth = 0;
		bloomHeight = 0;
		bloomFormat = D3DFMT_UNKNOWN;
	}

	Bool ensureBloomResources(
		IDirect3DDevice9 *device9,
		const D3DSURFACE_DESC &targetDesc,
		Int width,
		Int height)
	{
		Int divisor = 2;
		if (bloomQuality == ModernGraphicsSettings::BLOOM_LOW) {
			divisor = 4;
		}

		Int requiredWidth = 0;
		Int requiredHeight = 0;
		if (!CalculateModernGraphicsReducedSize(
				width,
				height,
				divisor,
				&requiredWidth,
				&requiredHeight)) {
			setError("the bloom target geometry is invalid");
			return false;
		}

		if (bloomTextures[0] != nullptr &&
			bloomTextures[1] != nullptr &&
			bloomWidth == static_cast<UINT>(requiredWidth) &&
			bloomHeight == static_cast<UINT>(requiredHeight) &&
			bloomFormat == targetDesc.Format) {
			return true;
		}

		releaseBloomResources();
		for (Int i = 0; i < 2; ++i) {
			HRESULT result = device9->CreateTexture(
				static_cast<UINT>(requiredWidth),
				static_cast<UINT>(requiredHeight),
				1,
				D3DUSAGE_RENDERTARGET,
				targetDesc.Format,
				D3DPOOL_DEFAULT,
				&bloomTextures[i],
				nullptr);
			if (FAILED(result) || bloomTextures[i] == nullptr ||
				FAILED(bloomTextures[i]->GetSurfaceLevel(0, &bloomSurfaces[i])) ||
				bloomSurfaces[i] == nullptr) {
				releaseBloomResources();
				setError("the reduced-resolution bloom render targets could not be created");
				return false;
			}
		}

		bloomWidth = static_cast<UINT>(requiredWidth);
		bloomHeight = static_cast<UINT>(requiredHeight);
		bloomFormat = targetDesc.Format;
		return true;
	}

	Bool renderWorld(Int x, Int y, Int width, Int height)
	{
		if (!available || interop == nullptr || compositePixelShader == nullptr) {
			setError("the modern graphics backend is not available");
			return false;
		}

		IDirect3DDevice9 *device9 = nullptr;
		HRESULT result = interop->BeginD3D9Interop(&device9);
		if (FAILED(result) || device9 == nullptr) {
			setError("the D3D8 bridge could not begin a render scope");
			return false;
		}

		pollTimingQueries();
		IDirect3DSurface9 *renderTarget = nullptr;
		D3DSURFACE_DESC targetDesc;
		Bool success =
			SUCCEEDED(device9->GetRenderTarget(0, &renderTarget)) &&
			renderTarget != nullptr &&
			SUCCEEDED(renderTarget->GetDesc(&targetDesc));

		if (!success) {
			setError("the active D3D9 render target could not be inspected");
		} else if (x < 0 || y < 0 ||
			width > static_cast<Int>(targetDesc.Width) - x ||
			height > static_cast<Int>(targetDesc.Height) - y) {
			setError("the tactical viewport lies outside the active render target");
			success = false;
		} else {
			success = ensureSource(device9, targetDesc);
			if (success && bloomQuality != ModernGraphicsSettings::BLOOM_OFF) {
				success = ensureBloomResources(device9, targetDesc, width, height);
			}
		}

		if (success) {
			D3D9StateGuard state(device9);
			success = state.isValid();
			if (!success) {
				setError("the D3D9 render state could not be captured");
			} else {
				beginTiming();
				RECT sourceRect = { x, y, x + width, y + height };
				result = device9->StretchRect(
					renderTarget,
					&sourceRect,
					sourceSurface,
					&sourceRect,
					D3DTEXF_NONE);
				success = SUCCEEDED(result);
				if (!success) {
					setError("the D3D9 backend could not resolve the world render target");
				} else {
					if (bloomQuality != ModernGraphicsSettings::BLOOM_OFF) {
						success = drawBloom(device9, targetDesc, x, y, width, height);
					}
					if (success) {
						success = drawComposite(device9, renderTarget, targetDesc, x, y, width, height);
					}
				}
				endTiming();
				if (!state.restore()) {
					setError("the D3D9 render state could not be restored");
					success = false;
				}
			}
		}

		ReleaseBackendCom(renderTarget);
		HRESULT endResult = interop->EndD3D9Interop();
		ReleaseBackendCom(device9);
		if (FAILED(endResult)) {
			setError("the D3D8 bridge could not end the render scope");
			success = false;
		}
		return success;
	}

	Bool setSamplerState(IDirect3DDevice9 *device9, DWORD sampler, Bool srgbTexture)
	{
		Bool ok = true;
		ok = SUCCEEDED(device9->SetSamplerState(sampler, D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP)) && ok;
		ok = SUCCEEDED(device9->SetSamplerState(sampler, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP)) && ok;
		ok = SUCCEEDED(device9->SetSamplerState(sampler, D3DSAMP_MAGFILTER, D3DTEXF_LINEAR)) && ok;
		ok = SUCCEEDED(device9->SetSamplerState(sampler, D3DSAMP_MINFILTER, D3DTEXF_LINEAR)) && ok;
		ok = SUCCEEDED(device9->SetSamplerState(sampler, D3DSAMP_MIPFILTER, D3DTEXF_NONE)) && ok;
		ok = SUCCEEDED(device9->SetSamplerState(
			sampler,
			D3DSAMP_SRGBTEXTURE,
			srgbTexture ? TRUE : FALSE)) && ok;
		return ok;
	}

	Bool setCommonPassState(
		IDirect3DDevice9 *device9,
		IDirect3DPixelShader9 *shader,
		Bool srgbWrite)
	{
		Bool ok = true;
		ok = SUCCEEDED(device9->SetVertexShader(nullptr)) && ok;
		ok = SUCCEEDED(device9->SetFVF(D3DFVF_XYZRHW | D3DFVF_TEX2)) && ok;
		ok = SUCCEEDED(device9->SetPixelShader(shader)) && ok;
		ok = SUCCEEDED(device9->SetRenderState(D3DRS_ZENABLE, FALSE)) && ok;
		ok = SUCCEEDED(device9->SetRenderState(D3DRS_ZWRITEENABLE, FALSE)) && ok;
		ok = SUCCEEDED(device9->SetRenderState(D3DRS_STENCILENABLE, FALSE)) && ok;
		ok = SUCCEEDED(device9->SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE)) && ok;
		ok = SUCCEEDED(device9->SetRenderState(D3DRS_ALPHATESTENABLE, FALSE)) && ok;
		ok = SUCCEEDED(device9->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE)) && ok;
		ok = SUCCEEDED(device9->SetRenderState(D3DRS_SCISSORTESTENABLE, FALSE)) && ok;
		ok = SUCCEEDED(device9->SetRenderState(
			D3DRS_COLORWRITEENABLE,
			D3DCOLORWRITEENABLE_RED | D3DCOLORWRITEENABLE_GREEN |
			D3DCOLORWRITEENABLE_BLUE | D3DCOLORWRITEENABLE_ALPHA)) && ok;
		ok = SUCCEEDED(device9->SetRenderState(
			D3DRS_SRGBWRITEENABLE,
			srgbWrite ? TRUE : FALSE)) && ok;
		return ok;
	}

	void fillQuad(
		WorldPostProcessVertex *vertices,
		Int x,
		Int y,
		Int width,
		Int height,
		Real sceneU0,
		Real sceneV0,
		Real sceneU1,
		Real sceneV1)
	{
		vertices[0] = {
			static_cast<float>(x) - 0.5f,
			static_cast<float>(y) - 0.5f,
			0.0f,
			1.0f,
			sceneU0,
			sceneV0,
			0.0f,
			0.0f
		};
		vertices[1] = {
			static_cast<float>(x + width) - 0.5f,
			static_cast<float>(y) - 0.5f,
			0.0f,
			1.0f,
			sceneU1,
			sceneV0,
			1.0f,
			0.0f
		};
		vertices[2] = {
			static_cast<float>(x) - 0.5f,
			static_cast<float>(y + height) - 0.5f,
			0.0f,
			1.0f,
			sceneU0,
			sceneV1,
			0.0f,
			1.0f
		};
		vertices[3] = {
			static_cast<float>(x + width) - 0.5f,
			static_cast<float>(y + height) - 0.5f,
			0.0f,
			1.0f,
			sceneU1,
			sceneV1,
			1.0f,
			1.0f
		};
	}

	Bool drawBloomBlurPass(
		IDirect3DDevice9 *device9,
		Int sourceIndex,
		Int targetIndex,
		float directionX,
		float directionY,
		float radius)
	{
		D3DVIEWPORT9 viewport;
		viewport.X = 0;
		viewport.Y = 0;
		viewport.Width = bloomWidth;
		viewport.Height = bloomHeight;
		viewport.MinZ = 0.0f;
		viewport.MaxZ = 1.0f;

		float constants[8] = {
			1.0f / static_cast<float>(bloomWidth),
			1.0f / static_cast<float>(bloomHeight),
			directionX,
			directionY,
			radius,
			0.0f,
			0.0f,
			0.0f
		};
		WorldPostProcessVertex vertices[4];
		fillQuad(
			vertices,
			0,
			0,
			static_cast<Int>(bloomWidth),
			static_cast<Int>(bloomHeight),
			0.0f,
			0.0f,
			1.0f,
			1.0f);

		Bool ok = true;
		ok = SUCCEEDED(device9->SetRenderTarget(0, bloomSurfaces[targetIndex])) && ok;
		ok = SUCCEEDED(device9->SetViewport(&viewport)) && ok;
		ok = setCommonPassState(device9, bloomBlurPixelShader, false) && ok;
		ok = SUCCEEDED(device9->SetPixelShaderConstantF(0, constants, 2)) && ok;
		ok = SUCCEEDED(device9->SetTexture(0, bloomTextures[sourceIndex])) && ok;
		ok = SUCCEEDED(device9->SetTexture(1, nullptr)) && ok;
		ok = setSamplerState(device9, 0, false) && ok;
		if (ok) {
			ok = SUCCEEDED(device9->DrawPrimitiveUP(
				D3DPT_TRIANGLESTRIP,
				2,
				vertices,
				sizeof(WorldPostProcessVertex)));
		}
		return ok;
	}

	// GeneralsX @feature Copilot 25/08/2026 Extract and blur bloom entirely at reduced resolution.
	Bool drawBloom(
		IDirect3DDevice9 *device9,
		const D3DSURFACE_DESC &targetDesc,
		Int x,
		Int y,
		Int width,
		Int height)
	{
		ModernGraphicsViewport graphicsViewport;
		if (!CalculateModernGraphicsViewport(
				static_cast<Int>(targetDesc.Width),
				static_cast<Int>(targetDesc.Height),
				x,
				y,
				width,
				height,
				&graphicsViewport)) {
			setError("the tactical viewport geometry is invalid");
			return false;
		}

		D3DVIEWPORT9 viewport;
		viewport.X = 0;
		viewport.Y = 0;
		viewport.Width = bloomWidth;
		viewport.Height = bloomHeight;
		viewport.MinZ = 0.0f;
		viewport.MaxZ = 1.0f;

		const float divisor = bloomQuality == ModernGraphicsSettings::BLOOM_LOW ? 4.0f : 2.0f;
		const float knee = bloomThreshold * 0.5f;
		float constants[16] = {
			graphicsViewport.inverseTargetWidth,
			graphicsViewport.inverseTargetHeight,
			static_cast<float>(targetDesc.Width),
			static_cast<float>(targetDesc.Height),
			graphicsViewport.clampU0,
			graphicsViewport.clampV0,
			graphicsViewport.clampU1,
			graphicsViewport.clampV1,
			bloomThreshold,
			knee,
			divisor * 0.5f,
			0.0f,
			0.2126f,
			0.7152f,
			0.0722f,
			0.0f
		};
		WorldPostProcessVertex vertices[4];
		fillQuad(
			vertices,
			0,
			0,
			static_cast<Int>(bloomWidth),
			static_cast<Int>(bloomHeight),
			graphicsViewport.u0,
			graphicsViewport.v0,
			graphicsViewport.u1,
			graphicsViewport.v1);

		Bool ok = true;
		ok = SUCCEEDED(device9->SetDepthStencilSurface(nullptr)) && ok;
		ok = SUCCEEDED(device9->SetRenderTarget(0, bloomSurfaces[0])) && ok;
		ok = SUCCEEDED(device9->SetViewport(&viewport)) && ok;
		ok = setCommonPassState(device9, bloomExtractPixelShader, false) && ok;
		ok = SUCCEEDED(device9->SetPixelShaderConstantF(0, constants, 4)) && ok;
		ok = SUCCEEDED(device9->SetTexture(0, sourceTexture)) && ok;
		ok = SUCCEEDED(device9->SetTexture(1, nullptr)) && ok;
		ok = setSamplerState(device9, 0, true) && ok;
		if (ok) {
			ok = SUCCEEDED(device9->DrawPrimitiveUP(
				D3DPT_TRIANGLESTRIP,
				2,
				vertices,
				sizeof(WorldPostProcessVertex)));
		}

		Int blurIterations = bloomQuality == ModernGraphicsSettings::BLOOM_HIGH ? 2 : 1;
		for (Int iteration = 0; ok && iteration < blurIterations; ++iteration) {
			float radius = 1.0f;
			if (bloomQuality == ModernGraphicsSettings::BLOOM_MEDIUM) {
				radius = 1.35f;
			} else if (bloomQuality == ModernGraphicsSettings::BLOOM_HIGH) {
				radius = iteration == 0 ? 1.15f : 2.15f;
			}
			ok = drawBloomBlurPass(device9, 0, 1, 1.0f, 0.0f, radius) && ok;
			ok = drawBloomBlurPass(device9, 1, 0, 0.0f, 1.0f, radius) && ok;
		}

		if (!ok) {
			setError("the D3D9 backend could not execute the reduced-resolution bloom passes");
		}
		return ok;
	}

	// GeneralsX @feature Copilot 25/08/2026 Composite FXAA, bloom, ACES, and grading while preserving world alpha.
	Bool drawComposite(
		IDirect3DDevice9 *device9,
		IDirect3DSurface9 *renderTarget,
		const D3DSURFACE_DESC &targetDesc,
		Int x,
		Int y,
		Int width,
		Int height)
	{
		ModernGraphicsViewport graphicsViewport;
		if (!CalculateModernGraphicsViewport(
				static_cast<Int>(targetDesc.Width),
				static_cast<Int>(targetDesc.Height),
				x,
				y,
				width,
				height,
				&graphicsViewport)) {
			setError("the tactical viewport geometry is invalid");
			return false;
		}

		D3DVIEWPORT9 viewport;
		viewport.X = static_cast<DWORD>(x);
		viewport.Y = static_cast<DWORD>(y);
		viewport.Width = static_cast<DWORD>(width);
		viewport.Height = static_cast<DWORD>(height);
		viewport.MinZ = 0.0f;
		viewport.MaxZ = 1.0f;

		float constants[24] = {
			graphicsViewport.inverseTargetWidth,
			graphicsViewport.inverseTargetHeight,
			static_cast<float>(targetDesc.Width),
			static_cast<float>(targetDesc.Height),
			graphicsViewport.clampU0,
			graphicsViewport.clampV0,
			graphicsViewport.clampU1,
			graphicsViewport.clampV1,
			0.35f,
			0.125f,
			0.0312f,
			fxaaEnabled ? 1.0f : 0.0f,
			0.2126f,
			0.7152f,
			0.0722f,
			0.0f,
			colorGradingEnabled ? colorExposure : 1.0f,
			colorGradingEnabled ? colorContrast : 1.0f,
			colorGradingEnabled ? colorSaturation : 1.0f,
			toneMappingEnabled ? 1.0f : 0.0f,
			bloomQuality != ModernGraphicsSettings::BLOOM_OFF ? bloomIntensity : 0.0f,
			0.0f,
			0.0f,
			0.0f
		};
		WorldPostProcessVertex vertices[4];
		fillQuad(
			vertices,
			x,
			y,
			width,
			height,
			graphicsViewport.u0,
			graphicsViewport.v0,
			graphicsViewport.u1,
			graphicsViewport.v1);

		Bool ok = true;
		ok = SUCCEEDED(device9->SetDepthStencilSurface(nullptr)) && ok;
		ok = SUCCEEDED(device9->SetRenderTarget(0, renderTarget)) && ok;
		ok = SUCCEEDED(device9->SetViewport(&viewport)) && ok;
		ok = setCommonPassState(device9, compositePixelShader, true) && ok;
		ok = SUCCEEDED(device9->SetPixelShaderConstantF(0, constants, 6)) && ok;
		ok = SUCCEEDED(device9->SetTexture(0, sourceTexture)) && ok;
		ok = SUCCEEDED(device9->SetTexture(
			1,
			bloomQuality != ModernGraphicsSettings::BLOOM_OFF ? bloomTextures[0] : nullptr)) && ok;
		ok = setSamplerState(device9, 0, true) && ok;
		if (bloomQuality != ModernGraphicsSettings::BLOOM_OFF) {
			ok = setSamplerState(device9, 1, false) && ok;
		}
		if (ok) {
			ok = SUCCEEDED(device9->DrawPrimitiveUP(
				D3DPT_TRIANGLESTRIP,
				2,
				vertices,
				sizeof(WorldPostProcessVertex)));
		}
		if (!ok) {
			setError("the D3D9 backend could not execute the world composite pass");
		}
		return ok;
	}

	Bool createTimingQueries(IDirect3DDevice9 *device9)
	{
		for (Int i = 0; i < TIMER_SLOT_COUNT; ++i) {
			if (FAILED(device9->CreateQuery(D3DQUERYTYPE_TIMESTAMPDISJOINT, &timerSlots[i].disjoint)) ||
				FAILED(device9->CreateQuery(D3DQUERYTYPE_TIMESTAMPFREQ, &timerSlots[i].frequency)) ||
				FAILED(device9->CreateQuery(D3DQUERYTYPE_TIMESTAMP, &timerSlots[i].start)) ||
				FAILED(device9->CreateQuery(D3DQUERYTYPE_TIMESTAMP, &timerSlots[i].end))) {
				releaseTimingQueries();
				return false;
			}
		}
		return true;
	}

	void releaseTimingQueries()
	{
		for (Int i = 0; i < TIMER_SLOT_COUNT; ++i) {
			ReleaseBackendCom(timerSlots[i].end);
			ReleaseBackendCom(timerSlots[i].start);
			ReleaseBackendCom(timerSlots[i].frequency);
			ReleaseBackendCom(timerSlots[i].disjoint);
			timerSlots[i].pending = false;
		}
	}

	void beginTiming()
	{
		activeTimingSlot = -1;
		if (!timingAvailable) {
			return;
		}
		TimerSlot &slot = timerSlots[timingWriteSlot];
		if (slot.pending) {
			return;
		}
		if (FAILED(slot.disjoint->Issue(D3DISSUE_BEGIN)) ||
			FAILED(slot.frequency->Issue(D3DISSUE_END)) ||
			FAILED(slot.start->Issue(D3DISSUE_END))) {
			timingAvailable = false;
			return;
		}
		activeTimingSlot = timingWriteSlot;
	}

	void endTiming()
	{
		if (activeTimingSlot < 0) {
			return;
		}
		TimerSlot &slot = timerSlots[activeTimingSlot];
		if (FAILED(slot.end->Issue(D3DISSUE_END)) ||
			FAILED(slot.disjoint->Issue(D3DISSUE_END))) {
			timingAvailable = false;
			activeTimingSlot = -1;
			return;
		}
		slot.pending = true;
		timingWriteSlot = (activeTimingSlot + 1) % TIMER_SLOT_COUNT;
		activeTimingSlot = -1;
	}

	void pollTimingQueries()
	{
		if (!timingAvailable) {
			return;
		}
		for (Int i = 0; i < TIMER_SLOT_COUNT; ++i) {
			TimerSlot &slot = timerSlots[i];
			if (!slot.pending) {
				continue;
			}
			BOOL disjoint = TRUE;
			UINT64 frequency = 0;
			UINT64 start = 0;
			UINT64 end = 0;
			HRESULT disjointResult = slot.disjoint->GetData(&disjoint, sizeof(disjoint), 0);
			HRESULT frequencyResult = slot.frequency->GetData(&frequency, sizeof(frequency), 0);
			HRESULT startResult = slot.start->GetData(&start, sizeof(start), 0);
			HRESULT endResult = slot.end->GetData(&end, sizeof(end), 0);
			if (disjointResult == S_FALSE || frequencyResult == S_FALSE ||
				startResult == S_FALSE || endResult == S_FALSE) {
				continue;
			}
			slot.pending = false;
			if (FAILED(disjointResult) || FAILED(frequencyResult) ||
				FAILED(startResult) || FAILED(endResult) ||
				disjoint || frequency == 0 || end < start) {
				continue;
			}
			float milliseconds =
				static_cast<float>(static_cast<double>(end - start) * 1000.0 /
				static_cast<double>(frequency));
			recordTimingSample(milliseconds);
		}
	}

	void recordTimingSample(float milliseconds)
	{
		timingSamples[timingSampleCount++] = milliseconds;
		if (timingSampleCount < TIMING_SAMPLE_COUNT) {
			return;
		}

		float sorted[TIMING_SAMPLE_COUNT];
		for (Int i = 0; i < TIMING_SAMPLE_COUNT; ++i) {
			sorted[i] = timingSamples[i];
		}
		std::sort(sorted, sorted + TIMING_SAMPLE_COUNT);
		float median = (sorted[15] + sorted[16]) * 0.5f;
		float p95 = sorted[30];
		lastMedianMs = median;
		lastP95Ms = p95;
		if (median > gpuBudgetMs || p95 > gpuBudgetMs) {
			++overBudgetWindows;
			if (overBudgetWindows >= 3) {
				budgetExceeded = true;
			}
		} else {
			overBudgetWindows = 0;
		}
		timingSampleCount = 0;
	}

	IGeneralsXD3D8Interop *interop;
	IDirect3DTexture9 *sourceTexture;
	IDirect3DSurface9 *sourceSurface;
	IDirect3DPixelShader9 *compositePixelShader;
	IDirect3DPixelShader9 *bloomExtractPixelShader;
	IDirect3DPixelShader9 *bloomBlurPixelShader;
	IDirect3DTexture9 *bloomTextures[2];
	IDirect3DSurface9 *bloomSurfaces[2];
	UINT sourceWidth;
	UINT sourceHeight;
	D3DFORMAT sourceFormat;
	UINT bloomWidth;
	UINT bloomHeight;
	D3DFORMAT bloomFormat;
	Bool available;
	Bool timingAvailable;
	Bool ssaoAvailable;
	Bool budgetExceeded;
	Bool fxaaEnabled;
	Bool toneMappingEnabled;
	Bool colorGradingEnabled;
	ModernGraphicsSettings::BloomQuality bloomQuality;
	float bloomIntensity;
	float bloomThreshold;
	float colorExposure;
	float colorContrast;
	float colorSaturation;
	float gpuBudgetMs;
	TimerSlot timerSlots[TIMER_SLOT_COUNT];
	Int timingWriteSlot;
	Int activeTimingSlot;
	float timingSamples[TIMING_SAMPLE_COUNT];
	Int timingSampleCount;
	Int overBudgetWindows;
	float lastMedianMs;
	float lastP95Ms;
	char lastError[192];
	char ssaoStatusReason[192];
};

#else

class D3D9InteropBackend::Impl
{
public:
	Impl() {}
	Bool initialize(void *, const ModernGraphicsSettings &) { return false; }
	void shutdown() {}
	Bool renderWorld(Int, Int, Int, Int) { return false; }
	Bool available() const { return false; }
	const char *error() const { return "the build does not include D3D9 interop support"; }
	const char *ssaoStatus() const { return "SSAO disabled: the build does not include D3D9 interop support"; }
};

#endif

D3D9InteropBackend::D3D9InteropBackend() :
	m_impl(new Impl())
{
}

D3D9InteropBackend::~D3D9InteropBackend()
{
	delete m_impl;
}

Bool D3D9InteropBackend::initialize(void *d3d8Device, const ModernGraphicsSettings &settings)
{
	return m_impl != nullptr && m_impl->initialize(d3d8Device, settings);
}

void D3D9InteropBackend::shutdown()
{
	if (m_impl != nullptr) {
		m_impl->shutdown();
	}
}

Bool D3D9InteropBackend::renderWorld(Int x, Int y, Int width, Int height)
{
	return m_impl != nullptr && m_impl->renderWorld(x, y, width, height);
}

Bool D3D9InteropBackend::isAvailable() const
{
#if defined(GENERALSX_D3D9_INTEROP_AVAILABLE)
	return m_impl != nullptr && m_impl->available;
#else
	return false;
#endif
}

Bool D3D9InteropBackend::isTimingAvailable() const
{
#if defined(GENERALSX_D3D9_INTEROP_AVAILABLE)
	return m_impl != nullptr && m_impl->timingAvailable;
#else
	return false;
#endif
}

Bool D3D9InteropBackend::isSsaoAvailable() const
{
#if defined(GENERALSX_D3D9_INTEROP_AVAILABLE)
	return m_impl != nullptr && m_impl->ssaoAvailable;
#else
	return false;
#endif
}

Bool D3D9InteropBackend::exceededBudget() const
{
#if defined(GENERALSX_D3D9_INTEROP_AVAILABLE)
	return m_impl != nullptr && m_impl->budgetExceeded;
#else
	return false;
#endif
}

Real D3D9InteropBackend::getLastMedianGpuMs() const
{
#if defined(GENERALSX_D3D9_INTEROP_AVAILABLE)
	return m_impl != nullptr ? m_impl->lastMedianMs : 0.0f;
#else
	return 0.0f;
#endif
}

Real D3D9InteropBackend::getLastP95GpuMs() const
{
#if defined(GENERALSX_D3D9_INTEROP_AVAILABLE)
	return m_impl != nullptr ? m_impl->lastP95Ms : 0.0f;
#else
	return 0.0f;
#endif
}

const char *D3D9InteropBackend::getLastError() const
{
#if defined(GENERALSX_D3D9_INTEROP_AVAILABLE)
	return m_impl != nullptr ? m_impl->lastError : "the D3D9 interop backend is unavailable";
#else
	return m_impl != nullptr ? m_impl->error() : "the D3D9 interop backend is unavailable";
#endif
}

const char *D3D9InteropBackend::getSsaoStatusReason() const
{
#if defined(GENERALSX_D3D9_INTEROP_AVAILABLE)
	return m_impl != nullptr ? m_impl->ssaoStatusReason : "SSAO capability is unavailable";
#else
	return m_impl != nullptr ? m_impl->ssaoStatus() : "SSAO capability is unavailable";
#endif
}
