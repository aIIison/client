#include "fixes.h"

#include "client.h"
#include "console.h"
#include "dialogue_mute.h"
#include "engine_signatures.h"
#include "fixes_signatures.h"
#include "game_profile.h"
#include "os.h"
#include "platform_signatures.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>
#include <system_error>

namespace p2sr {

	Fixes* Fixes::m_instance{ };

	namespace {
		int value( const feature_values_t& values, feature_t which ) noexcept {
			return values[ static_cast< std::size_t >( which ) ];
		}

		// a strict 0 or 1, as p2boost's parse_toggle accepts.
		bool parse_toggle( const sdk::CCommand& command, bool& enabled ) noexcept {
			if( command.ArgC( ) != 2 )
				return false;

			const char* text = command.Arg( 1 );
			if( !text || ( text[ 0 ] != '0' && text[ 0 ] != '1' ) || text[ 1 ] )
				return false;

			enabled = text[ 0 ] == '1';
			return true;
		}
	}

	Fixes::~Fixes( ) {
		remove( );
	}

	bool Fixes::start( Events& events, const host_t& host ) {
		if( m_started )
			return true;
		if( m_instance )
			return false;

		m_events        = &events;
		m_host          = host;
		m_problem_count = 0;
		m_installed     = false;
		m_hooks_removed = false;
		m_instance      = this;

		// the first frame installs on the game thread; the rest are p2boost's
		// LevelInit, LevelShutdown and client-lifecycle callbacks, and the
		// game's client shutdown, which takes every fix out.
		events.add_listener< frame_event_t >( &on_frame, this );
		events.add_listener< client_shutdown_event_t >( &on_client_shutdown, this );
		events.add_listener< map_loaded_event_t >( &on_map_loaded, this );
		events.add_listener< level_end_event_t >( &on_level_end, this );
		events.add_listener< player_spawn_event_t >( &on_player_spawn, this );
		events.add_listener< restart_event_t >( &on_restart, this );
		events.add_listener< level_start_event_t >( &on_level_start, this );
		events.add_listener< cm_timer_start_event_t >( &on_cm_timer_start, this );
		m_started = true;
		return true;
	}

	void Fixes::remove( ) {
		if( !m_started )
			return;

		if( m_events )
			m_events->remove_listeners( this );

		// after the game's shutdown the hooks are already out; never touch a
		// module that may be unloaded by now.
		const game::engine_signatures_t& names = game::portal2_engine_signatures( );
		const bool client_loaded               = names.client_module && os::find_module( names.client_module ) != 0;
		if( m_installed && !m_hooks_removed && client_loaded )
			remove_hooks( );

		if( m_instance == this )
			m_instance = nullptr;
		m_events  = nullptr;
		m_started = false;
	}

	void Fixes::require( bool installed, const char* problem ) noexcept {
		if( installed || m_problem_count >= max_problems )
			return;

		m_problems[ m_problem_count++ ] = problem;
	}

	void Fixes::install_game_thread( ) {
		m_installed = true;
		m_modules.refresh( );

		const game::profile_t* profile = game::active( ) ? game::active( ) : game::detect( m_modules );
		if( !profile || !profile->fixes ) {
			require( false, "performance fixes: the running game wasn't recognized; every fix is off" );
			if( m_host.m_client && m_host.m_installed )
				m_host.m_installed( *m_host.m_client );
			return;
		}

		m_interfaces.connect( m_modules );

		// the performance commands: p2sr_performance is p2boost_enable,
		// p2sr_feature (p2boost_fix for every row) is the client's and
		// p2sr_trace (p2boost_trace) the engine bridge's, so both work
		// without the fixes.
		if( m_commands.connect( m_interfaces.cvar( ) ) ) {
			m_commands.add( "p2sr_performance", "Switch every performance fix on or off: p2sr_performance 0|1.",
			                &PerformanceCommand );
			m_commands.add(
			    "p2sr_loads",
			    "Print the last loads' phases: p2sr_loads [last|mark|clear]; mark starts the next load's clock now.",
			    &LoadsCommand );
			m_commands.add( "p2sr_coop_spawn_test",
			                "Development: treat a split-screen partner as a remote one that follows coop_spawn_fix's "
			                "schedules: p2sr_coop_spawn_test 0|1.",
			                &CoopSpawnTestCommand );
			m_commands.add( "p2sr_angle_decay_test",
			                "Development: run the game's ApplyMouse this many times with the mouse still on a view at "
			                "the pitch clamp, as the angle decay rows have it, and print where the view ends: "
			                "p2sr_angle_decay_test <passes>.",
			                &AngleDecayTestCommand );
			m_commands.add( "p2sr_pacing_test",
			                "Development: Low latency paces every frame start this many milliseconds apart, whatever "
			                "the Presents say; 0 gives the pacing back: p2sr_pacing_test <ms>.",
			                &PacingTestCommand );
			m_commands.add( "p2sr_latency_timings",
			                "Development: collect NVIDIA's own times of each frame (1), stop (0) or print their "
			                "medians: p2sr_latency_timings [0|1].",
			                &LatencyTimingsCommand );
		} else {
			require( false, "performance fixes: the console couldn't be reached; p2sr_performance is missing" );
		}

		install_fixes( );

		// every fix comes out at the game's own client shutdown, while the
		// modules they patch are still loaded (on_client_shutdown).
		require( m_events->available( event_t::client_shutdown ),
		         "performance fixes: the engine bridge has no client_shutdown event; fixes stay in at quit" );

		if( m_host.m_client && m_host.m_installed )
			m_host.m_installed( *m_host.m_client );
	}

