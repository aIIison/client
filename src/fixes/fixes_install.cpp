#include "fixes.h"

#include "dialogue_mute.h"
#include "engine_signatures.h"
#include "fixes_signatures.h"
#include "game_profile.h"
#include "platform_signatures.h"

// putting every fix into the running game, on the game thread, handing them the
// display adjustments, and taking them out again.

namespace p2sr {
	namespace {
		// why a fix is off. one without a signature on this OS isn't a mismatch:
		// it isn't ported here (docs/re/fixes.md, "Linux"), and p2sr_status says so.
		const char* why( bool ported, const char* mismatch, const char* not_ported ) noexcept {
			return ported ? mismatch : not_ported;
		}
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

		add_commands( );
		install_fixes( );

		// every fix comes out at the game's own client shutdown, while the
		// modules they patch are still loaded (on_client_shutdown).
		require( m_events->available( event_t::client_shutdown ),
		         "performance fixes: the engine bridge has no client_shutdown event; fixes stay in at quit" );

		if( m_host.m_client && m_host.m_installed )
			m_host.m_installed( *m_host.m_client );
	}

	// the performance commands: p2sr_performance is p2boost_enable,
	// p2sr_feature (p2boost_fix for every row) is the client's and
	// p2sr_trace (p2boost_trace) the engine bridge's, so both work
	// without the fixes.
	void Fixes::add_commands( ) {
		if( !m_commands.connect( m_interfaces.cvar( ) ) ) {
			require( false, "performance fixes: the console couldn't be reached; p2sr_performance is missing" );
			return;
		}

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
	}

