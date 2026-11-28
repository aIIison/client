#include "fixes.h"

#include "client.h"
#include "console.h"
#include "engine_signatures.h"
#include "fixes_signatures.h"
#include "game_profile.h"
#include "os.h"

#include <cstdio>
#include <cstring>
#include <filesystem>
#include <new>
#include <system_error>

namespace p2sr {

	Fixes*                                 Fixes::m_instance{ };
	std::atomic< Fixes::client_void_fn_t > Fixes::m_original_client_shutdown{ };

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

		// a whole non-negative decimal number; anything else is rejected
		// rather than coerced (docs/style.md).
		bool parse_value( const char* text, int& value ) noexcept {
			if( !text || !text[ 0 ] )
				return false;

			long parsed{ };
			for( const char* character = text; *character; ++character ) {
				if( *character < '0' || *character > '9' )
					return false;
				parsed = parsed * 10 + ( *character - '0' );
				if( parsed > 1000000 )
					return false;
			}

			value = static_cast< int >( parsed );
			return true;
		}

		// the feature with this name, or feature_count.
		std::size_t find_feature( const char* name ) noexcept {
			if( !name )
				return feature_count;

			std::size_t index = 0;
			while( index < feature_count && std::strcmp( feature_table[ index ].m_name, name ) != 0 )
				++index;
			return index;
		}
	}

	bool fixes_supported( ) noexcept {
		// one primary signature per fix; any of them means the OS has a port.
		const game::fixes_signatures_t& signatures = game::portal2_fixes_signatures( );
		const char* const               primary[]{ signatures.frame_complete, signatures.shadow_manager, signatures.flashlight_bucket_flush,
		                                           signatures.xinput_get_state_call, signatures.world_occluder_count, signatures.current_view_id_store,
		                                           signatures.globals_frame, signatures.split_view_player, signatures.surface_draw_panel_in_3d,
		                                           signatures.materials_end_frame };
		for( const char* signature : primary ) {
			if( signature )
				return true;
		}

		return false;
	}

	Fixes::~Fixes( ) {
		remove( );
	}

	bool Fixes::start( Events& events, const char* user_data, const host_t& host ) {
		if( m_started )
			return true;
		if( m_instance || !fixes_supported( ) )
			return false;

		m_events        = &events;
		m_host          = host;
		m_user_data     = user_data ? user_data : "";
		m_problem_count = 0;
		m_installed     = false;
		m_hooks_removed = false;
		m_instance      = this;

		// the first frame installs on the game thread; the rest are p2boost's
		// LevelInit, LevelShutdown and client-lifecycle callbacks.
		events.add_listener< frame_event_t >( &on_frame, this );
		events.add_listener< map_loaded_event_t >( &on_map_loaded, this );
		events.add_listener< level_end_event_t >( &on_level_end, this );
		events.add_listener< player_spawn_event_t >( &on_player_spawn, this );
		events.add_listener< restart_event_t >( &on_restart, this );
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
		const game::engine_signatures_t& names         = game::portal2_engine_signatures( );
		const bool                       client_loaded = names.client_module && os::find_module( names.client_module ) != 0;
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
		// p2sr_feature p2boost_fix for every row, p2sr_trace p2boost_trace.
		if( m_commands.connect( m_interfaces.cvar( ) ) ) {
			m_commands.add( "p2sr_performance", "Switch every performance fix on or off: p2sr_performance 0|1.", &PerformanceCommand );
			m_commands.add( "p2sr_feature", "List features, or read or set one: p2sr_feature [name] [value].", &FeatureCommand );
			m_commands.add( "p2sr_trace", "Record frame times; p2sr_trace 0 writes logs/frame_metrics.csv in the user data folder.", &TraceCommand );
		} else {
			require( false, "performance fixes: the console couldn't be reached; p2sr_performance, p2sr_feature and p2sr_trace are missing" );
		}

		install_fixes( );

		// take every fix out at the game's own client shutdown, while the
		// modules they patch are still loaded.
		if( sdk::IBaseClientDLL* base_client = m_interfaces.base_client( ) ) {
			m_original_client_shutdown.store( reinterpret_cast< client_void_fn_t >( *base_client->ShutdownSlot( ) ), std::memory_order_release );
			require( m_client_shutdown.install( base_client->ShutdownSlot( ), reinterpret_cast< void* >( &ClientShutdown ) ),
			         "performance fixes: the client's Shutdown couldn't be hooked; fixes stay in at quit" );
		}

		if( m_host.m_client && m_host.m_installed )
			m_host.m_installed( *m_host.m_client );
	}

	// every fix validates its own signatures and stays off on failure; a
	// failure is listed under p2sr_status issues. the order and the links
	// between fixes are p2boost's Plugin::install_fixes.
	void Fixes::install_fixes( ) {
		m_metrics.reset( new( std::nothrow ) FrameMetrics{ } );
		m_device = find_dxvk_device( m_modules );

		require( m_frame_limiter.install( m_modules, m_metrics.get( ) ), "frame_limiter: frame-limiter signature mismatch" );
		require( m_shadow_cache.install( m_modules, m_interfaces, m_metrics.get( ) ), "shadow_cache: projected-shadow signature mismatch" );
		require( m_flashlight_buckets.install( m_modules ), "flashlight_flush: flashlight-bucket signature mismatch" );
		require( m_xinput_throttle.install( m_modules ), "xinput_throttle: inputsystem XInput signature mismatch" );
		require( m_occlusion_skip.install( m_modules ), "occlusion_skip: occlusion-pass signature mismatch" );
		require( m_vgui_screen_shadow_skip.install( m_modules ), "vgui_shadow_skip: vgui-screen shadow-skip signature mismatch" );
		require( m_shadow_depth_reuse.install( m_modules, m_interfaces ), "shadow_depth_reuse: optional shadow-depth reuse unavailable" );
		require( m_queued_frames.install( m_modules, m_interfaces ), "frame_queue_depth: optional frame-queue ring unavailable" );
		require( m_vgui_screen_cache.install( m_modules, m_interfaces, m_vgui_screen_shadow_skip.draw_model_slot( ) ),
		         "vgui_screen_fps: needs an in-memory atlas material (p2boost writes a .vmt into the game folder, which the client never does)" );

		// p2boost hands the partner view its DisplayAdjustments; the client
		// has no display hooks yet (display_hooks.h), so picture reuse, the
		// whole of partner_view_fps, stays off. a RenderView hook that can
		// never cap anything is taken back out, so it costs nothing.
		m_partner_view.install( m_modules, m_interfaces, m_commands, m_device, nullptr );
		if( m_partner_view.available( ) && !m_partner_view.reuse_available( ) )
			m_partner_view.remove( );
		require( m_partner_view.reuse_available( ), "partner_view_fps: picture reuse needs display hooks (device reset, scaled view) not ported yet" );

		// multicore needs only the cvar and the engine's command path.
		m_queue_mode = m_commands.find_variable( "mat_queue_mode" );
		require( m_queue_mode && m_interfaces.engine_client( ), "multicore: mat_queue_mode or the engine client wasn't found" );

		// p2boost also invalidates the depth reuse on a device Reset through
		// its display hooks; without them a Reset leaves at most one refresh
		// interval (1 / shadow_depth_fps) of stale depth before it re-renders,
		// and every map change still starts clean (on_map_loaded).

		// depth reuse needs to know whose view each depth map renders for.
		if( m_shadow_depth_reuse.installed( ) && m_shadow_cache.installed( ) )
			m_shadow_cache.set_view_listener( []( void* context, const void* view ) { static_cast< ShadowDepthReuse* >( context )->begin_view( view ); },
			                                  &m_shadow_depth_reuse );
	}

	// the order is p2boost's Plugin::Unload: the forced queue mode first,
	// then every callback between fixes, then the fixes, then the console.
	void Fixes::remove_hooks( ) {
		m_hooks_removed = true;

		restore_render_threading( );
		m_shadow_cache.set_view_listener( nullptr, nullptr );
		m_partner_view.remove( );
		m_shadow_cache.remove( );
		m_flashlight_buckets.remove( );
		m_xinput_throttle.remove( );
		m_occlusion_skip.remove( );
		m_vgui_screen_cache.remove( );
		m_queued_frames.remove( );
		m_vgui_screen_shadow_skip.remove( );
		m_shadow_depth_reuse.remove( );
		m_frame_limiter.remove( );
		m_client_shutdown.remove( );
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
		case feature_t::shadow_cache:
		case feature_t::shadow_cull:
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
		case feature_t::vgui_screen_fps:
			return m_vgui_screen_cache.installed( );
		case feature_t::frame_queue_depth:
			return m_queued_frames.installed( );
		default:
			return false;
		}
	}

	void Fixes::apply( const feature_values_t& values ) noexcept {
		// a row's value is 0 here whenever it is off, unavailable, or switched
		// off by p2sr_performance 0, p2boost's global A/B switch.
		const auto on = [ &values ]( feature_t which ) {
			return value( values, which ) != 0;
		};

		m_frame_limiter.set_enabled( on( feature_t::frame_limiter ) );
		m_shadow_cache.set_enabled( on( feature_t::shadow_cache ) );
		m_shadow_cache.set_exact_cull( on( feature_t::shadow_cull ) );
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
		m_shadow_depth_reuse.set_max_fps( on( feature_t::shadow_depth_reuse ) ? value( values, feature_t::shadow_depth_fps ) : 0 );
		m_vgui_screen_cache.set_max_fps( value( values, feature_t::vgui_screen_fps ) );
		m_queued_frames.set_depth( on( feature_t::frame_queue_depth ) ? value( values, feature_t::frame_queue_depth ) : 1 );
		m_shadow_cache.set_stable_depth_order( on( feature_t::shadow_depth_reuse ) && m_shadow_depth_reuse.installed( ) );
	}

	// caches whose contents a new map, or a display transition (DXVK can
	// recreate swapchain-backed resources), can leave stale.
	void Fixes::invalidate_render_caches( ) noexcept {
		m_shadow_cache.invalidate_all( );
		m_shadow_depth_reuse.invalidate( );
		m_vgui_screen_cache.invalidate( );
		m_partner_view.invalidate( );
	}

	// the video options' "Multicore rendering: Disabled" saves mat_queue_mode
	// 0, and Portal Stories: Mel's maps force 0 through a logic_auto entity on
	// every spawn, which runs after LevelInit. forcing 2 moves draw submission
	// onto the render worker. the command is executed through the engine's own
	// client-command path so the change callback always runs; the per-frame
	// check re-asserts the mode after any map or device reset overrides it.
	void Fixes::enforce_render_threading( ) noexcept {
		if( !m_multicore || !m_queue_mode || m_queue_mode->value_integer( ) >= 2 )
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
				console_print( "[p2sr] mat_queue_mode %d -> 2 (multicore rendering enabled)\n", before );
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
			console_print( "[p2sr] mat_queue_mode restored to %d\n", m_original_queue_mode );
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
		case feature_t::shadow_cull:
			std::snprintf( out, size, "%u culled", m_shadow_cache.culled_count( ) );
			break;
		case feature_t::multicore:
			if( m_queue_mode )
				std::snprintf( out, size, "mat_queue_mode %d", m_queue_mode->value_integer( ) );
			break;
		case feature_t::xinput_throttle:
			std::snprintf( out, size, "%llu probes skipped", static_cast< unsigned long long >( m_xinput_throttle.skipped_count( ) ) );
			break;
		case feature_t::occlusion_skip:
			std::snprintf( out, size, "%llu passes skipped", static_cast< unsigned long long >( m_occlusion_skip.skipped_count( ) ) );
			break;
		case feature_t::vgui_shadow_skip:
			std::snprintf( out, size, "%llu draws skipped", static_cast< unsigned long long >( m_vgui_screen_shadow_skip.skipped_count( ) ) );
			break;
		case feature_t::shadow_depth_reuse:
		case feature_t::shadow_depth_fps:
			std::snprintf( out, size, "%llu rendered, %llu reused", static_cast< unsigned long long >( m_shadow_depth_reuse.rendered_count( ) ),
			               static_cast< unsigned long long >( m_shadow_depth_reuse.reused_count( ) ) );
			break;
		case feature_t::partner_view_fps:
			std::snprintf( out, size, "%llu rendered, %llu reused", static_cast< unsigned long long >( m_partner_view.rendered_count( ) ),
			               static_cast< unsigned long long >( m_partner_view.reused_count( ) ) );
			break;
		case feature_t::vgui_screen_fps:
			std::snprintf( out, size, "%llu painted, %llu reused", static_cast< unsigned long long >( m_vgui_screen_cache.painted_count( ) ),
			               static_cast< unsigned long long >( m_vgui_screen_cache.reused_count( ) ) );
			break;
		case feature_t::frame_queue_depth:
			std::snprintf( out, size, "%llu ring frames, %llu drains", static_cast< unsigned long long >( m_queued_frames.ring_frames( ) ),
			               static_cast< unsigned long long >( m_queued_frames.drained_count( ) ) );
			break;
		default:
			break;
		}
	}

	// record frame times; stopping writes them to the user data folder, never
	// next to the game as p2boost did.
	void Fixes::trace( bool enabled ) {
		if( !m_metrics ) {
			console_print( "[p2sr] frame metrics are unavailable\n" );
			return;
		}

		m_metrics->set_tracing( enabled );
		if( enabled ) {
			console_print( "[p2sr] tracing frames; p2sr_trace 0 writes logs/frame_metrics.csv\n" );
			return;
		}

		std::error_code             error;
		const std::filesystem::path folder = std::filesystem::u8path( m_user_data ) / "logs";
		std::filesystem::create_directories( folder, error );
		const std::string path = ( folder / "frame_metrics.csv" ).u8string( );
		console_print( "[p2sr] metrics %s: %s\n", m_metrics->dump( path ) ? "written" : "write failed", path.c_str( ) );
	}

	// p2sr_performance, p2boost_enable's global A/B switch: 0 switches every
	// performance row off and remembers the values, 1 brings them back (or the
	// defaults). the rows themselves change, so the run-status badge follows.
	// a row whose fix didn't install keeps its value either way.
	void Fixes::set_performance( bool on ) {
		Client& client = *m_host.m_client;
		if( !on && !m_performance_off ) {
			for( std::size_t index = 0; index < feature_count; ++index )
				m_performance_saved[ index ] = client.feature( static_cast< feature_t >( index ) );
			m_performance_off = true;
		}

		const feature_values_t source = !on ? feature_values_t{ } : m_performance_off ? m_performance_saved
		                                                                              : default_features( );
		for( std::size_t index = 0; index < feature_count; ++index ) {
			const auto which = static_cast< feature_t >( index );
			if( performance_row( index ) && client.feature_available( which ) )
				client.set_feature( which, source[ index ] );
		}
		if( on )
			m_performance_off = false;
	}

	void Fixes::performance_command( const sdk::CCommand& command ) {
		Client& client = *m_host.m_client;
		if( command.ArgC( ) == 1 ) {
			bool any{ };
			for( std::size_t index = 0; index < feature_count; ++index )
				any = any || ( performance_row( index ) && client.feature_active( static_cast< feature_t >( index ) ) );
			console_print( "[p2sr] performance fixes %s (p2sr_performance 0|1)\n", any ? "on" : "off" );
			return;
		}

		bool on{ };
		if( !parse_toggle( command, on ) ) {
			console_print( "[p2sr] usage: p2sr_performance 0|1\n" );
			return;
		}

		set_performance( on );
		console_print( "[p2sr] performance fixes %s; run status %s\n", on ? "on" : "off", run_status_name( client.run_status( ) ) );
	}

	// p2sr_feature [name] [value]: list every row, or read or set one, as
	// p2boost_fix does for its fixes.
	void Fixes::feature_command( const sdk::CCommand& command ) {
		Client&    client    = *m_host.m_client;
		const auto print_row = [ this, &client ]( std::size_t index, bool described ) {
			const auto  which = static_cast< feature_t >( index );
			const char* state = !client.feature_available( which ) ? "unavailable"
			                    : client.feature_active( which )   ? "active"
			                    : client.feature( which )          ? "off in run mode"
			                                                       : "off";
			char        detail[ 160 ]{ };
			if( performance_row( index ) && client.feature_available( which ) )
				describe( which, detail, sizeof( detail ) );
			console_print( "[p2sr]   %-18s %4d  %-16s %s%s%s\n", feature_table[ index ].m_name, client.feature( which ), state,
			               run_status_name( feature_table[ index ].m_run_status ), detail[ 0 ] ? ", " : "", detail );
			if( described )
				console_print( "[p2sr]   %s (0..%d, default %d)\n", feature_table[ index ].m_help, feature_table[ index ].m_maximum,
				               feature_table[ index ].m_default );
		};

		if( command.ArgC( ) == 1 ) {
			for( std::size_t index = 0; index < feature_count; ++index )
				print_row( index, false );
			console_print( "[p2sr]   p2sr_feature <name> says what one does\n" );
			return;
		}

		const std::size_t index = find_feature( command.Arg( 1 ) );
		if( index == feature_count || command.ArgC( ) > 3 ) {
			console_print( "[p2sr] usage: p2sr_feature [name] [value]; run p2sr_feature for the list\n" );
			return;
		}

		if( command.ArgC( ) == 3 ) {
			int value{ };
			if( !parse_value( command.Arg( 2 ), value ) || value > feature_table[ index ].m_maximum ) {
				console_print( "[p2sr] usage: p2sr_feature %s <0..%d>\n", feature_table[ index ].m_name, feature_table[ index ].m_maximum );
				return;
			}
			if( !client.set_feature( static_cast< feature_t >( index ), value ) ) {
				console_print( "[p2sr] %s is unavailable on this build\n", feature_table[ index ].m_name );
				return;
			}

			// a performance row set by hand ends what p2sr_performance 0 remembered.
			if( performance_row( index ) )
				m_performance_off = false;
		}

		print_row( index, command.ArgC( ) == 2 );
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

		// mirror only the state the frame trace records. focus isn't known
		// to fixes/ (there is no os/ query for it), so it stays 0 in the trace.
		if( FrameMetrics* metrics = fixes->m_metrics.get( ) ) {
			const game_state_t& state = *event.m_state;
			metrics->set_simulating( state.m_map[ 0 ] && !state.m_loading && !state.m_paused );
			metrics->set_coop( state.m_coop_role != coop_role_t::none );
		}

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
	void Fixes::on_map_loaded( void* context, const map_loaded_event_t& ) {
		auto* fixes = static_cast< Fixes* >( context );
		if( !fixes->m_installed || fixes->m_hooks_removed )
			return;

		fixes->invalidate_render_caches( );
		fixes->enforce_render_threading( );
	}

	// p2boost's LevelShutdown: release map-owned state before Source begins
	// destroying its resources.
	void Fixes::on_level_end( void* context, const level_end_event_t& ) {
		auto* fixes = static_cast< Fixes* >( context );
		if( !fixes->m_installed || fixes->m_hooks_removed )
			return;

		if( FrameMetrics* metrics = fixes->m_metrics.get( ) ) {
			metrics->set_simulating( false );
			metrics->set_coop( false );
		}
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

	// the game quits: take every fix out while the modules it patches are
	// still loaded.
	void P2SR_THISCALL_HOOK Fixes::ClientShutdown( void* self P2SR_EDX ) {
		const client_void_fn_t original = m_original_client_shutdown.load( std::memory_order_acquire );
		Fixes*                 fixes    = m_instance;
		if( fixes && fixes->m_installed && !fixes->m_hooks_removed )
			fixes->remove_hooks( );

		if( original )
			original( self );
	}

	void P2SR_CDECL Fixes::FeatureCommand( const sdk::CCommand& command ) {
		Fixes* fixes = m_instance;
		if( fixes && fixes->m_host.m_client )
			fixes->feature_command( command );
	}

	void P2SR_CDECL Fixes::PerformanceCommand( const sdk::CCommand& command ) {
		Fixes* fixes = m_instance;
		if( fixes && fixes->m_host.m_client )
			fixes->performance_command( command );
	}

	void P2SR_CDECL Fixes::TraceCommand( const sdk::CCommand& command ) {
		Fixes* fixes = m_instance;
		if( !fixes )
			return;

		bool enabled{ };
		if( !parse_toggle( command, enabled ) ) {
			console_print( "[p2sr] usage: p2sr_trace 0|1\n" );
			return;
		}

		fixes->trace( enabled );
	}

}