	// every fix validates its own signatures and stays off on failure; a
	// failure is listed under p2sr_status issues. the order and the links
	// between fixes are p2boost's Plugin::install_fixes.
	void Fixes::install_fixes( ) {
		// the loading screen's waits are cvars, on every OS.
		require( m_load_screen_delays.install( m_commands, m_interfaces.engine_client( ) ),
		         "load_screen_delays: the loading screen's cvars weren't found" );
		// fps_max during loads is a cvar, on every OS.
		require( m_load_uncap.install( m_commands, m_interfaces.engine_client( ) ),
		         "load_uncap: fps_max wasn't found; loads keep the frame cap" );
		// the cl_fov reset has its own signatures (#210, Linux #232).
		require( m_hold_fov.install( m_modules, held_cvar_t::fov ),
		         "hold_fov: the client's cl_fov reset wasn't found on this build; cl_fov still works, but the game "
		         "puts it back to 90 on every load" );
		require( m_hold_viewmodel_fov.install( m_modules, held_cvar_t::viewmodel_fov ),
		         "hold_viewmodel_fov: the client's cl_viewmodelfov reset wasn't found on this build; cl_viewmodelfov "
		         "still works, but the game puts it back to 50 on every load" );
		// the console's help text.
		require( m_help_text.install( m_modules ),
		         "help text: the engine's or vstdlib's help format wasn't found on this build; descriptions printed "
		         "with it stop after 80 characters" );
		// the coop HUD's two hooks (#335, Linux #347).
		require(
		    m_hide_coop_score.install( m_modules ),
		    "hide_coop_score: the coop score panel's draw test wasn't found on this build; the panel shows in coop" );
		require( m_hide_sar_chat.install( m_modules ), "hide_sar_chat: the chat HUD's SayText2 handler wasn't found on "
		                                               "this build; SAR's sync lines show in chat" );
		// the challenge mode timer panel's draw test (#492, Linux #514).
		require( m_stock_cm_timer.install( m_modules ),
		         game::portal2_fixes_signatures( ).cm_stats_should_draw
		             ? "stock_cm_timer: the challenge mode timer panel's draw test wasn't found on this build; the "
		               "panel shows as the game has it"
		             : "stock_cm_timer: not ported to this OS yet; the game's challenge mode timer panel shows as the "
		               "game has it" );
		// the portal gun's three (#546, Linux #552).
		const game::fixes_signatures_t& ported = game::portal2_fixes_signatures( );
		require( m_viewmodel_sway.install( m_modules ),
		         ported.view_model_lag
		             ? "no_weapon_sway: the view model's lag function wasn't found on this build; the portal gun sways "
		               "as the game has it"
		             : "no_weapon_sway: not ported to this OS yet; the portal gun sways as the game has it" );
		require(
		    m_viewmodel_shadow.install( m_modules, m_interfaces ),
		    ported.shadow_add_to_receiver
		        ? "no_viewmodel_shadow: the shadow manager's AddShadowToReceiver or the model names weren't found on "
		          "this build; the portal gun takes shadows as the game has it"
		        : "no_viewmodel_shadow: not ported to this OS yet; the portal gun takes shadows as the game has it" );
		require( m_viewmodel_restore.install( m_modules ),
		         ported.player_create_view_model
		             ? "fix_viewmodel: the server's CreateViewModel or its globals weren't found on this build; a "
		               "missing portal gun stays missing"
		             : "fix_viewmodel: not ported to this OS yet; a missing portal gun stays missing" );
		// the unfocused game's input wait (#563, Linux #565).
		require( m_no_focus_sleep.install( m_modules ),
		         ported.sleep_until_input_slot
		             ? "no_focus_sleep: the input system or its SleepUntilInput slot wasn't found on this build; an "
		               "unfocused game still slows down"
		             : "no_focus_sleep: not ported to this OS yet; an unfocused game still slows down" );
		// the mouse's raw input on a thread of its own (#1162, Linux #1165).
		require( m_raw_mouse.install( m_modules, m_interfaces.cvar( ) ),
		         game::portal2_platform_signatures( ).raw_mouse_accumulators_code
		             ? "raw_mouse_thread: the input system's mouse code wasn't found on this build; the game reads the "
		               "mouse itself"
		             : "raw_mouse_thread: not ported to this OS yet; the game reads the mouse itself" );
		// Linux: the viewsnaps' count divider has a read of its own;
		// the client says so when it isn't there (fixes_installed).
		if( !m_raw_mouse.installed( ) )
			m_raw_mouse.install_mouse_delta( m_modules, m_interfaces.engine_client( ) );
		// the view's drift while the mouse is still (#1285, Linux #1289).
		require( m_angle_decay.install( m_modules, m_interfaces.entity_list( ) ),
		         "no_small_angle_decay: the client's ApplyMouse wasn't found on this build; the view drifts as the "
		         "game has it" );
		require(
		    m_angle_decay.minor_available( ),
		    ported.apply_mouse_acos
		        ? "no_minor_angle_decay: the client's ApplyMouse or its arc cosine call wasn't found on this build; "
		          "the view drifts as the game has it"
		        : "no_minor_angle_decay: not applicable here: this OS's game computes the pitch in float already" );
		// the voice lines' mix groups at the mixer.
		m_dialogue_mute.set_groups( dialogue_mute::mixgroups, dialogue_mute::mixgroup_count );
		require( m_dialogue_mute.install( m_modules.m_engine, game::portal2_engine_signatures( ) ),
		         game::portal2_engine_signatures( ).sound_mix_channels
		             ? "dialogue_mute: the mixer's channel paint, its duck update or its mix group lookup wasn't found "
		               "on this build; voice lines play as the game has them"
		             : "dialogue_mute: not ported to this OS yet; voice lines play as the game has them" );
		// the frame time floor above 1000 fps (#579, Linux #581).
		require( m_frametime_uncap.install( m_modules ),
		         ported.frametime_floor
		             ? "frametime_uncap: Host_AccumulateTime's frame time floor wasn't found on this build; above 1000 "
		               "fps game time runs ahead of real time"
		             : "frametime_uncap: not ported to this OS yet; above 1000 fps game time runs ahead of real time" );
		// workshop maps don't download (#193, #382, Linux #364). p2sr_status
		// names the mode that installed.
		require( m_ugc_download_guard.install( m_modules ),
		         "ugc_download_guard: neither the game's workshop update nor its download-finished handler was found "
		         "on this build; workshop maps download and a big one can stop the game" );
		// SourceAutoRecord's server fixes (#547, Linux #556): the server's
		// PVS test, the engine's Steam deny handlers and the server's entity
		// removal.
		const bool server_ported = ported.network_property_in_pvs != nullptr;
		require( m_heavy_entities.install( m_modules ),
		         server_ported ? "send_heavy_entities: the server's PVS test wasn't found on this build; heavy "
		                         "entities are sent as the game has it"
		                       : "send_heavy_entities: not ported to this OS yet" );
		require( m_steam_logon.install( m_modules ),
		         server_ported ? "keep_steam_logon: the engine's Steam deny handlers weren't found on this build; a "
		                         "failed Steam logon check drops the player as the game has it"
		                       : "keep_steam_logon: not ported to this OS yet" );
		const bool serials = m_entity_serials.install( m_modules, m_commands );
		require( serials, server_ported ? "prevent_ehm: the server's entity removal wasn't found on this build; entity "
		                                  "serials count as the game has them"
		                                : "prevent_ehm: not ported to this OS yet" );
		require( serials, server_ported ? "custom_ehm: the server's entity removal wasn't found on this build"
		                                : "custom_ehm: not ported to this OS yet" );
		// the coop partner's respawn and drop (#624, Linux #630).
		require( m_coop_spawn.install( m_modules, m_interfaces, m_commands ),
		         ported.portal_player_constructor
		             ? "coop_spawn_fix: the server's player, the engine's client state or the client's prediction "
		               "wasn't found on this build; coop plays as stock"
		             : "coop_spawn_fix: not ported to this OS yet; coop plays as stock" );
		// the split-screen layout.
		require( m_splitscreen_fullscreen.install( m_modules, m_commands ),
		         "ss_fullscreen_active: the client's split-screen layout wasn't found on this build; split screen "
		         "shows both robots" );
		// the crosshair's sizes.
		require( m_crosshair_scale.install( m_modules, m_interfaces ),
		         "crosshair_pixels: the crosshair panel's sizes weren't found on this build; the crosshair keeps its "
		         "stock size" );
		// the stock dots under a custom crosshair.
		require( m_stock_dots.install( m_modules ), "custom_crosshair: the stock crosshair's dots weren't found on "
		                                            "this build; they show under a custom crosshair" );

		m_device = find_dxvk_device( m_modules );

		// a fix without a signature on this OS isn't a mismatch: it isn't
		// ported here (docs/re/fixes.md, "Linux"), and p2sr_status says so.
		const game::fixes_signatures_t& names = game::portal2_fixes_signatures( );
		const auto why = []( const char* signature, const char* mismatch, const char* not_ported ) {
			return signature ? mismatch : not_ported;
		};
		require( m_frame_limiter.install( m_modules ),
		         why( names.frame_host_call, "frame_limiter: frame-limiter signature mismatch",
		              "frame_limiter: not ported to this OS yet" ) );
		// the precise wait and Low latency's pacing time the next frame from
		// the frame's start in CEngine and tier0's clock.
		require(
		    !m_frame_limiter.installed( ) || m_frame_limiter.wait_available( ),
		    names.frame_ready_call
		        ? "frame_limiter: the fps_max check or tier0's Plat_FloatTime wasn't found on this build; the engine's "
		          "own wait holds the cap"
		        : "frame_limiter: the precise wait isn't ported to this OS yet; the engine's own wait holds the cap" );
		require( m_frame_limiter.wait_available( ),
		         names.frame_ready_call
		             ? "low_latency: needs the frame limiter's wait, which isn't available on this build"
		             : "low_latency: not ported to this OS yet" );
		require( m_shadow_cache.install( m_modules, m_interfaces, m_host.m_metrics ),
		         why( names.shadow_manager, "shadow_cache: projected-shadow signature mismatch",
		              "shadow_cache: not ported to this OS yet" ) );
		require( m_flashlight_buckets.install( m_modules ),
		         why( names.flashlight_bucket_flush, "flashlight_flush: flashlight-bucket signature mismatch",
		              "flashlight_flush: not ported to this OS yet" ) );
		require( m_xinput_throttle.install( m_modules ),
		         why( names.xinput_get_state_call, "xinput_throttle: inputsystem XInput signature mismatch",
		              "xinput_throttle: not applicable here: this OS has no XInput" ) );
		require( m_occlusion_skip.install( m_modules ),
		         why( names.world_occluder_count, "occlusion_skip: occlusion-pass signature mismatch",
		              "occlusion_skip: not ported to this OS yet (docs/re/fixes.md)" ) );
		require( m_vgui_screen_shadow_skip.install( m_modules ),
		         why( names.current_view_id_store, "vgui_shadow_skip: vgui-screen shadow-skip signature mismatch",
		              "vgui_shadow_skip: not ported to this OS yet (docs/re/fixes.md)" ) );
		// depth reuse needs shadow_cache to tell it whose view each depth map
		// renders for; without it every view would count as the same viewer,
		// which is wrong in split screen. So it only installs with the cache.
		if( names.globals_frame && !m_shadow_cache.installed( ) )
			require( false, "shadow_depth_reuse: needs shadow_cache (it tells reuse whose view a depth map is for), "
			                "which isn't installed" );
		else
			require( m_shadow_depth_reuse.install( m_modules, m_interfaces ),
			         why( names.globals_frame, "shadow_depth_reuse: optional shadow-depth reuse unavailable",
			              "shadow_depth_reuse: not ported to this OS yet" ) );
		// before queued frames, whose detour changes the bytes ForceSingleThreaded is found by.
		require( m_material_cache_flush.install( m_modules, m_interfaces ),
		         names.materials_cache_used_slot
		             ? "material_cache_flush: CacheUsedMaterials or ForceSingleThreaded wasn't found on this build; a "
		               "material released in the frame it runs can crash the render thread"
		             : "material_cache_flush: not ported to this OS yet" );
		require( m_queued_frames.install( m_modules, m_interfaces ),
		         why( names.materials_end_frame, "frame_queue_depth: optional frame-queue ring unavailable",
		              "frame_queue_depth: not ported to this OS yet" ) );

		// the partner view and the depth reuse's Reset wait for the display
		// adjustments, which usually attach a few frames from now
		// (attach_display).
		if( m_display.fixes_installed( ) ) {
			const char* problem = hand_over_display( );
			require( !problem, problem );
		}

		// multicore needs only the cvar and the engine's command path.
		m_queue_mode = m_commands.find_variable( "mat_queue_mode" );
		require( m_queue_mode && m_interfaces.engine_client( ),
		         "multicore: mat_queue_mode or the engine client wasn't found" );

		// depth reuse needs to know whose view each depth map renders for.
		if( m_shadow_depth_reuse.installed( ) && m_shadow_cache.installed( ) )
			m_shadow_cache.set_view_listener(
			    []( void* context, const sdk::CViewSetup* view ) {
				    static_cast< ShadowDepthReuse* >( context )->begin_view( view );
			    },
			    &m_shadow_depth_reuse );
	}

