#include "tests.h"
#include "config.h"
#include "detour.h"
#include "dialogue_mute.h"
#include "engine_signatures.h"
#include "feature_table.h"
#include "fixes.h"
#include "fixes_signatures.h"
#include "visuals/help_text.h"
#include "visuals/hold_fov.h"
#include "json.h"
#include "loading/load_screen_delays.h"
#include "loading/load_trace.h"
#include "loading/load_uncap.h"
#include "pattern.h"
#include "settings/feature_settings.h"
#include "settings/settings_model.h"
#include "signature_patch.h"
#include "visuals/stock_cm_timer.h"
#include "fixes_test_support.h"

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <string>
#include <vector>

// ported from p2boost: every fix's pure algorithms (run everywhere) and each OS's signatures against bytes recorded
// from the game's builds (docs/re/fixes.md). a null signature is unavailable here, so only filled ones are checked.
namespace p2sr::tests {
	namespace {
		// a signature parses, and every byte the code reads at an offset into it
		// lies inside it.
		bool signature_holds( const char* signature, std::ptrdiff_t operand ) {
			if( !signature )
				return true;

			const pattern::bytes_t bytes = pattern::parse( signature );
			if( bytes.empty( ) )
				return false;

			return !operand || ( operand > 0 && static_cast< std::size_t >( operand ) + 4 <= bytes.size( ) );
		}

		// every signature parses and holds the operands read from it.
		bool operands_hold( const game::fixes_signatures_t& game ) {
			if( !signature_holds( game.frame_complete, 0 ) ||
			    !signature_holds( game.shadow_manager, game.xref_shadow_manager_object ) ||
			    !signature_holds( game.flashlight_models, game.xref_flashlight_models_global ) ||
			    !signature_holds( game.active_shadow_depth_call, 0 ) ||
			    !signature_holds( game.active_shadow_depth_list, 0 ) ||
			    !signature_holds( game.active_shadow_manager, game.xref_active_shadow_manager_global ) ||
			    !signature_holds( game.depth_slot_capacity, game.xref_depth_slot_capacity ) ||
			    !signature_holds( game.flashlight_bucket_flush, game.xref_flashlight_sort_ids_remove_all ) ||
			    !signature_holds( game.xinput_get_state_call, game.xref_xinput_get_state_pointer ) ||
			    !signature_holds( game.world_occluder_count, game.xref_world_brush_pointer ) ||
			    !signature_holds( game.occluded_renderables_call, game.xref_occluded_renderables_call + 1 ) ||
			    !signature_holds( game.occluded_renderables, 0 ) ||
			    !signature_holds( game.vgui_screen_draw_model, 0 ) ||
			    !signature_holds( game.current_view_id_store, game.xref_current_view_id ) ||
			    !signature_holds( game.view_render, 0 ) ||
			    !signature_holds( game.globals_frame, game.xref_globals_pointer ) ||
			    !signature_holds( game.split_view_player, game.xref_split_view_local_mask ) ||
			    !signature_holds( game.split_view_player, game.xref_split_view_remote_players ) ||
			    !signature_holds( game.materials_end_frame, 0 ) || !signature_holds( game.materials_begin_frame, 0 ) ||
			    !signature_holds( game.materials_queued_context_ctor, 0 ) ||
			    !signature_holds( game.materials_lock_render_data, 0 ) ||
			    !signature_holds( game.materials_memory_stack_init, 0 ) ||
			    !signature_holds( game.materials_memory_stack_term, 0 ) ||
			    !signature_holds( game.materials_force_single_threaded, 0 ) ||
			    !signature_holds( game.fov_layout_add, 0 ) || !signature_holds( game.fov_layout_remove, 0 ) ||
			    !signature_holds( game.fov_cvar_ref, game.xref_fov_cvar_ref ) ||
			    !signature_holds( game.fov_cvar_ref, game.xref_fov_cvar_name ) ||
			    !signature_holds( game.fov_write, game.xref_fov_write_ref ) )
				return false;

			return true;
		}

