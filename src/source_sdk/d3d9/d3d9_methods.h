#pragma once

#include "com_method.h"

#include <d3d9.h>

// the methods of Direct3D 9 that the client hooks, in d3d9.h's order. DXVK implements the same ABI, so the slots are
// the same on both OSes (docs/re/renderer.md).
namespace p2sr::sdk::d3d9 {

	// IUnknown
	inline constexpr ComMethod< &IUnknown::Release, 2 > Release;

	// IDirect3D9
	inline constexpr ComMethod< &IDirect3D9::CreateDevice, 16 > CreateDevice;

	// IDirect3DDevice9
	inline constexpr ComMethod< &IDirect3DDevice9::Reset, 16 >                       Reset;
	inline constexpr ComMethod< &IDirect3DDevice9::Present, 17 >                     Present;
	inline constexpr ComMethod< &IDirect3DDevice9::CreateTexture, 23 >               CreateTexture;
	inline constexpr ComMethod< &IDirect3DDevice9::CreateVolumeTexture, 24 >         CreateVolumeTexture;
	inline constexpr ComMethod< &IDirect3DDevice9::CreateCubeTexture, 25 >           CreateCubeTexture;
	inline constexpr ComMethod< &IDirect3DDevice9::CreateVertexBuffer, 26 >          CreateVertexBuffer;
	inline constexpr ComMethod< &IDirect3DDevice9::CreateIndexBuffer, 27 >           CreateIndexBuffer;
	inline constexpr ComMethod< &IDirect3DDevice9::CreateRenderTarget, 28 >          CreateRenderTarget;
	inline constexpr ComMethod< &IDirect3DDevice9::CreateDepthStencilSurface, 29 >   CreateDepthStencilSurface;
	inline constexpr ComMethod< &IDirect3DDevice9::CreateOffscreenPlainSurface, 36 > CreateOffscreenPlainSurface;
	inline constexpr ComMethod< &IDirect3DDevice9::SetViewport, 47 >                 SetViewport;
	inline constexpr ComMethod< &IDirect3DDevice9::CreateStateBlock, 59 >            CreateStateBlock;
	inline constexpr ComMethod< &IDirect3DDevice9::EndStateBlock, 61 >               EndStateBlock;
	inline constexpr ComMethod< &IDirect3DDevice9::CreateVertexDeclaration, 86 >     CreateVertexDeclaration;
	inline constexpr ComMethod< &IDirect3DDevice9::CreateVertexShader, 91 >          CreateVertexShader;
	inline constexpr ComMethod< &IDirect3DDevice9::CreatePixelShader, 106 >          CreatePixelShader;
	inline constexpr ComMethod< &IDirect3DDevice9::CreateQuery, 118 >                CreateQuery;

	// what d3d9.dll and DXVK export.
	using Direct3DCreate9_fn_t = decltype( &::Direct3DCreate9 );

}