	// p2boost's Plugin hands the partner view and the depth reuse its
	// DisplayAdjustments at install. returns why partner_view_fps stays off,
	// or null when it installed.
	const char* Fixes::hand_over_display( ) {
		DisplayHooks* display = m_display.display( );
		// the first frame can come before the device does.
		if( !m_device )
			m_device = find_dxvk_device( m_modules );

		// picture reuse is the whole of partner_view_fps; a RenderView hook
		// that can never cap anything is taken back out, so it costs nothing.
		m_partner_view.install( m_modules, m_interfaces, m_commands, m_device, display );
		if( m_partner_view.available( ) && !m_partner_view.reuse_available( ) )
			m_partner_view.remove( );

		// a device Reset leaves every depth texture's contents undefined.
		if( display && m_shadow_depth_reuse.installed( ) )
			m_shadow_depth_reuse.attach_display( *display );

		if( m_partner_view.reuse_available( ) )
			return nullptr;
		if( !game::portal2_fixes_signatures( ).split_view_player )
			return "partner_view_fps: not ported to this OS yet";
		return display ? "partner_view_fps: optional partner-view hooks unavailable"
		               : "partner_view_fps: needs the display adjustments, which didn't attach (see their own line)";
	}

	void Fixes::attach_display( DisplayHooks* display ) {
		if( !m_display.display_known( display ) )
			return;

		const char* problem = hand_over_display( );
		if( m_host.m_client && m_host.m_display_handed )
			m_host.m_display_handed( *m_host.m_client, problem );
	}