	// every fix validates its own signatures and stays off on failure; a
	// failure is listed under p2sr_status issues. the order and the links
	// between fixes are p2boost's Plugin::install_fixes.
	void Fixes::install_fixes( ) {
		install_load_fixes( );
		install_hud_fixes( );
		install_viewmodel_fixes( );
		install_input_fixes( );
		install_engine_fixes( );
		install_server_fixes( );
		install_screen_fixes( );

		m_device = find_dxvk_device( m_modules );
		install_frame_limiter( );
		install_render_fixes( );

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

	void Fixes::install_load_fixes( ) {
		// the loading screen's waits are cvars, on every OS.
		require( m_load_screen_delays.install( m_commands, m_interfaces.engine_client( ) ),
		         "load_screen_delays: the loading screen's cvars weren't found" );

		// fps_max during loads is a cvar, on every OS.
		require( m_load_uncap.install( m_commands, m_interfaces.engine_client( ) ),
		         "load_uncap: fps_max wasn't found; loads keep the frame cap" );
	}

	// what stays on the screen: the fields of view, the console's help text, the
	// coop HUD and the challenge mode timer panel.
	void Fixes::install_hud_fixes( ) {
		const game::fixes_signatures_t& names = game::portal2_fixes_signatures( );

		// the cl_fov reset has its own signatures.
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

		// the coop HUD's two hooks.
		require(
		    m_hide_coop_score.install( m_modules ),
		    "hide_coop_score: the coop score panel's draw test wasn't found on this build; the panel shows in coop" );
		require( m_hide_sar_chat.install( m_modules ), "hide_sar_chat: the chat HUD's SayText2 handler wasn't found on "
		                                               "this build; SAR's sync lines show in chat" );

		// the challenge mode timer panel's draw test.
		require( m_stock_cm_timer.install( m_modules ),
		         why( names.cm_stats_should_draw,
		              "stock_cm_timer: the challenge mode timer panel's draw test wasn't found on this build; the "
		              "panel shows as the game has it",
		              "stock_cm_timer: not ported to this OS yet; the game's challenge mode timer panel shows as the "
		              "game has it" ) );
	}

	// the portal gun's sway, its shadows and its missing view model.
	void Fixes::install_viewmodel_fixes( ) {
		const game::fixes_signatures_t& names = game::portal2_fixes_signatures( );

		require( m_viewmodel_sway.install( m_modules ),
		         why( names.view_model_lag,
		              "no_weapon_sway: the view model's lag function wasn't found on this build; the portal gun sways "
		              "as the game has it",
		              "no_weapon_sway: not ported to this OS yet; the portal gun sways as the game has it" ) );
		require(
		    m_viewmodel_shadow.install( m_modules, m_interfaces ),
		    why( names.shadow_add_to_receiver,
		         "no_viewmodel_shadow: the shadow manager's AddShadowToReceiver or the model names weren't found on "
		         "this build; the portal gun takes shadows as the game has it",
		         "no_viewmodel_shadow: not ported to this OS yet; the portal gun takes shadows as the game has it" ) );
		require( m_viewmodel_restore.install( m_modules ),
		         why( names.player_create_view_model,
		              "fix_viewmodel: the server's CreateViewModel or its globals weren't found on this build; a "
		              "missing portal gun stays missing",
		              "fix_viewmodel: not ported to this OS yet; a missing portal gun stays missing" ) );
	}

	void Fixes::install_input_fixes( ) {
		const game::fixes_signatures_t& names = game::portal2_fixes_signatures( );

		// the unfocused game's input wait.
		require( m_no_focus_sleep.install( m_modules ),
		         why( names.sleep_until_input_slot,
		              "no_focus_sleep: the input system or its SleepUntilInput slot wasn't found on this build; an "
		              "unfocused game still slows down",
		              "no_focus_sleep: not ported to this OS yet; an unfocused game still slows down" ) );

		// the mouse's raw input on a thread of its own.
		require( m_raw_mouse.install( m_modules, m_interfaces.cvar( ) ),
		         why( game::portal2_platform_signatures( ).raw_mouse_accumulators_code,
		              "raw_mouse_thread: the input system's mouse code wasn't found on this build; the game reads the "
		              "mouse itself",
		              "raw_mouse_thread: not ported to this OS yet; the game reads the mouse itself" ) );

		// Linux: the viewsnaps' count divider has a read of its own; the client
		// says so when it isn't there (fixes_installed).
		if( !m_raw_mouse.installed( ) )
			m_raw_mouse.install_mouse_delta( m_modules, m_interfaces.engine_client( ) );

		// the view's drift while the mouse is still.
		require( m_angle_decay.install( m_modules, m_interfaces.entity_list( ) ),
		         "no_small_angle_decay: the client's ApplyMouse wasn't found on this build; the view drifts as the "
		         "game has it" );
		require(
		    m_angle_decay.minor_available( ),
		    why( names.apply_mouse_acos,
		         "no_minor_angle_decay: the client's ApplyMouse or its arc cosine call wasn't found on this build; "
		         "the view drifts as the game has it",
		         "no_minor_angle_decay: not applicable here: this OS's game computes the pitch in float already" ) );
	}

	// the mixer, the frame clock and the workshop downloads.
	void Fixes::install_engine_fixes( ) {
		const game::fixes_signatures_t& names = game::portal2_fixes_signatures( );

		// the voice lines' mix groups at the mixer.
		m_dialogue_mute.set_groups( dialogue_mute::mixgroups, dialogue_mute::mixgroup_count );
		require( m_dialogue_mute.install( m_modules.m_engine, game::portal2_engine_signatures( ) ),
		         why( game::portal2_engine_signatures( ).sound_mix_channels,
		              "dialogue_mute: the mixer's channel paint, its duck update or its mix group lookup wasn't found "
		              "on this build; voice lines play as the game has them",
		              "dialogue_mute: not ported to this OS yet; voice lines play as the game has them" ) );

		// the frame time floor above 1000 fps.
		require(
		    m_frametime_uncap.install( m_modules ),
		    why( names.frametime_floor,
		         "frametime_uncap: Host_AccumulateTime's frame time floor wasn't found on this build; above 1000 "
		         "fps game time runs ahead of real time",
		         "frametime_uncap: not ported to this OS yet; above 1000 fps game time runs ahead of real time" ) );

		// workshop maps don't download. p2sr_status names the mode that
		// installed.
		require( m_ugc_download_guard.install( m_modules ),
		         "ugc_download_guard: neither the game's workshop update nor its download-finished handler was found "
		         "on this build; workshop maps download and a big one can stop the game" );
	}

	void Fixes::install_server_fixes( ) {
		const game::fixes_signatures_t& names = game::portal2_fixes_signatures( );

		// SourceAutoRecord's server fixes: the server's PVS test, the engine's
		// Steam deny handlers and the server's entity removal.
		const bool server_ported = names.network_property_in_pvs != nullptr;
		require( m_heavy_entities.install( m_modules ),
		         why( server_ported,
		              "send_heavy_entities: the server's PVS test wasn't found on this build; heavy "
		              "entities are sent as the game has it",
		              "send_heavy_entities: not ported to this OS yet" ) );
		require( m_steam_logon.install( m_modules ),
		         why( server_ported,
		              "keep_steam_logon: the engine's Steam deny handlers weren't found on this build; a "
		              "failed Steam logon check drops the player as the game has it",
		              "keep_steam_logon: not ported to this OS yet" ) );
		const bool serials = m_entity_serials.install( m_modules, m_commands );
		require( serials, why( server_ported,
		                       "prevent_ehm: the server's entity removal wasn't found on this build; entity "
		                       "serials count as the game has them",
		                       "prevent_ehm: not ported to this OS yet" ) );
		require( serials, why( server_ported, "custom_ehm: the server's entity removal wasn't found on this build",
		                       "custom_ehm: not ported to this OS yet" ) );

		// the coop partner's respawn and drop.
		require( m_coop_spawn.install( m_modules, m_interfaces, m_commands ),
		         why( names.portal_player_constructor,
		              "coop_spawn_fix: the server's player, the engine's client state or the client's prediction "
		              "wasn't found on this build; coop plays as stock",
		              "coop_spawn_fix: not ported to this OS yet; coop plays as stock" ) );
	}

	// the split-screen layout and the crosshair.
	void Fixes::install_screen_fixes( ) {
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
	}

	void Fixes::install_frame_limiter( ) {
		const game::fixes_signatures_t& names = game::portal2_fixes_signatures( );

		require( m_frame_limiter.install( m_modules ),
		         why( names.frame_host_call, "frame_limiter: frame-limiter signature mismatch",
		              "frame_limiter: not ported to this OS yet" ) );

		// the precise wait and Low latency's pacing time the next frame from
		// the frame's start in CEngine and tier0's clock.
		require(
		    !m_frame_limiter.installed( ) || m_frame_limiter.wait_available( ),
		    why( names.frame_ready_call,
		         "frame_limiter: the fps_max check or tier0's Plat_FloatTime wasn't found on this build; the engine's "
		         "own wait holds the cap",
		         "frame_limiter: the precise wait isn't ported to this OS yet; the engine's own wait holds the cap" ) );
		require( m_frame_limiter.wait_available( ),
		         why( names.frame_ready_call,
		              "low_latency: needs the frame limiter's wait, which isn't available on this build",
		              "low_latency: not ported to this OS yet" ) );
	}

	// what the renderer does each frame.
	void Fixes::install_render_fixes( ) {
		const game::fixes_signatures_t& names = game::portal2_fixes_signatures( );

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
		         why( names.materials_cache_used_slot,
		              "material_cache_flush: CacheUsedMaterials or ForceSingleThreaded wasn't found on this build; a "
		              "material released in the frame it runs can crash the render thread",
		              "material_cache_flush: not ported to this OS yet" ) );
		require( m_queued_frames.install( m_modules, m_interfaces ),
		         why( names.materials_end_frame, "frame_queue_depth: optional frame-queue ring unavailable",
		              "frame_queue_depth: not ported to this OS yet" ) );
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
}
