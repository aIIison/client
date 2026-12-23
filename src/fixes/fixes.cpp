#include "fixes.h"

#include "console.h"
#include "engine_signatures.h"
#include "game_profile.h"
#include "os.h"

#include <cstdio>

namespace p2sr {

	Fixes* Fixes::m_instance{ };

	namespace {
		int value( const feature_values_t& values, feature_t which ) noexcept {
			return values[ static_cast< std::size_t >( which ) ];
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

	// the vendor's path through the client's Vulkan layer, which runs with the
	// row on or off, or the client's pacing and why no vendor's.
	void Fixes::describe_low_latency( char* out, std::size_t size ) const {
		if( !m_frame_limiter.low_latency( ) && m_frame_limiter.latency_path( ) == latency_path_t::client )
			return;

		if( const latency_path_t path = m_frame_limiter.latency_path( ); path != latency_path_t::client ) {
			const VulkanLayer& layer = vulkan_layer( );
			std::snprintf( out, size, "%s%s, %llu driver waits, %llu timed out; priority %s", latency_path_name( path ),
			               layer.boosting( ) ? " + boost" : "", static_cast< unsigned long long >( layer.sleeps( ) ),
			               static_cast< unsigned long long >( layer.timeouts( ) ),
			               m_frame_limiter.priority_raised( ) ? "raised" : "unchanged" );
		} else {
			const VulkanLayer& layer = vulkan_layer( );
			const char*        why   = layer.path( ) != latency_path_t::client ? "p2sr_pacing_test" : layer.problem( );
			std::snprintf(
			    out, size,
			    "client pacing, interval %.3f ms, %llu frames paced; priority %s; no Reflex or Anti-Lag 2: %s",
			    m_frame_limiter.pace_interval_ms( ), static_cast< unsigned long long >( m_frame_limiter.paced( ) ),
			    m_frame_limiter.priority_raised( ) ? "raised" : "unchanged", why );
		}
	}

	void Fixes::describe_raw_mouse( char* out, std::size_t size ) const {
		const os::RawInputThread& thread = m_raw_mouse.thread( );
		if( !m_raw_mouse.running( ) && thread.problem( ) ) {
			std::snprintf( out, size, "off: %s", thread.problem( ) );
			return;
		}

		std::snprintf( out, size, "%llu reports in %llu batches, %llu reads, legacy %s, game had 0x%x%s, %llu reclaims",
		               static_cast< unsigned long long >( thread.reports( ) ),
		               static_cast< unsigned long long >( thread.batches( ) ),
		               static_cast< unsigned long long >( m_raw_mouse.reads( ) ), thread.legacy_off( ) ? "off" : "on",
		               static_cast< unsigned >( thread.game_flags( ) ), thread.game_registered( ) ? "" : " (none)",
		               static_cast< unsigned long long >( thread.reclaims( ) ) );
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
			describe_low_latency( out, size );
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
		case feature_t::raw_mouse_thread:
			describe_raw_mouse( out, size );
			break;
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

}