		// the frame limiter's two call sites have room for what replaces them.
		bool limiter_sites_hold( const game::fixes_signatures_t& game ) {
			// the frame-limiter call site is the whole clear it replaces (at
			// least the 5-byte call), and the host register is one of the eight.
			if( game.frame_complete &&
			    ( game.frame_complete_length < 5 ||
			      pattern::parse( game.frame_complete ).size( ) <
			          static_cast< std::size_t >( game.xref_frame_complete + game.frame_complete_length ) ||
			      game.frame_host_register % 4 != 0 ||
			      game.frame_host_register >= static_cast< std::ptrdiff_t >( sizeof( os::registers_t ) ) ) )
				return false;

			// the host frame call is a direct call (E8 rel32) inside its
			// signature, never wildcarded at the opcode.
			if( game.frame_host_call ) {
				const pattern::bytes_t call = pattern::parse( game.frame_host_call );
				const auto             at   = static_cast< std::size_t >( game.xref_frame_host_call );
				if( game.xref_frame_host_call < 0 || call.size( ) < at + 5 || call[ at ].m_wildcard ||
				    call[ at ].m_value != 0xe8 )
					return false;
			}

			return true;
		}

		// hold_fov's and hold_viewmodel_fov's entries come as whole sets and make a patch.
		bool fov_entries_hold( const game::fixes_signatures_t& game ) {
			// hold_fov's fields come as one set (the second copy only where
			// the update is inlined twice), and the call it swaps is the end
			// of fov_write, as many fixed bytes as the replacement.
			const bool fov = game.fov_layout_add && game.fov_cvar_ref && game.fov_write && game.fov_write_skip &&
			                 game.fov_search_length > 0;
			if( ( game.fov_layout_add || game.fov_layout_remove || game.fov_write ) && !fov )
				return false;

			std::vector< std::uint8_t > original, skip;

			if( game.fov_write && !cvar_write_patch( held_write( game, held_cvar_t::fov ), original, skip ) )
				return false;

			// hold_viewmodel_fov's come as one set too, only with hold_fov's
			// layout entries, and swap a fixed call as well.
			const bool viewmodel = game.viewmodel_fov_cvar_ref && game.viewmodel_fov_write &&
			                       game.viewmodel_fov_write_skip;
			if( ( game.viewmodel_fov_cvar_ref || game.viewmodel_fov_write ) && ( !viewmodel || !fov ) )
				return false;

			if( game.viewmodel_fov_write &&
			    ( !cvar_write_patch( held_write( game, held_cvar_t::viewmodel_fov ), original, skip ) ||
			      !signature_holds( game.viewmodel_fov_cvar_ref, game.xref_viewmodel_fov_cvar_ref ) ||
			      !signature_holds( game.viewmodel_fov_cvar_ref, game.xref_viewmodel_fov_cvar_name ) ||
			      !signature_holds( game.viewmodel_fov_write, game.xref_viewmodel_fov_write_ref ) ) )
				return false;

			return true;
		}

		// what the queued frames need comes as one set.
		bool queued_frames_hold( const game::fixes_signatures_t& game ) {
			// the queued frames need a complete layout, the constructor signature where the build doesn't create its
			// contexts through CreateRenderContext, and the OS functions as one set (kernel32's for MSVC, TLS and
			// tier0's for GCC).
			if( game.materials_end_frame ) {
				const material_system::layout_t* layout = game::portal2_engine_signatures( ).materials_layout;
				if( !layout || !material_system::complete( *layout ) || !game.thread_module )
					return false;

				if( !layout->vmt_materials_create_context && !game.materials_queued_context_ctor )
					return false;

				const bool msvc_functions = game.tls_get_value_export && game.tls_set_value_export &&
				                            game.wait_for_object_export;

				const bool gcc_functions = game.tls_address_export && game.event_wait_export && game.mem_alloc_export;
				if( layout->build == material_system::build_t::gcc ? !gcc_functions : !msvc_functions )
					return false;
			}

			// the ring needs the ForceSingleThreaded detour, whose moved bytes
			// fit the detour and lie inside the signature.
			const std::size_t prologue = game.materials_force_single_threaded_prologue;

			if( game.materials_end_frame &&
			    ( !game.materials_force_single_threaded || prologue < Detour::min_prologue ||
			      prologue > Detour::max_prologue ||
			      pattern::parse( game.materials_force_single_threaded ).size( ) < prologue ) )
				return false;

			return true;
		}

