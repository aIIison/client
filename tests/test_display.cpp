#include "render_hook.h"
#include "display_adjustments.h"
#include "fake_cvars.h"
#include "present_path.h"
#include "game_profile.h"
#include "opcodes.h"
#include "pattern.h"
#include "renderer_libraries.h"
#include "report_test_support.h"

#include "tests.h"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace p2sr::tests {
	namespace {
		bool test_render_states( ) {
			for( int state = 0; state <= static_cast< int >( render_state_t::hook_failed ); ++state ) {
				const char* text = render_state_text( static_cast< render_state_t >( state ) );
				if( !text || !text[ 0 ] )
					return false;
			}

			RenderHook hook;

			return hook.state( ) == render_state_t::off && hook.problem( ) == nullptr &&
			       !hook.install( nullptr, nullptr ) && !hook.installed( );
		}

		// p2boost's display adjustment tests.
		bool test_monitor_gamma_curve( ) {
			// 2.2 is a zero-cost identity; lower values brighten and upper values darken.
			const float neutral = monitor_gamma_curve( 2.2f );
			const float bright  = monitor_gamma_curve( 1.6f );
			const float dark    = monitor_gamma_curve( 2.6f );

			return std::fabs( neutral - 1.0f ) < 0.0001f && bright < neutral && dark > neutral;
		}

		bool test_intensity_clamp( ) {
			// p2sr_intensity is clamped to Quake Live's 0.0..2.0 range and 1.0 is neutral.
			DisplayAdjustments adjustments;
			adjustments.set_intensity( 1.25f );

			if( std::fabs( adjustments.intensity( ) - 1.25f ) > 0.0001f )
				return false;

			adjustments.set_intensity( 3.0f );

			if( std::fabs( adjustments.intensity( ) - max_intensity ) > 0.0001f )
				return false;

			adjustments.set_intensity( -1.0f );

			if( std::fabs( adjustments.intensity( ) - min_intensity ) > 0.0001f )
				return false;

			// without the console or a device nothing installs, and nothing crashes.
			portal2_modules_t modules{ };
			return !adjustments.install( nullptr ) && !adjustments.installed( ) &&
			       !adjustments.attach( nullptr, modules ) && !adjustments.available( ) &&
			       adjustments.gamma_passes( ) == 0;
		}

		bool test_reset_keeps_display_mode( ) {
			DisplayAdjustments display;

			// a rejected Reset releases the resources without publishing a new mode.
			display.before_reset( );
			if( !display.windowed( ) )
				return false;

			// a successful switch to fullscreen, then a failed switch back.
			display.before_reset( );
			display.set_windowed( false );
			display.before_reset( );
			if( display.windowed( ) )
				return false;

			display.set_windowed( true );
			return display.windowed( );
		}

		bool test_final_pass_display_mode( ) {
			final_pass_t pass{ };

			// every value neutral: no pass in any mode, so nothing runs.
			if( final_pass( true, 2.2f, 1.0f, pass ) || final_pass( false, 2.2f, 1.0f, pass ) )
				return false;

			// Brightness in a window (borderless too: both are a windowed swap
			// chain) is our curve.
			if( !final_pass( true, 1.8f, 1.0f, pass ) ||
			    std::fabs( pass.m_curve - monitor_gamma_curve( 1.8f ) ) > 0.0001f || pass.m_intensity != 1.0f )
				return false;

			// in exclusive fullscreen DXVK applies the game's own ramp: no pass,
			// or the picture would get it twice.
			if( final_pass( false, 1.8f, 1.0f, pass ) )
				return false;

			// p2sr_intensity is the client's alone, so it still runs there, on a
			// neutral curve.
			if( !final_pass( false, 1.8f, 1.5f, pass ) || pass.m_curve != 1.0f ||
			    std::fabs( pass.m_intensity - 1.5f ) > 0.0001f )
				return false;

			// switching back to a window picks the curve up again.
			return final_pass( true, 1.8f, 1.5f, pass ) &&
			       std::fabs( pass.m_curve - monitor_gamma_curve( 1.8f ) ) < 0.0001f;
		}

		bool present_path_fullscreen( D3DPRESENT_PARAMETERS& parameters ) {
			// fullscreen with mat_vsync 1 and no triple buffering.
			parameters.BackBufferWidth            = 1280;
			parameters.BackBufferHeight           = 720;
			parameters.BackBufferCount            = 1;
			parameters.Windowed                   = FALSE;
			parameters.FullScreen_RefreshRateInHz = 360;
			parameters.PresentationInterval       = D3DPRESENT_INTERVAL_ONE;

			// every field is read from the parameters.
			const present_path_t path = present_path_of( parameters );
			if( !path.m_known || path.m_windowed || path.m_width != 1280 || path.m_height != 720 ||
			    path.m_refresh != 360 || path.m_sync != 1 || dxvk_frame_queue( path ) != 2 )
				return false;

			// the word the render hook publishes gives every field back.
			const present_path_t round = unpack_present_path( pack_present_path( path ) );
			if( !round.m_known || round.m_windowed || round.m_width != 1280 || round.m_height != 720 ||
			    round.m_refresh != 360 || round.m_sync != 1 || round.m_back_buffers != 1 )
				return false;

			// and it reads as one sentence.
			char text[ 160 ]{ };
			describe_present_path( path, false, text, sizeof( text ) );

			if( std::strcmp( text, "fullscreen 1280x720 at 360 Hz, vsync on, up to 2 frames queued in DXVK" ) != 0 )
				return false;

			return true;
		}

		// parameters is the fullscreen set above, changed step by step.
		bool present_path_changes( D3DPRESENT_PARAMETERS& parameters ) {
			// triple buffering lets DXVK queue its default 3; immediate is vsync off.
			parameters.BackBufferCount      = 2;
			parameters.PresentationInterval = D3DPRESENT_INTERVAL_IMMEDIATE;

			present_path_t path = present_path_of( parameters );
			if( path.m_sync != 0 || dxvk_frame_queue( path ) != 3 )
				return false;

			// a window: no refresh rate, and the game never asks for vsync there;
			// DEFAULT is one refresh, and 0 back buffers mean 1.
			parameters.Windowed                   = TRUE;
			parameters.BackBufferCount            = 0;
			parameters.FullScreen_RefreshRateInHz = 0;
			parameters.PresentationInterval       = D3DPRESENT_INTERVAL_DEFAULT;

			path = present_path_of( parameters );
			if( !path.m_windowed || path.m_refresh != 0 || path.m_sync != 1 || dxvk_frame_queue( path ) != 2 )
				return false;

			// the same window without vsync, in words.
			char text[ 160 ]{ };
			parameters.PresentationInterval = D3DPRESENT_INTERVAL_IMMEDIATE;
			describe_present_path( present_path_of( parameters ), true, text, sizeof( text ) );

			if( std::strcmp( text, "borderless window 1280x720, no vsync asked (a window never asks for it), up to 2 "
			                       "frames queued in DXVK" ) != 0 )
				return false;

			return true;
		}

		bool presented_mode_texts( ) {
			char text[ 160 ]{ };

			// what the layer presented: FIFO for mat_vsync in a window,
			// or why it can't be.
			describe_presented_mode( 2, true, true, text, sizeof( text ) );

			if( std::strcmp( text, "presented in FIFO (mat_vsync in a window, through the client's Vulkan layer)" ) !=
			    0 )
				return false;

			describe_presented_mode( 0, true, false, text, sizeof( text ) );

			if( std::strncmp( text, "presented in IMMEDIATE (mat_vsync can't apply", 45 ) != 0 )
				return false;

			describe_presented_mode( 0, false, true, text, sizeof( text ) );

			if( std::strcmp( text, "presented in IMMEDIATE" ) != 0 )
				return false;

			describe_presented_mode( -1, false, false, text, sizeof( text ) );

			if( std::strncmp( text, "no present seen", 15 ) != 0 )
				return false;

			// nothing seen yet.
			describe_present_path( present_path_t{ }, false, text, sizeof( text ) );

			return std::strncmp( text, "not known yet", 13 ) == 0 && unpack_present_path( 0 ).m_known == false;
		}

		bool test_present_path( ) {
			D3DPRESENT_PARAMETERS parameters{ };

			return present_path_fullscreen( parameters ) && present_path_changes( parameters ) &&
			       presented_mode_texts( );
		}

		bool test_viewport_scale_rects( ) {
			D3DSURFACE_DESC target{ };
			target.Format = D3DFMT_A8R8G8B8;
			target.Width  = 2560;
			target.Height = 1440;
			viewport_scale_t result{ };

			// Portal 2 keeps player one's origin at zero and scales its slot size.
			const D3DVIEWPORT9 player_one{ 0, 0, 640, 720, 0.0f, 1.0f };
			if( !scaled_viewport_rect( player_one, target, 0.5f, result ) || result.m_source.left != 0 ||
			    result.m_source.right != 640 || result.m_destination.left != 0 || result.m_destination.right != 1280 ||
			    result.m_destination.bottom != 1440 )
				return false;

			// player two retains the native half-screen origin instead of moving into
			// a globally scaled coordinate space.
			const D3DVIEWPORT9 player_two{ 1280, 0, 640, 720, 0.0f, 1.0f };
			if( !scaled_viewport_rect( player_two, target, 0.5f, result ) || result.m_source.left != 1280 ||
			    result.m_source.right != 1920 || result.m_destination.left != 1280 ||
			    result.m_destination.right != 2560 )
				return false;

			// full-screen views use the same calculation and still fill the target.
			const D3DVIEWPORT9 full_view{ 0, 0, 1280, 720, 0.0f, 1.0f };
			if( !scaled_viewport_rect( full_view, target, 0.5f, result ) || result.m_destination.right != 2560 ||
			    result.m_destination.bottom != 1440 )
				return false;

			// a non-even scale leaves the lround destination a pixel short of the
			// target edge; it must snap to the exact edge so no stale strip shows.
			const D3DVIEWPORT9 odd_view{ 0, 0, 844, 475, 0.0f, 1.0f };
			if( !scaled_viewport_rect( odd_view, target, 0.33f, result ) || result.m_destination.right != 2560 ||
			    result.m_destination.bottom != 1440 )
				return false;

			// tiny engine borders and rectangles that would leave the render target
			// must never be mistaken for scaled gameplay views, and 100% scales nothing.
			const D3DVIEWPORT9 border{ 0, 0, 1, 1440, 0.0f, 1.0f };
			const D3DVIEWPORT9 outside{ 1920, 0, 640, 720, 0.0f, 1.0f };

			return !scaled_viewport_rect( border, target, 0.5f, result ) &&
			       !scaled_viewport_rect( outside, target, 0.5f, result ) &&
			       !scaled_viewport_rect( full_view, target, 1.0f, result );
		}

		bool test_degenerate_viewport_clamp( ) {
			// ss_force_primary_fullscreen's hidden slot scales to 0x0; D3D9 would keep the previous fullscreen
			// viewport and paint the hidden scene over the screen. The clamp keeps one pixel and leaves real
			// viewports alone.
			const D3DVIEWPORT9 hidden_corner{ 2560, 1440, 0, 0, 0.0f, 1.0f };
			const auto         clamped = clamp_degenerate_viewport( hidden_corner );
			if( clamped.Width != 1 || clamped.Height != 1 || clamped.X != 2560 || clamped.Y != 1440 )
				return false;

			const D3DVIEWPORT9 missing_width{ 2560, 1440, 0, 720, 0.0f, 1.0f };
			if( clamp_degenerate_viewport( missing_width ).Width != 1 )
				return false;

			const D3DVIEWPORT9 missing_height{ 2560, 1440, 640, 0, 0.0f, 1.0f };
			if( clamp_degenerate_viewport( missing_height ).Height != 1 )
				return false;

			const D3DVIEWPORT9 real_split{ 0, 0, 640, 720, 0.0f, 1.0f };
			const auto         unchanged = clamp_degenerate_viewport( real_split );

			return unchanged.Width == 640 && unchanged.Height == 720 && unchanged.X == 0 && unchanged.Y == 0;
		}

		// one OS's recorded CommitSetViewports bytes against the running
		// OS's signature: true when it matches at the start and the patch
		// NOPs exactly the two je at width and height.
		bool viewport_commit_matches( const std::uint8_t* code, std::size_t size, std::size_t width,
		                              std::size_t height ) {
			const marked_signature_t signature = parse_marks( sdk::viewport_commit_skip.text( ) );
			const Address            match     = pattern::find( Address( code ), size, pattern::parse( signature.m_bytes ) );
			if( !match || match.as< const std::uint8_t* >( ) != code )
				return false;

			std::vector< std::uint8_t > expected;
			std::vector< std::uint8_t > patched;

			if( !viewport_commit_patch( read_marks( signature, match ), expected, patched ) ||
			    expected.size( ) != height + 2 || std::memcmp( expected.data( ), code, expected.size( ) ) != 0 )
				return false;

			for( std::size_t i = 0; i < patched.size( ); ++i ) {
				const bool branch = i == width || i == width + 1 || i == height || i == height + 1;
				if( patched[ i ] != ( branch ? x86::nop : code[ i ] ) )
					return false;
			}

			return code[ width ] == x86::je_rel8 && code[ height ] == x86::je_rel8;
		}

		bool test_viewport_commit_signature( ) {
			// shaderapivk.dll at 0x100127b7: cmp [esi+8],0; je; cmp [esi+0xc],0; je;
			// then the device's SetViewport (slot 47).
			constexpr std::uint8_t windows_commit[]{ 0x83, 0x7e, 0x08, 0x00, 0x74, 0x33, 0x83, 0x7e, 0x0c,
			                                         0x00, 0x74, 0x2d, 0xa1, 0xd8, 0xa5, 0x0d, 0x10, 0x8b,
			                                         0x08, 0x8b, 0x91, 0xbc, 0x00, 0x00, 0x00 };

			// shaderapivk.so at 0x37ba7: mov edx,[ebx+8]; test edx,edx; je;
			// mov eax,[ebx+0xc]; test eax,eax; je; then the same call.
			constexpr std::uint8_t linux_commit[]{ 0x8b, 0x53, 0x08, 0x85, 0xd2, 0x74, 0x3e, 0x8b, 0x43, 0x0c, 0x85,
			                                       0xc0, 0x74, 0x37, 0xa1, 0xf8, 0xaf, 0x11, 0x00, 0x83, 0xec, 0x08,
			                                       0x8b, 0x10, 0x53, 0x50, 0xff, 0x92, 0xbc, 0x00, 0x00, 0x00 };

			const bool on_windows = viewport_commit_matches( windows_commit, sizeof( windows_commit ), 4, 10 );
			const bool on_linux   = viewport_commit_matches( linux_commit, sizeof( linux_commit ), 5, 12 );

			// where it wasn't found there is no patch.
			std::vector< std::uint8_t > expected;
			std::vector< std::uint8_t > patched;

			return on_windows != on_linux && !viewport_commit_patch( { }, expected, patched );
		}

		bool test_viewport_scale_gate( ) {
			// the commit patch, the zero-size clamp and the scaled-view path take
			// effect only below 1; at 1 (the default) and within float noise of it
			// the game's viewports pass through untouched.
			return !viewport_scale_active( 1.0f ) && !viewport_scale_active( 0.9995f ) &&
			       !viewport_scale_active( 2.0f ) && viewport_scale_active( 0.99f ) && viewport_scale_active( 0.5f ) &&
			       viewport_scale_active( 1.0f / 640.0f );
		}

		// the render scale's cheat flag is off while the display's part is in, whatever the scale is.
		bool test_access_report( ) {
			sdk::ConVar gamma = fake_variable( "mat_monitorgamma", 2.2f, 0 );
			sdk::ConVar scale = fake_variable( "mat_viewportscale", 1.0f, sdk::FCVAR_CHEAT );

			sdk::ICvar* const engine  = fake_cvar_t::start( );
			fake_cvar_t::m_registered = { &gamma, &scale };

			DisplayAdjustments display;
			const bool         before = states_of( display )[ "cvar_access_display" ] == "unavailable";
			const bool         lifted = display.install( engine ) &&
			                    states_of( display )[ "cvar_access_display" ] == "changed mat_viewportscale=16384";

			display.remove( );
			const bool after = states_of( display )[ "cvar_access_display" ] == "restored" &&
			                   scale.m_nFlags == sdk::FCVAR_CHEAT && scale.GetFloat( ) == 1.0f;

			return before && lifted && after;
		}

		// what a demo says about the shaders DXVK was told to keep, for a start with this DXVK_CONFIG.
		std::string shaders_with( const char* config ) {
			return states_of( shader_request_in( config ) )[ "dxvk_shaders" ];
		}

		// a player's own configuration is told apart from the client's, and nothing else in it is shown.
		bool test_shader_request( ) {
			const bool never_started = states_of( shader_request_t{ } )[ "dxvk_shaders" ] == "unknown track_lifetime=unknown";
			const bool not_set       = shaders_with( "" ) == "failed track_lifetime=unset";
			const bool ours          = shaders_with( "dxvk.trackPipelineLifetime = False" ) == "client_default track_lifetime=off";

			const bool opposite = shaders_with( "dxvk.trackPipelineLifetime = True" ) == "own_config track_lifetime=on";
			const bool same     = shaders_with( "d3d9.shaderModel=3; dxvk.trackPipelineLifetime=\"false\"" ) ==
			                  "own_config track_lifetime=off";
			const bool last = shaders_with( "dxvk.trackPipelineLifetime=True;dxvk.trackPipelineLifetime = Auto" ) ==
			                  "own_config track_lifetime=auto";

			const bool another = shaders_with( "dxvk.hud = secret_sentinel" ) == "own_config track_lifetime=unset";
			const bool longer  = shaders_with( "dxvk.trackPipelineLifetime2 = True" ) == "own_config track_lifetime=unset";
			const bool no_word = shaders_with( "dxvk.trackPipelineLifetime = secret_sentinel" ) ==
			                     "own_config track_lifetime=unclear";
			const bool program = shaders_with( "[other.exe];dxvk.trackPipelineLifetime = True" ) ==
			                     "own_config track_lifetime=unclear";

			return never_started && not_set && ours && opposite && same && last && another && longer && no_word && program;
		}

		constexpr test_t tests[]{
		    { "display cvar access report", test_access_report },
		    { "display shader request", test_shader_request },
		    { "ui render states", test_render_states },
		    { "display gamma curve", test_monitor_gamma_curve },
		    { "display intensity", test_intensity_clamp },
		    { "display mode after reset", test_reset_keeps_display_mode },
		    { "display final pass mode", test_final_pass_display_mode },
		    { "present path", test_present_path },
		    { "display viewport scale", test_viewport_scale_rects },
		    { "display degenerate viewport", test_degenerate_viewport_clamp },
		    { "display commit patch", test_viewport_commit_signature },
		    { "display scale gate", test_viewport_scale_gate },
		};
	}

	const add_tests_t add{ tests };
}
