/*
**	This program is free software: you can redistribute it and/or modify
**	it under the terms of the GNU General Public License as published by
**	the Free Software Foundation, either version 3 of the License, or
**	(at your option) any later version.
*/

#include "W3DDevice/GameClient/D3D9StateGuard.h"

#if defined(GENERALSX_D3D9_INTEROP_AVAILABLE)

#ifdef D3DCURSOR_IMMEDIATE_UPDATE
#undef D3DCURSOR_IMMEDIATE_UPDATE
#endif
#include <d3d9.h>

template <typename T> static void ReleaseCom(T *&object)
{
	if (object != nullptr) {
		object->Release();
		object = nullptr;
	}
}

class D3D9StateGuard::Impl
{
public:
	explicit Impl(IDirect3DDevice9 *device9) :
		device(device9),
		renderTarget(nullptr),
		depthStencil(nullptr),
		vertexShader(nullptr),
		pixelShader(nullptr),
		vertexDeclaration(nullptr),
		stream(nullptr),
		streamOffset(0),
		streamStride(0),
		fvf(0),
		valid(false),
		restored(false)
	{
		textures[0] = nullptr;
		textures[1] = nullptr;
		if (device == nullptr) {
			return;
		}

		// GeneralsX @feature Copilot 25/08/2026 Preserve both samplers and all constants touched by multipass post-processing.
		device->AddRef();
		valid =
			SUCCEEDED(device->GetRenderTarget(0, &renderTarget)) &&
			SUCCEEDED(device->GetDepthStencilSurface(&depthStencil)) &&
			SUCCEEDED(device->GetViewport(&viewport)) &&
			SUCCEEDED(device->GetVertexShader(&vertexShader)) &&
			SUCCEEDED(device->GetPixelShader(&pixelShader)) &&
			SUCCEEDED(device->GetVertexDeclaration(&vertexDeclaration)) &&
			SUCCEEDED(device->GetStreamSource(0, &stream, &streamOffset, &streamStride)) &&
			captureTextures() &&
			captureRenderStates() &&
			captureSamplerStates() &&
			SUCCEEDED(device->GetPixelShaderConstantF(0, constants, 6));
		if (valid && vertexDeclaration == nullptr) {
			valid = SUCCEEDED(device->GetFVF(&fvf));
		}
	}

	~Impl()
	{
		restore();
		ReleaseCom(textures[1]);
		ReleaseCom(textures[0]);
		ReleaseCom(stream);
		ReleaseCom(vertexDeclaration);
		ReleaseCom(pixelShader);
		ReleaseCom(vertexShader);
		ReleaseCom(depthStencil);
		ReleaseCom(renderTarget);
		ReleaseCom(device);
	}

	Bool restore()
	{
		if (restored) {
			return valid;
		}
		restored = true;
		if (!valid) {
			return false;
		}

		Bool ok = true;
		ok = SUCCEEDED(device->SetRenderTarget(0, renderTarget)) && ok;
		ok = SUCCEEDED(device->SetDepthStencilSurface(depthStencil)) && ok;
		ok = SUCCEEDED(device->SetViewport(&viewport)) && ok;
		ok = SUCCEEDED(device->SetVertexShader(vertexShader)) && ok;
		ok = SUCCEEDED(device->SetPixelShader(pixelShader)) && ok;
		if (vertexDeclaration != nullptr) {
			ok = SUCCEEDED(device->SetVertexDeclaration(vertexDeclaration)) && ok;
		} else {
			ok = SUCCEEDED(device->SetFVF(fvf)) && ok;
		}
		ok = SUCCEEDED(device->SetStreamSource(0, stream, streamOffset, streamStride)) && ok;
		ok = restoreTextures() && ok;
		ok = restoreRenderStates() && ok;
		ok = restoreSamplerStates() && ok;
		ok = SUCCEEDED(device->SetPixelShaderConstantF(0, constants, 6)) && ok;
		valid = ok;
		return ok;
	}

	Bool captureTextures()
	{
		for (Int sampler = 0; sampler < 2; ++sampler) {
			if (FAILED(device->GetTexture(sampler, &textures[sampler]))) {
				return false;
			}
		}
		return true;
	}

