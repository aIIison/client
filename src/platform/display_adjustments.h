#pragma once

#include "abi.h"
#include "console_commands.h"
#include "render/d3d9_api.h"
#include "display_hooks.h"
#include "hook.h"
#include "portal2_context.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <vector>

namespace p2sr {
	// r_intensity bounds, matching Quake Live's 0.0..2.0 range with 1.0 neutral.
	constexpr float min_intensity{ 0.0f };
	constexpr float max_intensity{ 2.0f };

	// return the final-frame exponent relative to Source's neutral 2.2 curve.
	float monitor_gamma_curve( float monitor_gamma ) noexcept;

	// what one final-frame pass applies: the curve's exponent and the linear
	// multiplier before it.
	struct final_pass_t {
		float m_curve{ 1.0f };
		float m_intensity{ 1.0f };
	};

	// the pass for this frame; false when there is nothing to do. DXVK
	// applies the game's own gamma ramp to a fullscreen swap chain only
	// (docs/re/display_adjustments.md), so the curve is ours only in a window
	// (borderless included); in exclusive fullscreen only r_intensity is left.
	bool final_pass( bool windowed, float monitor_gamma, float intensity, final_pass_t& pass ) noexcept;

	// describe one low-resolution view and the slot it must fill. Portal 2
	// preserves split-screen origins while scaling only each slot's dimensions.
	struct viewport_scale_t {
		RECT m_source{ };
		RECT m_destination{ };
	};

	bool scaled_viewport_rect( const D3DVIEWPORT9&    viewport,
	                           const D3DSURFACE_DESC& target,
	                           float                  scale,
	                           viewport_scale_t&      result ) noexcept;

	// mat_viewportscale is below 1: the only case the scaled-view path, the
	// zero-size clamp and the CommitSetViewports patch take effect (#1014).
	bool viewport_scale_active( float scale ) noexcept;

	// clamp a degenerate 0-size viewport to one pixel so D3D9 does not silently
	// keep the previous (possibly fullscreen) viewport for a hidden split-slot.
	D3DVIEWPORT9 clamp_degenerate_viewport( const D3DVIEWPORT9& viewport ) noexcept;

	// the bytes the CommitSetViewports patch rewrites at a match of
	// signature: every `74 ??` in the signature is one of the two zero-size
	// branches (je short), and expected runs from the match to the end of the
	// second, as code has it; patched has both branches NOP'd. false unless
	// the signature has exactly two.
	bool viewport_commit_patch( const std::uint8_t*          code,
	                            const char*                  signature,
	                            std::vector< std::uint8_t >& expected,
	                            std::vector< std::uint8_t >& patched );

	// p2boost's DisplayAdjustments: restores two display controls that Portal
	// 2's DXVK path does not finish. viewport scaling (mat_viewportscale) is
	// expanded before VGUI, always: the client has no switch for the upscale.
	// monitor gamma (mat_monitorgamma, in a window) and r_intensity are applied
	// after every final UI draw, the client's included.
	//
	// the render hook owns Present and Reset (render_hook.h) and calls
	// begin_present, end_present and before_reset from them, so the pass
	// lands after the UI; this class hooks SetViewport itself. install( )
	// runs on the game thread at the first frame (the console), attach( )
	// once the render hook found the device.
	class DisplayAdjustments final : public DisplayHooks {
	public:
		~DisplayAdjustments( );

		DisplayAdjustments( )                                      = default;
		DisplayAdjustments( const DisplayAdjustments& )            = delete;
		DisplayAdjustments& operator=( const DisplayAdjustments& ) = delete;

		// the cvars, the r_intensity command, and mat_viewportscale without
		// its cheat flag so the Video page's Render scale can set it. false
		// when a cvar is missing.
		bool install( sdk::ICvar* cvar );

		// hooks SetViewport on the device and finds the shader API's
		// zero-size viewport skip, patched only while the scale is below 1.
		// false when SetViewport couldn't be hooked; the commit patch is
		// optional (viewport_commit_found( )).
		bool attach( IDirect3DDevice9* device, const portal2_modules_t& modules );
		void remove( );

		bool installed( ) const noexcept {
			return m_installed;
		}

		bool available( ) const noexcept {
			return m_attached.load( std::memory_order_acquire );
		}

		// the shader API's CommitSetViewports skips zero-size viewports, which
		// leaves the previous (possibly fullscreen) viewport active when a hidden
		// split-screen slot renders at a scale below 1. this is the engine-side
		// companion to the degenerate-viewport clamp in SetViewport: found at
		// attach, applied by begin_present only while the scale is below 1.
		bool viewport_commit_found( ) const noexcept {
			return m_viewport_commit_address != nullptr;
		}

		bool viewport_commit_installed( ) const noexcept {
			return m_viewport_commit.installed( );
		}

		std::uint64_t gamma_passes( ) const noexcept {
			return m_gamma_passes.load( std::memory_order_relaxed );
		}

		std::uint64_t viewport_passes( ) const noexcept {
			return m_viewport_passes.load( std::memory_order_relaxed );
		}

		// the swap chain is windowed (borderless included) as of the last
		// Reset; false in exclusive fullscreen.
		bool windowed( ) const noexcept {
			return m_windowed.load( std::memory_order_relaxed );
		}

