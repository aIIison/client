#include "fixes.h"

#include "callback.h"
#include "console.h"
#include "game_modules.h"
#include "game_profile.h"
#include "os.h"

#include <cstdio>

namespace p2sr {

	Fixes* Fixes::m_instance{ };

	namespace {
		int value( const feature_values_t& values, feature_t which ) noexcept {
			return values[ static_cast< std::size_t >( which ) ];
		}

		// a counter as printf's %llu takes it.
		unsigned long long printed( std::uint64_t count ) noexcept {
			return count;
		}
	}

	// -- starting and stopping --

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

		// the first frame installs everything, on the game thread, and the game's shutdown takes it all
		// out.
		events.add_listener< frame_event_t >( member_callback< &Fixes::on_frame >, this );
		events.add_listener< client_shutdown_event_t >( member_callback< &Fixes::on_client_shutdown >, this );

		// in between, the fixes follow the levels.
		events.add_listener< map_loaded_event_t >( member_callback< &Fixes::on_map_loaded >, this );
		events.add_listener< level_end_event_t >( member_callback< &Fixes::on_level_end >, this );
		events.add_listener< player_spawn_event_t >( member_callback< &Fixes::on_player_spawn >, this );
		events.add_listener< restart_event_t >( member_callback< &Fixes::on_restart >, this );
		events.add_listener< level_start_event_t >( member_callback< &Fixes::on_level_start >, this );
		events.add_listener< cm_timer_start_event_t >( member_callback< &Fixes::on_cm_timer_start >, this );