	void Fixes::release_display( ) {
		m_shadow_depth_reuse.detach_display( );
		m_partner_view.remove( );
		m_display.reset( );
	}

	// the order is p2boost's Plugin::Unload: the forced queue mode first,
	// then every callback between fixes, then the fixes, then the console.
	void Fixes::remove_hooks( ) {
		m_hooks_removed = true;

		restore_render_threading( );
		m_load_screen_delays.remove( );
		m_load_uncap.remove( );
		m_hold_fov.remove( );
		m_hold_viewmodel_fov.remove( );
		m_help_text.remove( );
		m_hide_coop_score.remove( );
		m_hide_sar_chat.remove( );
		m_stock_cm_timer.remove( );
		m_viewmodel_sway.remove( );
		m_viewmodel_shadow.remove( );
		m_viewmodel_restore.remove( );
		m_no_focus_sleep.remove( );
		m_raw_mouse.remove( );
		m_angle_decay.remove( );
		m_dialogue_mute.remove( );
		m_frametime_uncap.remove( );
		m_ugc_download_guard.remove( );
		m_heavy_entities.remove( );
		m_steam_logon.remove( );
		m_entity_serials.remove( );
		m_coop_spawn.remove( );
		m_splitscreen_fullscreen.release( m_interfaces.engine_client( ) );
		m_splitscreen_fullscreen.remove( );
		m_crosshair_scale.remove( );
		m_stock_dots.remove( );
		m_shadow_cache.set_view_listener( nullptr, nullptr );
		release_display( );
		m_shadow_cache.remove( );
		m_flashlight_buckets.remove( );
		m_xinput_throttle.remove( );
		m_occlusion_skip.remove( );
		m_material_cache_flush.remove( );
		m_queued_frames.remove( );
		m_vgui_screen_shadow_skip.remove( );
		m_shadow_depth_reuse.remove( );
		m_frame_limiter.remove( );
		m_commands.disconnect( );
		m_interfaces.disconnect( );
		m_device          = nullptr;
		m_queue_mode      = nullptr;
		m_last_queue_mode = -1;
		m_multicore       = false;
	}

	bool Fixes::available( feature_t which ) const noexcept {
		// a fix whose hooks could not be installed on this build stays off.
		switch( which ) {
		case feature_t::frame_limiter:
			return m_frame_limiter.installed( );
		case feature_t::low_latency:
			return m_frame_limiter.wait_available( );
		case feature_t::shadow_cache:
			return m_shadow_cache.installed( );
		case feature_t::multicore:
			return m_queue_mode && m_interfaces.engine_client( );
		case feature_t::flashlight_flush:
			return m_flashlight_buckets.installed( );
		case feature_t::xinput_throttle:
			return m_xinput_throttle.installed( );
		case feature_t::occlusion_skip:
			return m_occlusion_skip.installed( );
		case feature_t::vgui_shadow_skip:
			return m_vgui_screen_shadow_skip.installed( );
		case feature_t::shadow_depth_reuse:
		case feature_t::shadow_depth_fps:
			return m_shadow_depth_reuse.installed( );
		case feature_t::partner_view_fps:
			return m_partner_view.reuse_available( );
		case feature_t::frame_queue_depth:
			return m_queued_frames.installed( );
		case feature_t::load_screen_delays:
			return m_load_screen_delays.installed( );
		case feature_t::load_uncap:
			return m_load_uncap.installed( );
		case feature_t::hold_fov:
			return m_hold_fov.installed( );
		case feature_t::hold_viewmodel_fov:
			return m_hold_viewmodel_fov.installed( );
		case feature_t::hide_coop_score:
			return m_hide_coop_score.installed( );
		case feature_t::hide_sar_chat:
			return m_hide_sar_chat.installed( );
		case feature_t::stock_cm_timer:
			return m_stock_cm_timer.installed( );
		case feature_t::ugc_download_guard:
			return m_ugc_download_guard.installed( );
		case feature_t::no_weapon_sway:
			return m_viewmodel_sway.installed( );
		case feature_t::no_viewmodel_shadow:
			return m_viewmodel_shadow.installed( );
		case feature_t::fix_viewmodel:
			return m_viewmodel_restore.installed( );
		case feature_t::send_heavy_entities:
			return m_heavy_entities.installed( );
		case feature_t::keep_steam_logon:
			return m_steam_logon.installed( );
		case feature_t::prevent_ehm:
		case feature_t::custom_ehm:
			return m_entity_serials.installed( );
		case feature_t::no_focus_sleep:
			return m_no_focus_sleep.installed( );
		case feature_t::raw_mouse_thread:
			return m_raw_mouse.installed( );
		case feature_t::no_minor_angle_decay:
			return m_angle_decay.minor_available( );
		case feature_t::no_small_angle_decay:
			return m_angle_decay.installed( );
		case feature_t::dialogue_mute:
			return m_dialogue_mute.installed( );
		case feature_t::frametime_uncap:
			return m_frametime_uncap.installed( );
		case feature_t::coop_spawn_fix:
			return m_coop_spawn.installed( );
		case feature_t::ss_fullscreen_active:
			return m_splitscreen_fullscreen.installed( );
		case feature_t::crosshair_pixels:
			return m_crosshair_scale.installed( );
		default:
			return false;
		}
	}