	Bool restoreTextures()
	{
		Bool ok = true;
		for (Int sampler = 0; sampler < 2; ++sampler) {
			ok = SUCCEEDED(device->SetTexture(sampler, textures[sampler])) && ok;
		}
		return ok;
	}

	Bool captureRenderStates()
	{
		static const D3DRENDERSTATETYPE states[9] = {
			D3DRS_ZENABLE, D3DRS_ZWRITEENABLE, D3DRS_ALPHABLENDENABLE,
			D3DRS_ALPHATESTENABLE, D3DRS_CULLMODE, D3DRS_COLORWRITEENABLE,
			D3DRS_SRGBWRITEENABLE, D3DRS_SCISSORTESTENABLE, D3DRS_STENCILENABLE
		};
		for (Int i = 0; i < 9; ++i) {
			renderStateTypes[i] = states[i];
			if (FAILED(device->GetRenderState(states[i], &renderStates[i]))) {
				return false;
			}
		}
		return true;
	}

	Bool restoreRenderStates()
	{
		Bool ok = true;
		for (Int i = 0; i < 9; ++i) {
			ok = SUCCEEDED(device->SetRenderState(renderStateTypes[i], renderStates[i])) && ok;
		}
		return ok;
	}

	Bool captureSamplerStates()
	{
		static const D3DSAMPLERSTATETYPE states[7] = {
			D3DSAMP_ADDRESSU, D3DSAMP_ADDRESSV, D3DSAMP_MAGFILTER,
			D3DSAMP_MINFILTER, D3DSAMP_MIPFILTER, D3DSAMP_SRGBTEXTURE,
			D3DSAMP_MAXANISOTROPY
		};
		for (Int i = 0; i < 7; ++i) {
			samplerStateTypes[i] = states[i];
			for (Int sampler = 0; sampler < 2; ++sampler) {
				if (FAILED(device->GetSamplerState(sampler, states[i], &samplerStates[sampler][i]))) {
					return false;
				}
			}
		}
		return true;
	}

	Bool restoreSamplerStates()
	{
		Bool ok = true;
		for (Int sampler = 0; sampler < 2; ++sampler) {
			for (Int i = 0; i < 7; ++i) {
				ok = SUCCEEDED(
					device->SetSamplerState(sampler, samplerStateTypes[i], samplerStates[sampler][i])) && ok;
			}
		}
		return ok;
	}

	IDirect3DDevice9 *device;
	IDirect3DSurface9 *renderTarget;
	IDirect3DSurface9 *depthStencil;
	IDirect3DVertexShader9 *vertexShader;
	IDirect3DPixelShader9 *pixelShader;
	IDirect3DVertexDeclaration9 *vertexDeclaration;
	IDirect3DVertexBuffer9 *stream;
	IDirect3DBaseTexture9 *textures[2];
	UINT streamOffset;
	UINT streamStride;
	DWORD fvf;
	D3DVIEWPORT9 viewport;
	D3DRENDERSTATETYPE renderStateTypes[9];
	DWORD renderStates[9];
	D3DSAMPLERSTATETYPE samplerStateTypes[7];
	DWORD samplerStates[2][7];
	float constants[24];
	Bool valid;
	Bool restored;
};

#else

class D3D9StateGuard::Impl
{
public:
	explicit Impl(void *) {}
};

#endif

D3D9StateGuard::D3D9StateGuard(void *device) :
#if defined(GENERALSX_D3D9_INTEROP_AVAILABLE)
	m_impl(new Impl(static_cast<IDirect3DDevice9 *>(device)))
#else
	m_impl(new Impl(device))
#endif
{
}

D3D9StateGuard::~D3D9StateGuard()
{
	delete m_impl;
}

Bool D3D9StateGuard::isValid() const
{
#if defined(GENERALSX_D3D9_INTEROP_AVAILABLE)
	return m_impl != nullptr && m_impl->valid;
#else
	return false;
#endif
}

Bool D3D9StateGuard::restore()
{
#if defined(GENERALSX_D3D9_INTEROP_AVAILABLE)
	return m_impl != nullptr && m_impl->restore();
#else
	return false;
#endif
}