		m_started = true;
		return true;
	}

	void Fixes::remove( ) {
		if( !m_started )
			return;

		if( m_events )
			m_events->remove_listeners( this );

		// after the game's shutdown the hooks are out already, and the modules may be gone: don't touch
		// them.
		const bool client_loaded = os::find_module( sdk::module_files::client ) != 0;
		if( in_game( ) && client_loaded )
			remove_hooks( );

		if( m_instance == this )
			m_instance = nullptr;

		m_events  = nullptr;
		m_started = false;
	}

	// -- the rows --

	// a fix that couldn't install on this build stays off.
	bool Fixes::available( feature_t which ) const noexcept {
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
		case feature_t::wake_workers:
			return m_wake_workers.installed( );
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
			return m_host.m_rush && m_host.m_rush->mixer_mute( ).installed( );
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
		// a row that is off, unavailable or switched off by p2sr_performance is 0 here.
		const auto on = [ &values ]( feature_t which ) { return value( values, which ) != 0; };

		// when frames start and what the partner's view costs.
		m_frame_limiter.set_enabled( on( feature_t::frame_limiter ) );
		m_frame_limiter.set_low_latency( on( feature_t::low_latency ) && m_frame_limiter.wait_available( ) );
		m_shadow_cache.set_enabled( on( feature_t::shadow_cache ) );

		if( m_partner_view.reuse_available( ) )
			m_partner_view.set_max_fps( value( values, feature_t::partner_view_fps ) );

		// multicore rendering, through mat_queue_mode.
		m_multicore = on( feature_t::multicore );

		if( m_multicore )
			enforce_render_threading( );
		else
			restore_render_threading( );

		// work the renderer and the input system can skip.
		m_flashlight_buckets.set_enabled( on( feature_t::flashlight_flush ) );
		m_xinput_throttle.set_enabled( on( feature_t::xinput_throttle ) );
		m_occlusion_skip.set_enabled( on( feature_t::occlusion_skip ) );
		m_vgui_screen_shadow_skip.set_enabled( on( feature_t::vgui_shadow_skip ) );

		// reused depth maps, whose rate counts only while the row is on, and frames waiting in a queue.
		const bool reuse_depth = on( feature_t::shadow_depth_reuse );
		const bool queue       = on( feature_t::frame_queue_depth );
		m_shadow_depth_reuse.set_enabled( reuse_depth );
		m_shadow_depth_reuse.set_max_fps( reuse_depth ? value( values, feature_t::shadow_depth_fps ) : 0 );
		m_queued_frames.set_depth( queue ? value( values, feature_t::frame_queue_depth ) : 1 );
		m_shadow_cache.set_stable_depth_order( reuse_depth && m_shadow_depth_reuse.installed( ) );

		// loads, and what they put back.
		m_load_screen_delays.set_enabled( on( feature_t::load_screen_delays ) );
		m_load_uncap.set_enabled( on( feature_t::load_uncap ) );
		m_wake_workers.set_enabled( on( feature_t::wake_workers ) );
		m_hold_fov.set_enabled( on( feature_t::hold_fov ) );
		m_hold_viewmodel_fov.set_enabled( on( feature_t::hold_viewmodel_fov ) );

		// what the game draws or downloads by itself.
		m_hide_coop_score.set_enabled( on( feature_t::hide_coop_score ) );
		m_hide_sar_chat.set_enabled( on( feature_t::hide_sar_chat ) );
		m_stock_cm_timer.set_enabled( on( feature_t::stock_cm_timer ) );
		m_ugc_download_guard.set_enabled( on( feature_t::ugc_download_guard ) );
		m_viewmodel_sway.set_enabled( on( feature_t::no_weapon_sway ) );
		m_viewmodel_restore.set_enabled( on( feature_t::fix_viewmodel ) );

		// the mouse and the view.
		m_no_focus_sleep.set_enabled( on( feature_t::no_focus_sleep ) );
		m_raw_mouse.set_enabled( on( feature_t::raw_mouse_thread ) );
		m_angle_decay.set_minor_enabled( on( feature_t::no_minor_angle_decay ) );
		m_angle_decay.set_small_enabled( on( feature_t::no_small_angle_decay ) );

		// sound, the frame clock and the portal gun's shadows.
		set_dialogue_mute( on( feature_t::dialogue_mute ) );
		m_frametime_uncap.set_enabled( on( feature_t::frametime_uncap ) );
		set_viewmodel_shadow( on( feature_t::no_viewmodel_shadow ) );

		// the server. custom_ehm is a practice tool: run mode gives it 0, which drops every request.
		m_heavy_entities.set_enabled( on( feature_t::send_heavy_entities ) );
		m_steam_logon.set_enabled( on( feature_t::keep_steam_logon ) );
		m_entity_serials.set_prevent( on( feature_t::prevent_ehm ) );
		m_entity_serials.set_custom( on( feature_t::custom_ehm ) );
		m_coop_spawn.set_enabled( on( feature_t::coop_spawn_fix ) );

		// the split screen and the crosshair.
		set_splitscreen_fullscreen( on( feature_t::ss_fullscreen_active ) );
		m_crosshair_scale.set_pixels( value( values, feature_t::crosshair_pixels ) );
	}

	void Fixes::set_dialogue_mute( bool enabled ) {
		if( !m_host.m_rush )
			return;

		MixerMute& mute   = m_host.m_rush->mixer_mute( );
		const bool before = mute.groups_muted( );
		mute.mute_groups( enabled );

		if( mute.groups_muted( ) == before )
			return;

		console_detail( "[p2sr] dialogue_mute %s, %llu channel paints silenced so far\n",
		                mute.groups_muted( ) ? "on" : "off", printed( mute.silenced_count( ) ) );
	}

	// shadows already on the portal gun come off when they are next built, which the cache would skip while
	// nothing else changed.
	void Fixes::set_viewmodel_shadow( bool hidden ) {
		const bool before = m_viewmodel_shadow.enabled( );
		m_viewmodel_shadow.set_enabled( hidden );

		if( m_viewmodel_shadow.enabled( ) != before )
			m_shadow_cache.invalidate_all( );
	}

	// a split-screen game shows the change at once, as its layout runs again.
	void Fixes::set_splitscreen_fullscreen( bool enabled ) {
		const bool before = m_splitscreen_fullscreen.enabled( );
		m_splitscreen_fullscreen.set_enabled( enabled );

		if( !m_splitscreen_fullscreen.installed( ) || m_splitscreen_fullscreen.enabled( ) == before )
			return;

		if( sdk::IVEngineClient* engine_client = m_interfaces.engine_client( ) )
			engine_client->ExecuteClientCmd( SplitscreenFullscreen::relayout_command );
	}

	void Fixes::lay_out_splitscreen( ) {
		m_splitscreen_fullscreen.lay_out( m_interfaces.engine_client( ) );
	}

	void Fixes::stock_crosshair( bool hide_dots, bool hide_brackets, int reference_height ) {
		m_stock_dots.set_hidden( hide_dots );
		m_crosshair_scale.set_hide_brackets( hide_brackets );
		m_crosshair_scale.set_reference_height( reference_height );
	}

	// a new map can leave these stale, and so can a display change, where DXVK may make its resources anew.
	void Fixes::invalidate_render_caches( ) noexcept {
		m_shadow_cache.invalidate_all( );
		m_shadow_depth_reuse.invalidate( );
		m_partner_view.invalidate( );
	}

	// mat_queue_mode 2 moves the drawing onto the render thread. the video options save 0 for "Multicore
	// rendering: Disabled", and Portal Stories: Mel's maps force 0 at every spawn, after LevelInit, so
	// every frame checks it. the engine's own command path sets it, so its change callback always runs.
	void Fixes::enforce_render_threading( ) noexcept {
		if( !m_multicore || m_hold_render_threading )
			return;

		if( !m_queue_mode || m_queue_mode->GetInt( ) >= 2 )
			return;

		sdk::IVEngineClient* engine_client = m_interfaces.engine_client( );
		if( !engine_client )
			return;

		// remember the game's own setting once, to put it back later.
		const int before = m_queue_mode->GetInt( );

		if( !m_queue_mode_forced ) {
			m_original_queue_mode = before;
			m_queue_mode_forced   = true;
		}

		// set it, and look whether it took.
		engine_client->ExecuteClientCmd( "mat_queue_mode 2" );

		// say what came of it, each time it replaces a value or fails to.
		const int after = m_queue_mode->GetInt( );
		if( after != 2 )
			console_print( "[p2sr] mat_queue_mode %d -> 2 failed\n", before );
		else if( before != m_last_queue_mode )
			console_detail( "[p2sr] mat_queue_mode %d -> 2 (multicore rendering enabled)\n", before );

		m_last_queue_mode = after;
	}

	// puts back the mat_queue_mode the game had.
	void Fixes::restore_render_threading( ) noexcept {
		if( !m_queue_mode_forced )
			return;

		sdk::IVEngineClient* engine_client = m_interfaces.engine_client( );
		if( !engine_client )
			return;

		// through the engine's command path too.
		char command[ 32 ];
		std::snprintf( command, sizeof( command ), "mat_queue_mode %d", m_original_queue_mode );
		engine_client->ExecuteClientCmd( command );

		// the next time it is forced counts as the first again.
		m_queue_mode_forced = false;
		m_last_queue_mode   = -1;
		console_detail( "[p2sr] mat_queue_mode restored to %d\n", m_original_queue_mode );
	}

	// -- what each fix has done so far --

	// the graphics vendor's own way, through the client's Vulkan layer, works with the row on or off. else it is
	// the client's pacing, and why not the vendor's.
	void Fixes::describe_low_latency( char* out, std::size_t size ) const {
		const latency_path_t path = m_frame_limiter.latency_path( );
		if( !m_frame_limiter.low_latency( ) && path == latency_path_t::client )
			return;

		const VulkanLayer& layer    = vulkan_layer( );
		const char*        priority = m_frame_limiter.priority_raised( ) ? "raised" : "unchanged";

		// the driver waits.
		if( path != latency_path_t::client ) {
			std::snprintf( out, size, "%s%s, %llu driver waits, %llu timed out; priority %s", latency_path_name( path ),
			               layer.boosting( ) ? " + boost" : "", printed( layer.sleeps( ) ),
			               printed( layer.timeouts( ) ), priority );

			return;
		}

		// the client waits: the layer has a way of its own only while the pacing test forces ours.
		const char* why = layer.path( ) != latency_path_t::client ? "p2sr_pacing_test" : layer.problem( );
		std::snprintf( out, size,
		               "client pacing, interval %.3f ms, %llu frames paced; priority %s; no Reflex or Anti-Lag 2: %s",
		               m_frame_limiter.pace_interval_ms( ), printed( m_frame_limiter.paced( ) ), priority, why );
	}

	void Fixes::describe_raw_mouse( char* out, std::size_t size ) const {
		// is it off, and why?
		const os::RawInputThread& thread = m_raw_mouse.thread( );
		if( !m_raw_mouse.running( ) && thread.problem( ) ) {
			std::snprintf( out, size, "off: %s", thread.problem( ) );
			return;
		}

		char shared[ 96 ]{ };
		thread.describe( shared, sizeof( shared ) );
		std::snprintf( out, size, "%llu reports in %llu batches, %llu reads, %s", printed( thread.reports( ) ),
		               printed( thread.batches( ) ), printed( m_raw_mouse.reads( ) ), shared );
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
				               printed( m_frame_limiter.waits( ) ), m_frame_limiter.margin_us( ) );
			break;
		case feature_t::low_latency:
			describe_low_latency( out, size );
			break;
		case feature_t::multicore:
			if( m_queue_mode )
				std::snprintf( out, size, "mat_queue_mode %d", m_queue_mode->GetInt( ) );
			break;
		case feature_t::xinput_throttle:
			std::snprintf( out, size, "%llu probes skipped", printed( m_xinput_throttle.skipped_count( ) ) );
			break;
		case feature_t::no_focus_sleep:
			std::snprintf( out, size, "%llu waits skipped", printed( m_no_focus_sleep.skipped_count( ) ) );
			break;
		case feature_t::raw_mouse_thread:
			describe_raw_mouse( out, size );
			break;
		case feature_t::occlusion_skip:
			std::snprintf( out, size, "%llu passes skipped", printed( m_occlusion_skip.skipped_count( ) ) );
			break;
		case feature_t::vgui_shadow_skip:
			std::snprintf( out, size, "%llu draws skipped, %s", printed( m_vgui_screen_shadow_skip.skipped_count( ) ),
			               m_vgui_screen_shadow_skip.map_allowed( ) ? "acting on this map"
			                                                        : "idle: acts only in the co-op hub" );
			break;
		case feature_t::shadow_depth_reuse:
		case feature_t::shadow_depth_fps:
			std::snprintf( out, size, "%llu rendered, %llu reused", printed( m_shadow_depth_reuse.rendered_count( ) ),
			               printed( m_shadow_depth_reuse.reused_count( ) ) );
			break;
		case feature_t::partner_view_fps:
			std::snprintf( out, size, "%llu rendered, %llu reused", printed( m_partner_view.rendered_count( ) ),
			               printed( m_partner_view.reused_count( ) ) );
			break;
		case feature_t::load_uncap:
			std::snprintf( out, size, "%u loads uncapped%s", m_load_uncap.lift_count( ),
			               m_load_uncap.lifted( ) ? ", lifted now" : "" );
			break;
		case feature_t::wake_workers:
			std::snprintf( out, size, "%llu pauses without a sleep", printed( m_wake_workers.pause_count( ) ) );
			break;
		case feature_t::frame_queue_depth:
			std::snprintf( out, size, "%llu ring frames, %llu drains", printed( m_queued_frames.ring_frames( ) ),
			               printed( m_queued_frames.drained_count( ) ) );
			break;
		case feature_t::ugc_download_guard:
			ugc_guard_status( m_ugc_download_guard.mode( ), m_ugc_download_guard.dropped_count( ), out, size );
			break;
		case feature_t::send_heavy_entities:
			std::snprintf( out, size, "%s, %llu sent without a PVS test",
			               m_heavy_entities.active( ) ? "hosting coop" : "not hosting coop",
			               printed( m_heavy_entities.sent_count( ) ) );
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

	// -- the client's events --

	void Fixes::on_frame( const frame_event_t& event ) {
		if( m_hooks_removed )
			return;

		// the first frame only installs.
		if( !m_installed ) {
			install_game_thread( );
			return;
		}

		// the fixes that follow the game frame by frame.
		m_state = event.m_state;
		m_heavy_entities.set_role( event.m_state->m_coop_role );
		m_coop_spawn.frame( *event.m_state, event.m_frame_time );
		m_splitscreen_fullscreen.frame( m_interfaces.engine_client( ) );
		m_load_trace.frame( event.m_state->m_tick, event.m_state->m_loading );

		// a load lasts from the loading screen (the load hooks) until the player is in the level or back at
		// the menu.
		const LoadHooks* hooks   = m_host.m_load_hooks;
		const bool       loading = event.m_state->m_loading || ( hooks && hooks->loading( ) );
		const bool       hurries = m_host.m_rush && m_host.m_rush->hurries( );
		m_load_uncap.frame( loading || hurries, event.m_state->m_demo_playback );
		m_frametime_uncap.frame( loading );

		// a savestate waits for the engine's threads, so the frame queue hands back what it keeps of them.
		if( m_hold_render_threading )
			m_queued_frames.prepare_savestate( );

		// the map may have set it back since the last frame.
		enforce_render_threading( );

		// a light aimed at an entity walks its children, so the shadow cache can't keep that light's
		// receivers once entities come or go. nothing here says when they do, so those lights are rebuilt
		// every frame. lights that aren't aimed at one stay cached.
		if( m_shadow_cache.enabled( ) )
			m_shadow_cache.invalidate( );
	}

	// a new map has new shadow receivers, textures and panels.
	void Fixes::on_map_loaded( const map_loaded_event_t& event ) {
		if( !in_game( ) )
			return;

		m_load_trace.map_loaded( load_clock_ms( ), event.m_map, m_state ? m_state->m_tick : 0 );
		m_raw_mouse.map_loaded( );

		invalidate_render_caches( );
		enforce_render_threading( );
		m_vgui_screen_shadow_skip.set_map( event.m_map );
	}

	// the level goes: let go of what belongs to it before the engine destroys it.
	void Fixes::on_level_end( const level_end_event_t& event ) {
		if( !in_game( ) )
			return;

		m_load_trace.level_end( load_clock_ms( ), event.m_tick );
		m_coop_spawn.level_end( );

		m_shadow_cache.invalidate_all( );
	}

	// a player who joins brings new things that take shadows.
	void Fixes::on_player_spawn( const player_spawn_event_t& ) {
		if( in_game( ) )
			m_shadow_cache.invalidate( );
	}

	// a restart makes every entity anew.
	void Fixes::on_restart( const restart_event_t& ) {
		if( in_game( ) )
			m_shadow_cache.invalidate( );
	}

	// the player has control: the load is over.
	void Fixes::on_level_start( const level_start_event_t& event ) {
		if( !in_game( ) )
			return;

		m_load_trace.level_start( load_clock_ms( ), event.m_tick );
		require( m_viewmodel_restore.level_start( m_state ),
		         "fix_viewmodel: the player's view model and weapon fields weren't found; a missing portal gun stays "
		         "missing" );
	}

	void Fixes::on_cm_timer_start( const cm_timer_start_event_t& event ) {
		if( in_game( ) )
			m_load_trace.cm_timer_start( event.m_tick );
	}

	// the game quits: every fix comes out while the modules they patch are still loaded.
	void Fixes::on_client_shutdown( const client_shutdown_event_t& ) {
		if( in_game( ) )
			remove_hooks( );
	}

}