	void Fixes::apply( const feature_values_t& values ) noexcept {
		// a row's value is 0 here whenever it is off, unavailable, or switched
		// off by p2sr_performance 0, p2boost's global A/B switch.
		const auto on = [ &values ]( feature_t which ) { return value( values, which ) != 0; };

		m_frame_limiter.set_enabled( on( feature_t::frame_limiter ) );
		m_frame_limiter.set_low_latency( on( feature_t::low_latency ) && m_frame_limiter.wait_available( ) );
		m_shadow_cache.set_enabled( on( feature_t::shadow_cache ) );
		if( m_partner_view.reuse_available( ) )
			m_partner_view.set_max_fps( value( values, feature_t::partner_view_fps ) );
		m_multicore = on( feature_t::multicore );
		if( m_multicore )
			enforce_render_threading( );
		else
			restore_render_threading( );
		m_flashlight_buckets.set_enabled( on( feature_t::flashlight_flush ) );
		m_xinput_throttle.set_enabled( on( feature_t::xinput_throttle ) );
		m_occlusion_skip.set_enabled( on( feature_t::occlusion_skip ) );
		m_vgui_screen_shadow_skip.set_enabled( on( feature_t::vgui_shadow_skip ) );
		m_shadow_depth_reuse.set_enabled( on( feature_t::shadow_depth_reuse ) );
		m_shadow_depth_reuse.set_max_fps(
		    on( feature_t::shadow_depth_reuse ) ? value( values, feature_t::shadow_depth_fps ) : 0 );
		m_queued_frames.set_depth( on( feature_t::frame_queue_depth ) ? value( values, feature_t::frame_queue_depth )
		                                                              : 1 );
		m_shadow_cache.set_stable_depth_order( on( feature_t::shadow_depth_reuse ) &&
		                                       m_shadow_depth_reuse.installed( ) );
		m_load_screen_delays.set_enabled( on( feature_t::load_screen_delays ) );
		m_load_uncap.set_enabled( on( feature_t::load_uncap ) );
		m_hold_fov.set_enabled( on( feature_t::hold_fov ) );
		m_hold_viewmodel_fov.set_enabled( on( feature_t::hold_viewmodel_fov ) );
		m_hide_coop_score.set_enabled( on( feature_t::hide_coop_score ) );
		m_hide_sar_chat.set_enabled( on( feature_t::hide_sar_chat ) );
		m_stock_cm_timer.set_enabled( on( feature_t::stock_cm_timer ) );
		m_ugc_download_guard.set_enabled( on( feature_t::ugc_download_guard ) );
		m_viewmodel_sway.set_enabled( on( feature_t::no_weapon_sway ) );
		m_viewmodel_restore.set_enabled( on( feature_t::fix_viewmodel ) );
		m_no_focus_sleep.set_enabled( on( feature_t::no_focus_sleep ) );
		m_raw_mouse.set_enabled( on( feature_t::raw_mouse_thread ) );
		m_angle_decay.set_minor_enabled( on( feature_t::no_minor_angle_decay ) );
		m_angle_decay.set_small_enabled( on( feature_t::no_small_angle_decay ) );
		const bool dialogue_muted = m_dialogue_mute.enabled( );
		m_dialogue_mute.set_enabled( on( feature_t::dialogue_mute ) );
		if( m_dialogue_mute.enabled( ) != dialogue_muted )
			console_detail( "[p2sr] dialogue_mute %s, %llu channel paints silenced so far\n",
			                m_dialogue_mute.enabled( ) ? "on" : "off",
			                static_cast< unsigned long long >( m_dialogue_mute.silenced_count( ) ) );
		m_frametime_uncap.set_enabled( on( feature_t::frametime_uncap ) );
		// shadows already on the portal gun come off at the next rebuild,
		// which the cache would skip while nothing else changed.
		const bool shadow_was = m_viewmodel_shadow.enabled( );
		m_viewmodel_shadow.set_enabled( on( feature_t::no_viewmodel_shadow ) );
		if( m_viewmodel_shadow.enabled( ) != shadow_was )
			m_shadow_cache.invalidate_all( );
		m_heavy_entities.set_enabled( on( feature_t::send_heavy_entities ) );
		m_steam_logon.set_enabled( on( feature_t::keep_steam_logon ) );
		m_entity_serials.set_prevent( on( feature_t::prevent_ehm ) );
		// custom_ehm is practice_only: run mode gives it 0, which drops
		// every request.
		m_entity_serials.set_custom( on( feature_t::custom_ehm ) );
		m_coop_spawn.set_enabled( on( feature_t::coop_spawn_fix ) );
		// a split-screen game shows the change at once: the layout runs again.
		const bool fullscreen_was = m_splitscreen_fullscreen.enabled( );
		m_splitscreen_fullscreen.set_enabled( on( feature_t::ss_fullscreen_active ) );
		if( m_splitscreen_fullscreen.installed( ) && m_splitscreen_fullscreen.enabled( ) != fullscreen_was ) {
			if( sdk::IVEngineClient* engine_client = m_interfaces.engine_client( ) )
				engine_client->ExecuteClientCmd( SplitscreenFullscreen::relayout_command );
		}
		m_crosshair_scale.set_pixels( value( values, feature_t::crosshair_pixels ) );
	}

	void Fixes::stock_crosshair( bool hide_dots, bool hide_brackets, int reference_height ) {
		m_stock_dots.set_hidden( hide_dots );
		m_crosshair_scale.set_hide_brackets( hide_brackets );
		m_crosshair_scale.set_reference_height( reference_height );
	}

	// caches whose contents a new map, or a display transition (DXVK can
	// recreate swapchain-backed resources), can leave stale.
	void Fixes::invalidate_render_caches( ) noexcept {
		m_shadow_cache.invalidate_all( );
		m_shadow_depth_reuse.invalidate( );
		m_partner_view.invalidate( );
	}

	// the video options' "Multicore rendering: Disabled" saves mat_queue_mode
	// 0, and Portal Stories: Mel's maps force 0 through a logic_auto entity on
	// every spawn, which runs after LevelInit. forcing 2 moves draw submission
	// onto the render worker. the command is executed through the engine's own
	// client-command path so the change callback always runs; the per-frame
	// check re-asserts the mode after any map or device reset overrides it.
	void Fixes::enforce_render_threading( ) noexcept {
		if( !m_multicore || m_hold_render_threading || !m_queue_mode || m_queue_mode->value_integer( ) >= 2 )
			return;

		if( sdk::IVEngineClient* engine_client = m_interfaces.engine_client( ) ) {
			const int before = m_queue_mode->value_integer( );
			// remember the game's own setting once so disabling restores it.
			if( !m_queue_mode_forced ) {
				m_original_queue_mode = before;
				m_queue_mode_forced   = true;
			}
			engine_client->ExecuteClientCmd( "mat_queue_mode 2" );
			const int after = m_queue_mode->value_integer( );
			if( after != 2 )
				console_print( "[p2sr] mat_queue_mode %d -> 2 failed\n", before );
			else if( before != 2 && before != m_last_queue_mode )
				console_detail( "[p2sr] mat_queue_mode %d -> 2 (multicore rendering enabled)\n", before );
			m_last_queue_mode = after;
		}
	}

	// hand mat_queue_mode back to the value the game had before forcing.
	void Fixes::restore_render_threading( ) noexcept {
		if( !m_queue_mode_forced )
			return;

		if( sdk::IVEngineClient* engine_client = m_interfaces.engine_client( ) ) {
			char command[ 32 ];
			std::snprintf( command, sizeof( command ), "mat_queue_mode %d", m_original_queue_mode );
			engine_client->ExecuteClientCmd( command );
			m_queue_mode_forced = false;
			m_last_queue_mode   = -1;
			console_detail( "[p2sr] mat_queue_mode restored to %d\n", m_original_queue_mode );
		}
	}