		// Quake-style r_intensity: a linear RGB multiplier applied to the final
		// frame before the monitor-gamma curve. 1.0 is neutral.
		float intensity( ) const noexcept {
			return m_intensity.load( std::memory_order_relaxed );
		}

		void set_intensity( float intensity ) noexcept {
			m_intensity.store( std::clamp( intensity, min_intensity, max_intensity ), std::memory_order_relaxed );
		}

		// render thread, from the render hook's Present: begin_present
		// applies or removes the commit patch as the scale crosses 1 and
		// finishes a pending scaled view before the UI draws; set_ui_drawing
		// brackets the UI's own viewports, which are never game views;
		// draw_final_pass draws the gamma pass after the UI and says whether
		// it did; end_present, after the real Present, puts back the frame the
		// pass read.
		void begin_present( IDirect3DDevice9* device );
		void set_ui_drawing( bool drawing ) noexcept {
			m_internal_viewport = drawing;
		}
		bool draw_final_pass( IDirect3DDevice9* device );
		void end_present( IDirect3DDevice9* device, bool drawn );

		// from the render hook's Reset, before the real one: default-pool
		// resources go, and the new parameters say windowed or fullscreen.
		void before_reset( const D3DPRESENT_PARAMETERS* parameters );

		// render thread: finish the pending expansion of the scaled slot whose
		// final rect is destination now, instead of at its next unscaled
		// viewport. a feature that copies the slot's final picture calls this
		// first, since a slot without HUD draws may not set that viewport.
		void finish_scaled_view( IDirect3DDevice9* device, const RECT& destination ) override;

		// other features' default-pool resources and render-target contents
		// must also be dropped at IDirect3DDevice9::Reset; this one hook already
		// owns that boundary. a context registers at most one listener.
		bool add_reset_listener( reset_listener_fn_t listener, void* context ) noexcept override;
		void remove_reset_listener( void* context ) noexcept override;

	private:
		using set_viewport_fn_t = HRESULT( P2SR_STDCALL* )( IDirect3DDevice9*, const D3DVIEWPORT9* );

		static void P2SR_CDECL IntensityCommand( const sdk::CCommand& command );

		bool apply_viewport_scale( IDirect3DDevice9* device, const viewport_scale_t& view );
		bool ensure_upscale_target( IDirect3DDevice9* device, LONG width, LONG height );
		void clear_back_buffer_rects( IDirect3DDevice9* device, const D3DRECT* rects, DWORD count );
		bool copy_back_buffer( IDirect3DDevice9*    device,
		                       const RECT*          source,
		                       const RECT*          destination,
		                       D3DTEXTUREFILTERTYPE filter );
		bool restore_back_buffer( IDirect3DDevice9* device );
		bool draw_fullscreen_copy( IDirect3DDevice9* device, float curve, float intensity );
		bool ensure_copy_target( IDirect3DDevice9* device, const D3DSURFACE_DESC& description );
		bool ensure_gamma_resources( IDirect3DDevice9* device );
		void release_resources( );
		void find_viewport_commit( const portal2_modules_t& modules );
		void sync_viewport_commit( );

		static HRESULT P2SR_STDCALL SetViewport( IDirect3DDevice9* device, const D3DVIEWPORT9* viewport );

		static DisplayAdjustments*              m_instance;
		static std::atomic< set_viewport_fn_t > m_original_set_viewport;
		ConsoleCommandRegistry                  m_commands;
		con_var_t*                              m_monitor_gamma{ };
		con_var_t*                              m_viewport_scale{ };
		IDirect3DDevice9*                       m_device{ };
		com_ptr< IDirect3DTexture9 >            m_copy_texture;
		com_ptr< IDirect3DTexture9 >            m_upscale_texture;
		com_ptr< IDirect3DPixelShader9 >        m_gamma_shader;
		com_ptr< IDirect3DStateBlock9 >         m_state_block;
		unsigned int                            m_copy_width{ };
		unsigned int                            m_copy_height{ };
		unsigned int                            m_upscale_width{ };
		unsigned int                            m_upscale_height{ };
		D3DFORMAT                               m_copy_format{ D3DFMT_UNKNOWN };
		viewport_scale_t                        m_scaled_view{ };
		bool                                    m_scaled_view_pending{ };
		bool                                    m_internal_viewport{ };
		bool                                    m_installed{ };
		std::atomic_bool                        m_attached{ };
		std::atomic_bool                        m_windowed{ true };
		VmtHook                                 m_set_viewport;
		BytePatch                               m_viewport_commit;
		void*                                   m_viewport_commit_address{ };
		std::vector< std::uint8_t >             m_viewport_commit_expected;
		std::vector< std::uint8_t >             m_viewport_commit_patched;
		std::atomic< float >                    m_intensity{ 1.0f };
		std::atomic_uint64_t                    m_gamma_passes{ };
		std::atomic_uint64_t                    m_viewport_passes{ };

		struct reset_listener_t {
			std::atomic< reset_listener_fn_t > m_listener{ };
			void*                              m_context{ };
		};
		std::array< reset_listener_t, 2 > m_reset_listeners{ };
	};

}