		// the shape of every fix signature: a null one is unavailable on this
		// OS, a filled one must parse and hold the operands read from it, and
		// a whole OS without any (Linux) reports the fixes unsupported.
		bool test_fix_signatures( ) {
			// a null signature is unavailable on this OS; a filled one must hold up.
			const game::fixes_signatures_t& game = game::portal2_fixes_signatures( );

			return operands_hold( game ) && limiter_sites_hold( game ) && fov_entries_hold( game ) &&
			       queued_frames_hold( game );
		}

		// the fixes report nothing available before they installed, the way a
		// Linux build (or a failed engine bridge) leaves them.
		bool test_fixes_unavailable_before_install( ) {
			Fixes fixes;

			// no feature is available.
			for( std::size_t index = 0; index < feature_count; ++index ) {
				if( fixes.available( static_cast< feature_t >( index ) ) )
					return false;
			}

			// display hooks that attach before the fixes install wait: nothing
			// registers on them, and giving them back is safe.
			test_display_t display;
			fixes.attach_display( &display );
			fixes.release_display( );

			if( display.listeners( ) != 0 || fixes.available( feature_t::partner_view_fps ) )
				return false;

			// applying any state to fixes that never installed is a safe no-op.
			fixes.apply( default_features( ) );
			fixes.invalidate_render_caches( );
			char detail[ 64 ]{ 'x' };
			fixes.describe( feature_t::frame_limiter, detail, sizeof( detail ) );

			return !fixes.installed( ) && fixes.problem_count( ) == 0 && detail[ 0 ] == '\0';
		}

		// the p2boost performance rows the client keeps, in its order, then the rows added after them: all allowed in
		// runs and in the performance group.
		bool test_performance_rows( ) {
			const feature_t rows[]{
			    feature_t::frame_limiter,    feature_t::shadow_cache,       feature_t::multicore,
			    feature_t::flashlight_flush, feature_t::xinput_throttle,    feature_t::occlusion_skip,
			    feature_t::vgui_shadow_skip, feature_t::shadow_depth_reuse, feature_t::partner_view_fps,
			    feature_t::shadow_depth_fps, feature_t::frame_queue_depth,  feature_t::load_screen_delays,
			    feature_t::load_uncap,       feature_t::low_latency,        feature_t::raw_mouse_thread };

			// no other row is in the group, and the old eleven stay in their places.
			std::size_t count = 0;

			for( std::size_t index = 0; index < feature_count; ++index ) {
				if( feature_table[ index ].m_group == feature_group_t::performance )
					++count;
			}

			for( const feature_t row : rows ) {
				if( feature_info( row ).m_group != feature_group_t::performance ||
				    feature_info( row ).m_run_status != run_status_t::allowed )
					return false;
			}

			return count == std::size( rows ) && static_cast< std::size_t >( feature_t::frame_queue_depth ) -
			                                             static_cast< std::size_t >( feature_t::frame_limiter ) ==
			                                         10;
		}

		// what the stock timer's row told the client.
		struct timer_client_t {
			int value{ -1 };
			int applied{ };
		};

		// keeps the stock timer row's value and counts the switches.
		void apply_stock_timer( void* context, feature_t which, int value, bool ) {
			if( which != feature_t::stock_cm_timer )
				return;

			auto& self = *static_cast< timer_client_t* >( context );
			self.value = value;
			++self.applied;
		}

		// off at first, and each switch reaches the client.
		bool stock_timer_switches( Config& config, settings::FeatureSettings& rows, const timer_client_t& client ) {
			// the row as it appears.
			const setting_id_t    setting = config.find( "feature_stock_cm_timer" );
			const setting_info_t* info    = config.info( setting );
			if( !( info && info->m_type == setting_type_t::toggle && std::strcmp( info->m_section, "Timer" ) == 0 &&
			       std::strcmp( info->m_label, "Game's challenge mode timer" ) == 0 && !config.toggle( setting ) &&
			       client.value == 0 && client.applied == 1 ) )
				return false;

			// on and off again.
			settings::SettingsModel model( config );
			model.set_row_state( &settings::FeatureSettings::row_state, &rows );

			return model.toggle( setting ) && config.toggle( setting ) && client.value == 1 &&
			       model.toggle( setting ) && !config.toggle( setting ) && client.value == 0 && client.applied == 3;
		}