	void Fixes::describe( feature_t which, char* out, std::size_t size ) const {
		if( !out || !size )
			return;

		out[ 0 ] = '\0';
		switch( which ) {
		case feature_t::shadow_cache:
			std::snprintf( out, size, "%u hits", m_shadow_cache.hit_count( ) );
			break;
		case feature_t::frame_limiter:
			if( m_frame_limiter.wait_available( ) )
				std::snprintf( out, size, "precise wait, %llu frames held, spin margin %.0f us",
				               static_cast< unsigned long long >( m_frame_limiter.waits( ) ),
				               m_frame_limiter.margin_us( ) );
			break;
		case feature_t::low_latency:
			// the vendor's path through the client's Vulkan layer,
			// which runs with the row on or off, or the client's
			// pacing and why no vendor's.
			if( !m_frame_limiter.low_latency( ) && m_frame_limiter.latency_path( ) == latency_path_t::client )
				break;
			if( const latency_path_t path = m_frame_limiter.latency_path( ); path != latency_path_t::client ) {
				const VulkanLayer& layer = vulkan_layer( );
				std::snprintf( out, size, "%s%s, %llu driver waits, %llu timed out; priority %s",
				               latency_path_name( path ), layer.boosting( ) ? " + boost" : "",
				               static_cast< unsigned long long >( layer.sleeps( ) ),
				               static_cast< unsigned long long >( layer.timeouts( ) ),
				               m_frame_limiter.priority_raised( ) ? "raised" : "unchanged" );
			} else {
				const VulkanLayer& layer = vulkan_layer( );
				const char* why = layer.path( ) != latency_path_t::client ? "p2sr_pacing_test" : layer.problem( );
				std::snprintf(
				    out, size,
				    "client pacing, interval %.3f ms, %llu frames paced; priority %s; no Reflex or Anti-Lag 2: %s",
				    m_frame_limiter.pace_interval_ms( ), static_cast< unsigned long long >( m_frame_limiter.paced( ) ),
				    m_frame_limiter.priority_raised( ) ? "raised" : "unchanged", why );
			}
			break;
		case feature_t::multicore:
			if( m_queue_mode )
				std::snprintf( out, size, "mat_queue_mode %d", m_queue_mode->value_integer( ) );
			break;
		case feature_t::xinput_throttle:
			std::snprintf( out, size, "%llu probes skipped",
			               static_cast< unsigned long long >( m_xinput_throttle.skipped_count( ) ) );
			break;
		case feature_t::no_focus_sleep:
			std::snprintf( out, size, "%llu waits skipped",
			               static_cast< unsigned long long >( m_no_focus_sleep.skipped_count( ) ) );
			break;
		case feature_t::raw_mouse_thread: {
			const os::RawInputThread& thread = m_raw_mouse.thread( );
			if( !m_raw_mouse.running( ) && thread.problem( ) ) {
				std::snprintf( out, size, "off: %s", thread.problem( ) );
				break;
			}
			std::snprintf(
			    out, size, "%llu reports in %llu batches, %llu reads, legacy %s, game had 0x%x%s, %llu reclaims",
			    static_cast< unsigned long long >( thread.reports( ) ),
			    static_cast< unsigned long long >( thread.batches( ) ),
			    static_cast< unsigned long long >( m_raw_mouse.reads( ) ), thread.legacy_off( ) ? "off" : "on",
			    static_cast< unsigned >( thread.game_flags( ) ), thread.game_registered( ) ? "" : " (none)",
			    static_cast< unsigned long long >( thread.reclaims( ) ) );
			break;
		}
		case feature_t::occlusion_skip:
			std::snprintf( out, size, "%llu passes skipped",
			               static_cast< unsigned long long >( m_occlusion_skip.skipped_count( ) ) );
			break;
		case feature_t::vgui_shadow_skip:
			std::snprintf( out, size, "%llu draws skipped, %s",
			               static_cast< unsigned long long >( m_vgui_screen_shadow_skip.skipped_count( ) ),
			               m_vgui_screen_shadow_skip.map_allowed( ) ? "acting on this map"
			                                                        : "idle: acts only in the co-op hub" );
			break;
		case feature_t::shadow_depth_reuse:
		case feature_t::shadow_depth_fps:
			std::snprintf( out, size, "%llu rendered, %llu reused",
			               static_cast< unsigned long long >( m_shadow_depth_reuse.rendered_count( ) ),
			               static_cast< unsigned long long >( m_shadow_depth_reuse.reused_count( ) ) );
			break;
		case feature_t::partner_view_fps:
			std::snprintf( out, size, "%llu rendered, %llu reused",
			               static_cast< unsigned long long >( m_partner_view.rendered_count( ) ),
			               static_cast< unsigned long long >( m_partner_view.reused_count( ) ) );
			break;
		case feature_t::load_uncap:
			std::snprintf( out, size, "%u loads uncapped%s", m_load_uncap.lift_count( ),
			               m_load_uncap.lifted( ) ? ", lifted now" : "" );
			break;
		case feature_t::frame_queue_depth:
			std::snprintf( out, size, "%llu ring frames, %llu drains",
			               static_cast< unsigned long long >( m_queued_frames.ring_frames( ) ),
			               static_cast< unsigned long long >( m_queued_frames.drained_count( ) ) );
			break;
		case feature_t::ugc_download_guard:
			ugc_guard_status( m_ugc_download_guard.mode( ), m_ugc_download_guard.dropped_count( ), out, size );
			break;
		case feature_t::send_heavy_entities:
			std::snprintf( out, size, "%s, %llu sent without a PVS test",
			               m_heavy_entities.active( ) ? "hosting coop" : "not hosting coop",
			               static_cast< unsigned long long >( m_heavy_entities.sent_count( ) ) );
			break;
		case feature_t::keep_steam_logon:
			std::snprintf( out, size, "%u Steam denies ignored", m_steam_logon.kept_count( ) );
			break;
		case feature_t::prevent_ehm:
			std::snprintf( out, size, "%u serials kept off %d", m_entity_serials.prevented_count( ), ehm_serial );
			break;
		case feature_t::custom_ehm:
			std::snprintf( out, size, "%u serials set", m_entity_serials.custom_count( ) );
			break;
		case feature_t::coop_spawn_fix:
			m_coop_spawn.describe( out, size );
			break;
		default:
			break;
		}
	}

