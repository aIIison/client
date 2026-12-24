#pragma once

#include "abi.h"
#include "console_commands.h"
#include "render/d3d9_api.h"
#include "display_hooks.h"
#include "game_modules.h"
#include "hook.h"
#include "on_linux.h"
#include "portal2_context.h"
#include "signature.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <vector>

namespace p2sr {
	// shaderapivk's CommitSetViewports skips a viewport without a width or a height: [1: ] and [2: ] are its two
	// branches (docs/re/display_adjustments.md).
	inline constexpr Signature viewport_commit_skip{
	    sdk::shader_api, "83 7E 08 00 [1: 74 ?] 83 7E 0C 00 [2: 74 ?] A1 ? ? ? ? 8B 08 8B 91 BC 00 00 00",
	    on_linux(
	        "8B 53 08 85 D2 [1: 74 ?] 8B 43 0C 85 C0 [2: 74 ?] A1 ? ? ? ? 83 EC 08 8B 10 53 50 FF 92 BC 00 00 00" ) };

	// r_intensity bounds, matching Quake Live's 0.0..2.0 range with 1.0 neutral.
	constexpr float min_intensity{ 0.0f };
	constexpr float max_intensity{ 2.0f };

	// return the final-frame exponent relative to Source's neutral 2.2 curve.
	float monitor_gamma_curve( float monitor_gamma ) noexcept;

	// what one final-frame pass applies: the curve's exponent and the linear multiplier
	// before it.
	struct final_pass_t {
		float m_curve{ 1.0f };
		float m_intensity{ 1.0f };
	};

	// the pass for this frame; false when there is nothing to do. in exclusive fullscreen
	// DXVK applies the game's own gamma ramp (docs/re/display_adjustments.md), so only
	// r_intensity is left there; a window (borderless included) needs the curve too.
	bool final_pass( bool windowed, float monitor_gamma, float intensity, final_pass_t& pass ) noexcept;

	// one low-resolution view and the slot it must fill. Portal 2 keeps split-screen origins
	// and scales only each slot's size.
	struct viewport_scale_t {
		RECT m_source{ };
		RECT m_destination{ };
	};

	bool scaled_viewport_rect( const D3DVIEWPORT9& viewport, const D3DSURFACE_DESC& target, float scale,
	                           viewport_scale_t& result ) noexcept;

	// mat_viewportscale is below 1: the only case the scaled-view path, the zero-size clamp
	// and the CommitSetViewports patch take effect.
	bool viewport_scale_active( float scale ) noexcept;

	// a 0-size viewport as one pixel: D3D9 would silently keep the previous (possibly
	// fullscreen) viewport for a hidden split-screen slot.
	D3DVIEWPORT9 clamp_degenerate_viewport( const D3DVIEWPORT9& viewport ) noexcept;

	// the bytes the CommitSetViewports patch rewrites where viewport_commit_skip fits: expected runs from there to the
	// end of the second branch, and patched has both NOP'd. false when it wasn't found.
	bool viewport_commit_patch( const found_signature_t& found, std::vector< std::uint8_t >& expected,
	                            std::vector< std::uint8_t >& patched );

	// two display controls that Portal 2's DXVK path doesn't finish, after p2boost's class:
	// render scale (mat_viewportscale) is expanded to its slot before VGUI draws, and monitor
	// gamma (in a window) and r_intensity are applied after every final UI draw.
	class DisplayAdjustments final : public DisplayHooks {
	public:
		~DisplayAdjustments( );

		DisplayAdjustments( )                                      = default;
		DisplayAdjustments( const DisplayAdjustments& )            = delete;
		DisplayAdjustments& operator=( const DisplayAdjustments& ) = delete;

		// game thread, at the first frame (the console): the cvars, the r_intensity command,
		// and mat_viewportscale without its cheat flag, so the Video page's Render scale can
		// set it. false when a cvar is missing.
		bool install( sdk::ICvar* cvar );

		// once the render hook found the device: hooks SetViewport on it and finds the shader
		// API's zero-size viewport skip. false when SetViewport couldn't be hooked; the skip
		// is optional (viewport_commit_found( )).
		bool attach( IDirect3DDevice9* device, const portal2_modules_t& modules );
		void remove( );

		bool installed( ) const noexcept {
			return m_installed;
		}

		bool available( ) const noexcept {
			return m_attached.load( std::memory_order_acquire );
		}

		// the shader API's CommitSetViewports skips zero-size viewports, so a hidden
		// split-screen slot would keep the previous viewport. found at attach; begin_present
		// patches it only while the scale is below 1, and SetViewport clamps what gets through.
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

		// the swap chain is windowed (borderless included) as of the last Reset.
		bool windowed( ) const noexcept {
			return m_windowed.load( std::memory_order_relaxed );
		}

		// Quake-style r_intensity: a linear RGB multiplier applied to the final frame before
		// the monitor-gamma curve. 1.0 is neutral.
		float intensity( ) const noexcept {
			return m_intensity.load( std::memory_order_relaxed );
		}

		void set_intensity( float intensity ) noexcept {
			m_intensity.store( std::clamp( intensity, min_intensity, max_intensity ), std::memory_order_relaxed );
		}

		// ---- the render thread, from the render hook's Present and Reset -----

		// before the UI draws: applies or removes the commit patch as the scale crosses 1,
		// and finishes a scaled view that is still pending.
		void begin_present( IDirect3DDevice9* device );

		// brackets the UI's own viewports, which are never game views.
		void set_ui_drawing( bool drawing ) noexcept {
			m_internal_viewport = drawing;
		}

		// after the UI: the gamma and intensity pass. when it drew (true), end_present puts
		// back the frame it read once that was shown, or a loading frame that stays in the
		// back buffer would go through the pass again and again.
		bool draw_final_pass( IDirect3DDevice9* device );
		void end_present( IDirect3DDevice9* device );

		// before the real Reset: default-pool resources go, and the new parameters say
		// windowed or fullscreen.
		void before_reset( const D3DPRESENT_PARAMETERS* parameters );

		// render thread: expands the scaled slot whose final rect is destination now, instead
		// of at its next unscaled viewport. a feature that copies the slot's final picture
		// calls this first, since a slot without HUD draws may not set that viewport.
		void finish_scaled_view( IDirect3DDevice9* device, const RECT& destination ) override;

		// other features' default-pool resources and render-target contents must also go at
		// IDirect3DDevice9::Reset. a context registers at most one listener.
		bool add_reset_listener( reset_listener_fn_t listener, void* context ) noexcept override;
		void remove_reset_listener( void* context ) noexcept override;

	private:
		using set_viewport_fn_t = HRESULT( P2SR_STDCALL* )( IDirect3DDevice9*, const D3DVIEWPORT9* );

		static void P2SR_CDECL IntensityCommand( const sdk::CCommand& command );

		bool apply_viewport_scale( IDirect3DDevice9* device, const viewport_scale_t& view );
		bool ensure_upscale_target( IDirect3DDevice9* device, LONG width, LONG height );
		void clear_upscale_target( IDirect3DDevice9* device );
		void expand_scaled_view( IDirect3DDevice9* device );
		void clear_back_buffer( IDirect3DDevice9* device, const RECT& area );
		void track_view( IDirect3DDevice9* device, const D3DVIEWPORT9& viewport, float scale );
		bool copy_back_buffer( IDirect3DDevice9* device );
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
		ConVar*                                 m_monitor_gamma{ };
		ConVar*                                 m_viewport_scale{ };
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