		// the settings row, against a client of its own.
		bool stock_timer_row_switches( ) {
			timer_client_t client;

			settings::FeatureSettings::sources_t sources = row_sources( &client, &apply_stock_timer );
			sources.m_mode                               = &in_a_run;

			Config                    config;
			settings::FeatureSettings rows;
			const bool held = rows.install( config, sources ) && stock_timer_switches( config, rows, client );

			rows.remove( );
			return held;
		}

		// the signature against both clients (docs/re/cm_hud.md). the row is off by default, under Timer; switching it
		// reaches the client, and the hooked test keeps the game's yes only while it is on.
		bool test_stock_cm_timer( ) {
			const game::fixes_signatures_t& game = game::portal2_fixes_signatures( );

			// CHUDChallengeStats::ShouldDraw, 0x103b1b40, whole.
			static constexpr std::uint8_t should_draw[]{ 0x56, 0x8b, 0xf1, 0xe8, 0x68, 0xfe, 0xff, 0xff,
			                                             0x84, 0xc0, 0x74, 0x08, 0x8b, 0xce, 0x5e, 0xe9,
			                                             0x5c, 0xea, 0xd7, 0xff, 0x32, 0xc0, 0x5e, 0xc3 };

			// client.so: CHUDChallengeStats::ShouldDraw at 0xd26100 and the 4
			// bytes after it.
			static constexpr std::uint8_t linux_should_draw[]{
			    0x53, 0x83, 0xec, 0x14, 0x8b, 0x5c, 0x24, 0x1c, 0x53, 0xe8, 0x12, 0xfa, 0xff, 0xff, 0x83, 0xc4, 0x10,
			    0x84, 0xc0, 0x75, 0x0b, 0x83, 0xc4, 0x08, 0x31, 0xc0, 0x5b, 0xc3, 0x8d, 0x74, 0x26, 0x00, 0x89, 0x5c,
			    0x24, 0x10, 0x83, 0xc4, 0x08, 0x5b, 0xe9, 0xd3, 0x3e, 0xdf, 0xff, 0x66, 0x90, 0x90, 0xb8 };

			// exactly one OS's bytes match.
			if( matches_recorded( game.cm_stats_should_draw, should_draw, sizeof( should_draw ) ) ==
			    matches_recorded( game.cm_stats_should_draw, linux_should_draw, sizeof( linux_should_draw ) ) )
				return false;

			// the row: off by default, a fix.
			const auto  index = static_cast< std::size_t >( feature_t::stock_cm_timer );
			const auto& row   = feature_info( feature_t::stock_cm_timer );
			if( row.m_default != 0 || row.m_maximum != 1 || row.m_run_status != run_status_t::allowed ||
			    row.m_group != feature_group_t::client || !fixes_row( index ) || default_features( )[ index ] != 0 )
				return false;

			// drawn only when the game says yes and the row is on.
			if( StockCmTimer::draws( false, true ) || !StockCmTimer::draws( true, true ) ||
			    StockCmTimer::draws( true, false ) || StockCmTimer::draws( false, false ) )
				return false;

			return stock_timer_row_switches( );
		}

		// the help format's patch, on a copy of the game's text: a long description prints whole, a short one as
		// before, and the bytes come back.
		bool test_help_text( ) {
			const game::fixes_signatures_t& game = game::portal2_fixes_signatures( );
			static constexpr char           stock[]{ "%-80s - %.80s\n" };
			char                            format[ sizeof( stock ) ];
			std::memcpy( format, stock, sizeof( stock ) );
			std::vector< std::uint8_t > original, patched;

			if( !matches_recorded( game.help_format, reinterpret_cast< const std::uint8_t* >( format ),
			                       sizeof( format ) ) ||
			    !signature_patch( game.help_format, game.help_format_text, game.help_format_full, original, patched ) )
				return false;

			// patched: a short line prints as before, a long one whole.
			const std::string long_help( 200, 'x' );
			char              before[ 400 ], after[ 400 ];
			std::snprintf( before, sizeof( before ), format, "\"sv_cheats\" = \"0\"", "Allow cheats on server" );
			BytePatch patch;

			if( !patch.install( format + game.help_format_text, original, patched ) )
				return false;

			std::snprintf( after, sizeof( after ), format, "\"sv_cheats\" = \"0\"", "Allow cheats on server" );

			if( std::strcmp( before, after ) != 0 )
				return false;

			std::snprintf( after, sizeof( after ), format, "name", long_help.c_str( ) );

			if( std::string{ after } != "name" + std::string( 76, ' ' ) + " - " + long_help + "\n" )
				return false;

			// the bytes come back; outside the game nothing installs.
			HelpText fix;
			return patch.remove( ) && std::memcmp( format, stock, sizeof( stock ) ) == 0 &&
			       !fix.install( portal2_modules_t{ } );
		}