	// p2sr_performance, p2boost_enable's global A/B switch: 0 switches every
	// performance row off and remembers the values, 1 brings them back (or the
	// defaults). the rows themselves change, so the run-status badge follows.
	void Fixes::set_performance( bool on ) {
		Client& client = *m_host.m_client;
		if( !on && !m_performance_off ) {
			for( std::size_t index = 0; index < feature_count; ++index )
				m_performance_saved[ index ] = client.feature( static_cast< feature_t >( index ) );
			m_performance_off = true;
		}

		feature_values_t values{ };
		if( on )
			values = m_performance_off ? m_performance_saved : default_features( );
		if( m_host.m_set_performance )
			m_host.m_set_performance( client, values );
		if( on )
			m_performance_off = false;
	}

	void Fixes::performance_command( const sdk::CCommand& command ) {
		Client& client = *m_host.m_client;
		if( command.ArgC( ) == 1 ) {
			bool any{ };
			for( std::size_t index = 0; index < feature_count; ++index )
				any = any || ( performance_row( index ) && client.feature_active( static_cast< feature_t >( index ) ) &&
				               client.feature( static_cast< feature_t >( index ) ) >
				                   settings::row_minimum( static_cast< feature_t >( index ) ) );
			console_print( "[p2sr] performance fixes %s (p2sr_performance 0|1)\n", any ? "on" : "off" );
			return;
		}

		bool on{ };
		if( !parse_toggle( command, on ) ) {
			console_print( "[p2sr] usage: p2sr_performance 0|1\n" );
			return;
		}

		set_performance( on );
		console_print( "[p2sr] performance fixes %s; run status %s\n", on ? "on" : "off",
		               run_status_name( client.run_status( ) ) );
	}

	// p2boost's first Load: everything installs on the game thread. every
	// frame after it is p2boost's GameFrame.
	void Fixes::on_frame( void* context, const frame_event_t& event ) {
		auto* fixes = static_cast< Fixes* >( context );
		if( fixes->m_hooks_removed )
			return;
		if( !fixes->m_installed ) {
			fixes->install_game_thread( );
			return;
		}
		fixes->m_state = event.m_state;
		fixes->m_heavy_entities.set_role( event.m_state->m_coop_role );
		fixes->m_coop_spawn.frame( *event.m_state, event.m_frame_time );
		fixes->m_splitscreen_fullscreen.frame( fixes->m_interfaces.engine_client( ) );
		fixes->m_load_trace.frame( event.m_state->m_tick, event.m_state->m_loading );

		// a load runs from the plaque going up (the load hooks) until the
		// player is in the level or back at the menu.
		const LoadHooks* hooks   = fixes->m_host.m_load_hooks;
		const bool       loading = event.m_state->m_loading || ( hooks && hooks->loading( ) );
		fixes->m_load_uncap.frame( loading, event.m_state->m_demo_playback );
		fixes->m_frametime_uncap.frame( loading );

		// a savestate waits for the engine's threads: the fix that lets frames
		// queue hands back what it keeps of them.
		if( fixes->m_hold_render_threading )
			fixes->m_queued_frames.prepare_savestate( );

		// Mel's logic_auto re-forces mat_queue_mode 0 after map spawn;
		// re-assert multicore every frame so the override never sticks.
		fixes->enforce_render_threading( );

		// p2boost ends the shadow cache's client-update generation whenever
		// the server allocates or frees an edict and whenever a client joins,
		// activates or leaves (OnEdictAllocated, OnEdictFreed, ClientActive,
		// ClientPutInServer, ClientDisconnect, ClientFullyConnect): a light
		// bound to a target entity walks that entity's live children, so its
		// cached receiver list must not outlive a change of the entity set.
		// the client has no edict callbacks; ending the generation once per
		// frame, before anything renders, is a superset of them at frame
		// granularity. only target-entity lights are generation-scoped (leaf-
		// projected lights survive invalidate( )), the cache itself stores
		// copied bytes and no renderable pointers, DestroyShadow and
		// ChangeInstance still clear it at once, and the cache's own
		// FrameStageNotify hook still ends the generation around every network
		// update, which is when client entities appear and disappear. the cost
		// is that a target-entity light rebuilds every frame instead of every
		// update.
		if( fixes->m_shadow_cache.enabled( ) )
			fixes->m_shadow_cache.invalidate( );
	}

	// p2boost's LevelInit and ServerActivate: a new map owns new receivers,
	// textures and panels.
	void Fixes::on_map_loaded( void* context, const map_loaded_event_t& event ) {
		auto* fixes = static_cast< Fixes* >( context );
		if( !fixes->m_installed || fixes->m_hooks_removed )
			return;

		fixes->m_load_trace.map_loaded( load_clock_ms( ), event.m_map, fixes->m_state ? fixes->m_state->m_tick : 0 );
		fixes->m_raw_mouse.map_loaded( );

		fixes->invalidate_render_caches( );
		fixes->enforce_render_threading( );
		fixes->m_vgui_screen_shadow_skip.set_map( event.m_map );
	}

	// p2boost's LevelShutdown: release map-owned state before Source begins
	// destroying its resources.
	void Fixes::on_level_end( void* context, const level_end_event_t& event ) {
		auto* fixes = static_cast< Fixes* >( context );
		if( !fixes->m_installed || fixes->m_hooks_removed )
			return;

		fixes->m_load_trace.level_end( load_clock_ms( ), event.m_tick );
		fixes->m_coop_spawn.level_end( );

		fixes->m_shadow_cache.invalidate_all( );
	}

	// p2boost's ClientPutInServer: a joining player introduces a new
	// renderable hierarchy.
	void Fixes::on_player_spawn( void* context, const player_spawn_event_t& ) {
		auto* fixes = static_cast< Fixes* >( context );
		if( fixes->m_installed && !fixes->m_hooks_removed )
			fixes->m_shadow_cache.invalidate( );
	}

	// a restart respawns the entity set.
	void Fixes::on_restart( void* context, const restart_event_t& ) {
		auto* fixes = static_cast< Fixes* >( context );
		if( fixes->m_installed && !fixes->m_hooks_removed )
			fixes->m_shadow_cache.invalidate( );
	}

	// the player has control: the load is over.
	void Fixes::on_level_start( void* context, const level_start_event_t& event ) {
		auto* fixes = static_cast< Fixes* >( context );
		if( !fixes->m_installed || fixes->m_hooks_removed )
			return;

		fixes->m_load_trace.level_start( load_clock_ms( ), event.m_tick );
		fixes->m_viewmodel_restore.level_start( fixes->m_state );
	}

	void Fixes::on_cm_timer_start( void* context, const cm_timer_start_event_t& event ) {
		auto* fixes = static_cast< Fixes* >( context );
		if( fixes->m_installed && !fixes->m_hooks_removed )
			fixes->m_load_trace.cm_timer_start( event.m_tick );
	}

	// the game quits: take every fix out while the modules it patches are
	// still loaded.
	void Fixes::on_client_shutdown( void* context, const client_shutdown_event_t& ) {
		auto* fixes = static_cast< Fixes* >( context );
		if( fixes->m_installed && !fixes->m_hooks_removed )
			fixes->remove_hooks( );
	}