		bool test_dialogue_mute_row( ) {
			// off by default, allowed in runs, a fix, listed; its groups are srconfigs' six.
			const auto& row = feature_info( feature_t::dialogue_mute );
			return row.m_default == 0 && row.m_maximum == 1 && row.m_run_status == run_status_t::allowed &&
			       row.m_group == feature_group_t::client &&
			       fixes_row( static_cast< std::size_t >( feature_t::dialogue_mute ) ) &&
			       settings::FeatureSettings::listed( feature_t::dialogue_mute ) &&
			       dialogue_mute::mixgroup_count == 6 && std::strcmp( dialogue_mute::mixgroups[ 1 ], "gladosVO" ) == 0;
		}

		// a marked load with the CM timer landing after level_start.
		bool marked_load_traced( LoadTrace& trace ) {
			// the old level runs on to 402 in the frames before the load
			// begins; the load itself adds none.
			trace.mark( 1000.0, 400 );
			trace.frame( 402, false );
			trace.frame( 402, true );
			trace.level_end( 1010.0, 402 );
			trace.frame( 0, true );

			// the map loads, the level starts, the CM timer lands once.
			trace.map_loaded( 1500.0, "sp_a1_intro3", 3 );
			trace.frame( 3, false );
			trace.level_start( 1800.0, 12 );
			trace.frame( 12, false );
			trace.cm_timer_start( 14 );
			trace.cm_timer_start( 99 );

			// one record: its times, ticks, map and printed line.
			if( trace.count( ) != 1 || trace.finished( ) != 1 )
				return false;

			const load_record_t& first = trace.record( 0 );
			if( !first.m_marked || first.m_level_end_ms != 10.0 || first.m_map_loaded_ms != 500.0 ||
			    first.m_level_start_ms != 800.0 )
				return false;

			if( first.m_frames != 4 || first.m_map_loaded_tick != 3 || first.m_level_start_tick != 12 ||
			    first.m_cm_start_tick != 14 || first.m_load_tick != 402 )
				return false;

			if( std::strcmp( first.m_map, "sp_a1_intro3" ) != 0 )
				return false;

			char line[ 256 ];
			format_load_record( first, 1, line, sizeof( line ) );

			if( std::strcmp( line, "load 1 sp_a1_intro3: total 800.0 ms, level_end 10.0, map_loaded 500.0, frames 4, "
			                       "ticks 3 12, cm_start 14, old level ticks 400 402, load began at 402" ) != 0 )
				return false;

			return true;
		}

		// without a mark the level shutting down starts the clock.
		bool unmarked_load_traced( LoadTrace& trace ) {
			char line[ 256 ];

			// a level_start without a load in progress is not a load.
			trace.level_start( 1900.0, 20 );

			if( trace.finished( ) != 1 )
				return false;

			// unmarked: the level shutting down starts the clock.
			trace.level_end( 2000.0, 77 );
			trace.map_loaded( 2250.0, "sp_a1_intro4", 0 );
			trace.level_start( 2400.0, 5 );

			const load_record_t& second = trace.record( 1 );
			if( second.m_marked || second.m_level_end_ms != 0.0 || second.m_level_start_ms != 400.0 ||
			    second.m_cm_start_tick != -1 || second.m_start_tick != -1 || second.m_level_end_tick != 77 ||
			    second.m_load_tick != -1 )
				return false;

			format_load_record( second, 2, line, sizeof( line ) );

			if( !std::strstr( line, ", unmarked" ) )
				return false;

			return true;
		}

		// a level that shuts down before any frame loads begins the load there.
		bool early_shutdown_traced( LoadTrace& trace ) {
			trace.mark( 2500.0, 90 );
			trace.frame( 92, false );
			trace.level_end( 2510.0, 92 );
			trace.frame( 0, true );
			trace.map_loaded( 2600.0, "sp_a1_intro4", 0 );
			trace.level_start( 2700.0, 94 );

			if( trace.record( 2 ).m_load_tick != 92 )
				return false;

			return true;
		}

		// the ring keeps only the newest records.
		bool load_ring_keeps_newest( LoadTrace& trace ) {
			for( int load = 0; load < 40; ++load ) {
				trace.mark( 3000.0 + load, 0 );
				trace.map_loaded( 3000.5 + load, "x", 0 );
				trace.level_start( 3001.0 + load, load );
			}

			if( trace.count( ) != LoadTrace::max_records || trace.finished( ) != 43 ||
			    trace.record( LoadTrace::max_records - 1 ).m_level_start_tick != 39 )
				return false;

			trace.clear( );
			return trace.count( ) == 0 && trace.finished( ) == 0;
		}

		// what the load trace records, over several loads.
		bool test_load_trace( ) {
			LoadTrace trace;

			// one trace through a marked load, unmarked ones, and more loads than it keeps.
			return marked_load_traced( trace ) && unmarked_load_traced( trace ) && early_shutdown_traced( trace ) &&
			       load_ring_keeps_newest( trace );
		}

		// the loading screen cvars come as complete console lines.
		bool test_load_screen_delays( ) {
			char line[ 48 ];

			if( !format_cvar_command( "ui_loadingscreen_fadein_time", "0", line, sizeof( line ) ) ||
			    std::strcmp( line, "ui_loadingscreen_fadein_time 0" ) != 0 )
				return false;

			return !format_cvar_command( "ui_loadingscreen_mintransition_time", "1.000000", line, 20 ) &&
			       load_screen_delay_count == 3;
		}

		// load_uncap: lifted while a load runs, the player's exact value
		// back when it ends, the row goes off or something else set fps_max.
		bool test_load_uncap( ) {
			using action = load_uncap_action_t;
			if( load_uncap_step( false, true, true, false ) != action::lift ||
			    load_uncap_step( false, true, false, false ) != action::none ||
			    load_uncap_step( false, false, true, false ) != action::none ||
			    load_uncap_step( false, true, true, true ) != action::none )
				return false;

			// lifted: kept through the load, back at its end or with the row off.
			if( load_uncap_step( true, true, true, false ) != action::none ||
			    load_uncap_step( true, true, false, false ) != action::restore ||
			    load_uncap_step( true, false, true, false ) != action::restore ||
			    load_uncap_step( true, true, true, true ) != action::none )
				return false;

			// the exact text comes back, once.
			LoadUncapValue value;

			if( value.restore( 0.0f ) || !value.lift( "300.5", 300.5f ) || !value.lifted( ) || value.lift( "1", 1.0f ) )
				return false;

			const char* back = value.restore( 0.0f );
			if( !back || std::strcmp( back, "300.5" ) != 0 || value.lifted( ) || value.restore( 0.0f ) )
				return false;

			// already uncapped: nothing to lift. set by someone else meanwhile:
			// theirs stays. a value that doesn't fit is never lifted.
			if( value.lift( "0", 0.0f ) || value.lifted( ) || !value.lift( "60", 60.0f ) || value.restore( 144.0f ) ||
			    value.lifted( ) )
				return false;

			return !value.lift( "this text is far too long to be an fps_max value", 1.0f ) && !value.lifted( );
		}

		constexpr test_t tests[]{
		    { "fixes_load_trace", test_load_trace },
		    { "fixes_load_uncap", test_load_uncap },
		    { "fixes_load_screen_delays", test_load_screen_delays },
		    { "fixes_signatures", test_fix_signatures },
		    { "fixes_unavailable_before_install", test_fixes_unavailable_before_install },
		    { "fixes_performance_rows", test_performance_rows },
		    { "fixes_stock_cm_timer", test_stock_cm_timer },
		    { "fixes_help_text", test_help_text },
		    { "fixes_dialogue_mute_row", test_dialogue_mute_row },
		};
	}

	test_table_t fixes_tests( ) noexcept {
		return make_table( tests );
	}
}