	// p2sr_loads: every kept load, the last one, or mark the start of the
	// next (the load benchmark sends "p2sr_loads mark; restart_level").
	void Fixes::loads_command( const sdk::CCommand& command ) {
		const char* what = command.ArgC( ) > 1 ? command.Arg( 1 ) : "";
		if( !std::strcmp( what, "mark" ) ) {
			m_load_trace.mark( load_clock_ms( ), m_state ? m_state->m_tick : -1 );
			return;
		}
		if( !std::strcmp( what, "clear" ) ) {
			m_load_trace.clear( );
			console_print( "[p2sr] loads cleared\n" );
			return;
		}

		const bool        last  = !std::strcmp( what, "last" );
		const std::size_t count = m_load_trace.count( );
		if( what[ 0 ] && !last ) {
			console_print( "[p2sr] usage: p2sr_loads [last|mark|clear]\n" );
			return;
		}

		console_print( "[p2sr] loads finished: %u\n", static_cast< unsigned >( m_load_trace.finished( ) ) );
		const std::size_t first = last && count ? count - 1 : 0;
		for( std::size_t index = first; index < count; ++index ) {
			char line[ 256 ];
			format_load_record( m_load_trace.record( index ), m_load_trace.finished( ) - count + index + 1, line,
			                    sizeof( line ) );
			console_print( "[p2sr] %s\n", line );
		}
	}

	void P2SR_CDECL Fixes::LoadsCommand( const sdk::CCommand& command ) {
		Fixes* fixes = m_instance;
		if( fixes && fixes->m_installed && !fixes->m_hooks_removed )
			fixes->loads_command( command );
	}

	void P2SR_CDECL Fixes::PerformanceCommand( const sdk::CCommand& command ) {
		Fixes* fixes = m_instance;
		if( fixes && fixes->m_host.m_client )
			fixes->performance_command( command );
	}

	void P2SR_CDECL Fixes::PacingTestCommand( const sdk::CCommand& command ) {
		Fixes* fixes = m_instance;
		if( !fixes || !fixes->m_installed || fixes->m_hooks_removed )
			return;

		// forcing the pacing is development, refused in Run mode;
		// giving it back works in every mode.
		const double milliseconds = command.ArgC( ) == 2 ? std::atof( command.Arg( 1 ) ) : -1.0;
		if( milliseconds >= 0.0 && milliseconds <= 100.0 &&
		    ( milliseconds == 0.0 || !fixes->m_host.m_development ||
		      fixes->m_host.m_development( *fixes->m_host.m_client, "p2sr_pacing_test" ) ) )
			fixes->m_frame_limiter.force_pace_interval( milliseconds / 1000.0 );
		console_print( "[p2sr] low_latency pacing forced to %.3f ms; 0 is off (p2sr_pacing_test <0..100 ms>)\n",
		               fixes->m_frame_limiter.forced_pace_interval( ) * 1000.0 );
	}

	void P2SR_CDECL Fixes::LatencyTimingsCommand( const sdk::CCommand& command ) {
		Fixes* fixes = m_instance;
		if( !fixes || !fixes->m_installed || fixes->m_hooks_removed )
			return;

		VulkanLayer& layer = vulkan_layer( );
		if( command.ArgC( ) == 2 &&
		    ( std::strcmp( command.Arg( 1 ), "0" ) == 0 || std::strcmp( command.Arg( 1 ), "1" ) == 0 ) ) {
			layer.collect_timings( command.Arg( 1 )[ 0 ] == '1' );
			console_print( "[p2sr] latency timings %s\n", command.Arg( 1 )[ 0 ] == '1' ? "collecting" : "stopped" );
			return;
		}

		char summary[ 384 ];
		if( layer.timings_summary( summary, sizeof( summary ) ) )
			console_print( "[p2sr] latency timings: %s\n", summary );
		else
			console_print( "[p2sr] latency timings: none (an NVIDIA GPU with the client's Vulkan layer, after "
			               "p2sr_latency_timings 1)\n" );
	}

	void P2SR_CDECL Fixes::CoopSpawnTestCommand( const sdk::CCommand& command ) {
		Fixes* fixes = m_instance;
		if( !fixes || !fixes->m_installed || fixes->m_hooks_removed )
			return;

		// turning it on is development, refused in Run mode; off
		// works in every mode.
		bool on{ };
		if( parse_toggle( command, on ) &&
		    ( !on || !fixes->m_host.m_development ||
		      fixes->m_host.m_development( *fixes->m_host.m_client, "p2sr_coop_spawn_test" ) ) )
			fixes->m_coop_spawn.set_test( on );
		console_print( "[p2sr] coop_spawn_fix test %s (p2sr_coop_spawn_test 0|1)\n",
		               fixes->m_coop_spawn.test( ) ? "on" : "off" );
	}

	void P2SR_CDECL Fixes::AngleDecayTestCommand( const sdk::CCommand& command ) {
		Fixes* fixes = m_instance;
		if( !fixes || !fixes->m_installed || fixes->m_hooks_removed )
			return;

		// development, refused in Run mode. it changes no game state:
		// the angles are the command's own, never the view's.
		if( fixes->m_host.m_development &&
		    !fixes->m_host.m_development( *fixes->m_host.m_client, "p2sr_angle_decay_test" ) )
			return;

		const int   passes  = command.ArgC( ) > 1 ? std::atoi( command.Arg( 1 ) ) : 0;
		const float pitch   = command.ArgC( ) > 2 ? static_cast< float >( std::atof( command.Arg( 2 ) ) )
		                                          : angle_decay_test_pitch;
		const float mouse_y = command.ArgC( ) > 3 ? static_cast< float >( std::atof( command.Arg( 3 ) ) ) : 0.0f;
		float       angles[ 3 ]{ pitch, angle_decay_test_yaw, 0.0f };
		if( passes <= 0 || !fixes->m_angle_decay.hold_still( passes, mouse_y, angles ) ) {
			console_print( "[p2sr] angle_decay test: needs a level, a positive pass count and the fixes' signatures "
			               "(p2sr_angle_decay_test <passes> [pitch] [mouse y])\n" );
			return;
		}
		console_print(
		    "[p2sr] angle_decay test: %d passes, mouse y %g, from %.6f %.6f to %.6f %.6f (minor %s, small %s)\n",
		    passes, mouse_y, pitch, angle_decay_test_yaw, angles[ 0 ], angles[ 1 ],
		    fixes->m_angle_decay.minor_enabled( ) ? "on" : "off",
		    fixes->m_angle_decay.small_enabled( ) ? "on" : "off" );
	}

}