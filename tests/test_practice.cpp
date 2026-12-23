#include "config.h"
#include "config_file.h"
#include "events.h"
#include "practice/practice.h"
#include "practice/practice_logic.h"
#include "recorded_partner/recorded_partner.h"
#include "recorded_partner/test_drive.h"
#include "recorded_partner/view_check.h"
#include "settings/settings_layout.h"
#include "settings/settings_model.h"
#include "test_demo_files.h"
#include "test_support.h"
#include "tests.h"
#include "text.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <iterator>
#include <string>
#include <system_error>
#include <thread>
#include <vector>

namespace p2sr::tests {
	namespace {
		using namespace practice;

		player_state_t player_at( float x, float y, float z ) {
			player_state_t player{ };
			player.m_position = { x, y, z };
			player.m_angles   = { 10, 20, 0 };
			player.m_velocity = { 1, 2, 3 };

			return player;
		}

		bool test_bookmarks( ) {
			Bookmarks   bookmarks;
			std::size_t slot  = 0;
			const bool  saved = bookmarks.save( 1, "sp_a1_intro3", player_at( 1, 2, 3 ) ) &&
			                   !bookmarks.save( 0, "sp_a1_intro3", { } ) &&
			                   !bookmarks.save( bookmark_slots + 1, "sp_a1_intro3", { } ) &&
			                   !bookmarks.save( 2, "", { } );
			const bookmark_t* found = bookmarks.find( 1, "sp_a1_intro3" );
			const bool        kept  = found && found->m_position.m_x == 1 && found->m_angles.m_y == 20 &&
			                  found->m_velocity.m_z == 3;

			// a bookmark belongs to its map; an empty slot has none.
			const bool other = !bookmarks.find( 1, "sp_a1_intro4" ) && !bookmarks.find( 2, "sp_a1_intro3" );
			bookmarks.clear( );
			const bool cleared = !bookmarks.find( 1, "sp_a1_intro3" );

			return saved && kept && other && cleared && parse_slot( "9", slot ) && slot == 9 &&
			       !parse_slot( "0", slot ) && !parse_slot( "10", slot ) && !parse_slot( "x", slot );
		}

		// a pass: from the start tick to the frame that reaches the end; then the loop goes on.
		bool test_segment_loop( ) {
			segment_t segment{ };
			segment.m_end = { 100, 0, 0 };
			SegmentLoop loop;

			std::int32_t ticks = 0;
			if( loop.frame( { 100, 0, 0 }, 10, ticks ) )
				return false;  // not running

			loop.start( segment, 100 );
			const bool far  = !loop.frame( { 0, 0, 0 }, 130, ticks );
			const bool same = !loop.frame( { 100, 0, 0 }, 100, ticks );  // no time has passed yet
			const bool done = loop.frame( { 90, 20, 0 }, 160, ticks ) && ticks == 60;
			loop.restart( 200 );
			const bool again  = loop.frame( { 100, 0, 30 }, 245, ticks ) && ticks == 45;
			const bool radius = !reached_end( segment, { 100 + segment_end_radius + 1, 0, 0 } );

			// a zone end: inside its box only; a zone start stands on its floor.
			segment_t zoned{ };
			zoned.m_end_is_zone   = true;
			zoned.m_zone.m_center = { 0, 0, 64 };
			zoned.m_zone.m_size   = { 64, 64, 128 };
			const vector_t floor  = zone_floor( zoned.m_zone );
			const bool     zone   = reached_end( zoned, { 10, -10, 64 } ) && !reached_end( zoned, { 40, 0, 64 } ) &&
			                  std::fabs( floor.m_z - 1.0f ) < 0.001f;
			loop.stop( );

			return far && same && done && again && radius && zone && !loop.running( );
		}

		// leaving practice: noclip off first, then the game's values from before the first change.
		bool test_restore( ) {
			Restore restore;
			char    commands[ Restore::max_commands ][ Restore::command_length ];

			if( restore.take_commands( commands ) != 0 )
				return false;

			restore.remember( 0, 1.0f );
			restore.remember( 1, 0.5f );  // already changed: the first values stay
			restore.set_noclip( true );
			const std::size_t count = restore.take_commands( commands );
			const bool        order = count == 3 && std::strcmp( commands[ 0 ], "noclip 0" ) == 0 &&
			                   std::strcmp( commands[ 1 ], "host_timescale 1.000" ) == 0 &&
			                   std::strcmp( commands[ 2 ], "sv_cheats 0" ) == 0;
			float value = 0;

			return order && restore.take_commands( commands ) == 0 && parse_timescale( "0.5", value ) &&
			       value == 0.5f && !parse_timescale( "0", value ) && !parse_timescale( "11", value ) &&
			       !parse_timescale( "fast", value );
		}

		// the engine and client the tools see.
		struct fake_engine_t {
			std::vector< std::string > m_commands;
			std::vector< vector_t >    m_teleports;
			std::vector< std::string > m_toasts;
			std::vector< std::string > m_lines;
			float                      m_cheats{ };
			float                      m_timescale{ 1.0f };
			run_mode_t                 m_mode{ run_mode_t::run };
			bool                       m_rows{ true };
			bool                       m_splitscreen{ };
			game_state_t               m_state{ };

			// a coop guest's bookmarks: why its host can't take one,
			// the loads it sent, and the host's moves of its guest.
			const char*             m_host_problem{ };
			std::vector< vector_t > m_asked;
			std::vector< vector_t > m_guest_moves;

			bool said( const char* text ) const {
				for( const std::string& line : m_lines ) {
					if( line.find( text ) != std::string::npos )
						return true;
				}

				return false;
			}
		};

		void collect( void* context, const char* line ) {
			static_cast< fake_engine_t* >( context )->m_lines.emplace_back( line );
		}

		practice_sources_t fake_sources( fake_engine_t& engine, Events& events, Config& config ) {
			practice_sources_t sources{ };
			sources.m_events    = &events;
			sources.m_config    = &config;
			sources.m_state     = &engine.m_state;
			sources.m_user_data = "";
			sources.m_context   = &engine;
			sources.m_run       = []( void* context, const char* command ) {
                static_cast< fake_engine_t* >( context )->m_commands.emplace_back( command );
                return true;
			};

			sources.m_teleport = []( void* context, const vector_t* position, const vector_t*, const vector_t* ) {
				static_cast< fake_engine_t* >( context )->m_teleports.push_back( position ? *position : vector_t{ } );
				return true;
			};

			sources.m_cvar = []( void* context, const char* name, float& value ) {
				auto& engine = *static_cast< fake_engine_t* >( context );
				value        = std::strcmp( name, "sv_cheats" ) == 0 ? engine.m_cheats : engine.m_timescale;

				return true;
			};

			sources.m_toast = []( void* context, const char* text ) {
				static_cast< fake_engine_t* >( context )->m_toasts.emplace_back( text );
			};

			sources.m_mode = []( void* context ) { return static_cast< fake_engine_t* >( context )->m_mode; };
			sources.m_row = []( void* context, feature_t ) { return static_cast< fake_engine_t* >( context )->m_rows; };

			return sources;
		}

		// run mode refuses; practice mode saves and loads through the teleport;
		// a coop guest and a switched-off row refuse with a reason.
		bool test_practice_bookmarks( ) {
			fake_engine_t engine;
			Events        events;
			Config        config;
			copy_text( engine.m_state.m_map, sizeof( engine.m_state.m_map ), "sp_a1_intro3" );
			engine.m_state.m_player = player_at( 5, 6, 7 );
			Practice practice;

			if( !practice.install( fake_sources( engine, events, config ) ) )
				return false;

			const char* save[ 3 ]{ "p2sr_bookmark", "save", "2" };
			const char* load[ 3 ]{ "p2sr_bookmark", "load", "2" };
			practice.bookmark( 3, save, &collect, &engine );
			practice.bookmark( 3, load, &collect, &engine );
			const bool run = engine.m_teleports.empty( );

			engine.m_mode = run_mode_t::practice;
			practice.bookmark( 3, save, &collect, &engine );
			engine.m_state.m_player = player_at( 50, 60, 70 );
			practice.bookmark( 3, load, &collect, &engine );
			const bool loaded = engine.m_teleports.size( ) == 1 && engine.m_teleports[ 0 ].m_x == 5 &&
			                    engine.said( "bookmark 2 loaded" );

			engine.m_state.m_coop_role = coop_role_t::guest;
			practice.bookmark( 3, load, &collect, &engine );
			const bool guest           = engine.m_teleports.size( ) == 1 && engine.said( "coop guest" );
			engine.m_state.m_coop_role = coop_role_t::none;
			engine.m_rows              = false;
			practice.bookmark( 3, load, &collect, &engine );
			const bool off = engine.m_teleports.size( ) == 1 &&
			                 engine.said( "switched off or couldn't start in this game session" );
			practice.remove( );

			return run && loaded && guest && off;
		}

		// the row a toggle shows, by its setting's name.
		const settings::row_t* tool_row( settings::SettingsModel& model, const char* name, const Config& config ) {
			const setting_id_t setting = config.find( name );
			model.show_page( settings::session_page_id );

			for( std::size_t index = 0; index < *model.row_count( ); ++index ) {
				if( model.rows( )[ index ].m_id == static_cast< std::int32_t >( setting ) )
					return &model.rows( )[ index ];
			}

			return nullptr;
		}

		// #1102: the Session settings rows of noclip, timescale, bookmarks,
		// savestates and custom EHM do what the binds do, through the same
		// Practice actions, and show what a bind did.
		bool test_practice_tool_rows( ) {
			fake_engine_t engine;
			Events        events;
			Config        config;
			copy_text( engine.m_state.m_map, sizeof( engine.m_state.m_map ), "sp_a1_intro3" );
			engine.m_state.m_player    = player_at( 5, 6, 7 );
			engine.m_mode              = run_mode_t::practice;
			engine.m_cheats            = 1;
			practice_sources_t sources = fake_sources( engine, events, config );
			sources.m_instant          = []( void* context, bool load, std::size_t slot ) {
                static_cast< fake_engine_t* >( context )->m_commands.emplace_back(
                    ( load ? "instant load " : "instant save " ) + std::to_string( slot ) );

                return true;
			};

			Practice practice;

			if( !practice.install( sources ) )
				return false;

			settings::SettingsModel model( config, true );
			settings::row_tool_t    noclip{ practice::noclip_row_setting };
			noclip.m_state = []( void* context ) { return static_cast< Practice* >( context )->noclipping( ); };
			noclip.m_act   = []( void* context, std::int32_t ) {
                static_cast< Practice* >( context )->action( "noclip" );
			};

			settings::row_tool_t timescale{ practice::timescale_row_setting };
			timescale.m_state = []( void* context ) { return static_cast< Practice* >( context )->timescaled( ); };
			timescale.m_act   = []( void* context, std::int32_t ) {
                static_cast< Practice* >( context )->action( "timescale" );
			};

			settings::row_tool_t bookmarks{
			    practice::bookmark_slot_setting,     nullptr, nullptr, nullptr, { "save", "export" },
			    { "Save bookmark", "Load bookmark" } };
			bookmarks.m_act = []( void* context, std::int32_t action ) {
				static_cast< Practice* >( context )->action( action == 0 ? "save_bookmark" : "load_bookmark" );
			};

			settings::row_tool_t savestates{
			    practice::savestate_slot_setting,      nullptr, nullptr, nullptr, { "save", "export" },
			    { "Save savestate", "Load savestate" } };
			savestates.m_act = []( void* context, std::int32_t action ) {
				static_cast< Practice* >( context )->action( action == 0 ? "save_savestate" : "load_savestate" );
			};

			settings::row_tool_t loop{ practice::loop_row_setting };
			loop.m_state = []( void* context ) { return static_cast< Practice* >( context )->looping( ); };
			loop.m_act   = []( void* context, std::int32_t ) {
                static_cast< Practice* >( context )->action( "loop_splits" );
			};

			settings::row_tool_t serial{ practice::ehm_serial_setting, nullptr, nullptr, nullptr, { "check" },
			                             { "Set slot serial" } };
			serial.m_act = []( void* context, std::int32_t ) {
				static_cast< Practice* >( context )->action( "slot_serial" );
			};

			for( settings::row_tool_t* tool : { &noclip, &timescale, &bookmarks, &savestates, &loop, &serial } ) {
				tool->m_context = &practice;
				if( !( model.set_row_tool( *tool ) ) )
					return false;
			}

			const setting_id_t noclip_row    = config.find( practice::noclip_row_setting );
			const setting_id_t timescale_row = config.find( practice::timescale_row_setting );
			const setting_id_t slot_row      = config.find( practice::bookmark_slot_setting );

			// noclip: the row runs the bind's commands and shows it on; the
			// bind switches it off and the row follows.
			const settings::row_t* row = tool_row( model, practice::noclip_row_setting, config );
			if( !( row && row->m_tool && !row->m_on && row->m_actions == 0 ) )
				return false;

			if( !( model.toggle( noclip_row ) && engine.m_commands == std::vector< std::string >{ "noclip 1" } &&
			       practice.noclipping( ) ) )
				return false;

			row = tool_row( model, practice::noclip_row_setting, config );
			if( !( row && row->m_on && !row->m_changed && !model.tools_changed( ) ) )
				return false;

			if( !( practice.action( "noclip" ) && !practice.noclipping( ) && model.tools_changed( ) ) )
				return false;

			model.rebuild( );
			row = tool_row( model, practice::noclip_row_setting, config );
			if( !( row && !row->m_on && config.saved( noclip_row ) == 0.0 ) )
				return false;

			// timescale: the row switches to the practice timescale and back,
			// and shows the game's speed whoever set it.
			engine.m_commands.clear( );
			if( !( model.toggle( timescale_row ) &&
			       engine.m_commands == std::vector< std::string >{ "host_timescale 0.500" } ) )
				return false;

			engine.m_timescale = 0.5f;
			if( !( model.tools_changed( ) ) )
				return false;

			model.rebuild( );
			row = tool_row( model, practice::timescale_row_setting, config );
			if( !( row && row->m_on && model.on( timescale_row ) ) )
				return false;

			if( !( practice.action( "timescale" ) && engine.m_commands.back( ) == "host_timescale 1.000" ) )
				return false;

			engine.m_timescale = 1.0f;
			if( !( model.tools_changed( ) ) )
				return false;

			// bookmarks: Save and Load beside the slot row, as the binds.
			row = tool_row( model, practice::bookmark_slot_setting, config );
			if( !( row && row->m_actions == 2 &&
			       std::strcmp( row->m_action_icon0, "/p2sr/theme/icons/save.tga" ) == 0 &&
			       std::strcmp( row->m_action_tip1, "Load bookmark" ) == 0 ) )
				return false;

			if( !( model.act( slot_row, 0 ) ) )
				return false;

			engine.m_state.m_player = player_at( 50, 60, 70 );
			if( !( model.act( slot_row, 1 ) && engine.m_teleports.size( ) == 1 && engine.m_teleports[ 0 ].m_x == 5 ) )
				return false;

			// a slot row's own value still steps, and it keeps its Reset.
			if( !( model.step( slot_row, 1.0 ) && config.integer( slot_row ) == 2 &&
			       model.changed_from_default( slot_row ) && !model.act( slot_row, 2 ) ) )
				return false;

			// savestates: Save and Load save and load the slot.
			const setting_id_t savestate_row = config.find( practice::savestate_slot_setting );
			if( !( model.act( savestate_row, 0 ) && engine.m_commands.back( ) == "instant save 1" ) )
				return false;

			// segment loop: the row shows what the bind does; without split
			// zones on this map both refuse and the row stays off.
			const setting_id_t loop_row = config.find( practice::loop_row_setting );
			if( !( model.toggle( loop_row ) && !practice.looping( ) && !model.on( loop_row ) &&
			       practice.action( "loop_splits" ) && !model.tools_changed( ) ) )
				return false;

			// custom EHM: Set beside the serial, the bind's command.
			if( !( model.act( config.find( practice::ehm_serial_setting ), 0 ) &&
			       engine.m_commands.back( ) == "p2sr_slot_serial 0 16384" &&
			       !model.act( config.find( practice::ehm_serial_setting ), 1 ) ) )
				return false;

			// Run mode refuses the rows as it does the binds.
			events.dispatch( mode_changed_event_t{ run_mode_t::run, run_mode_t::practice } );
			engine.m_mode = run_mode_t::run;
			engine.m_commands.clear( );
			model.toggle( noclip_row );
			if( !( engine.m_commands.empty( ) && !practice.noclipping( ) ) )
				return false;

			practice.remove( );

			return true;
		}

		// #1040: a coop guest's bookmarks go through its P2SR host. the guest
		// keeps its own spots and sends a load, refusing with the reason
		// when its host can't take one; the host moves the guest's player
		// only in Practice mode, with its bookmarks and its Guest bookmarks
		// row on, in a map.
		bool test_practice_guest_bookmarks( ) {
			fake_engine_t engine;
			Events        events;
			Config        config;
			copy_text( engine.m_state.m_map, sizeof( engine.m_state.m_map ), "mp_coop_doors" );
			engine.m_state.m_coop_role = coop_role_t::guest;
			engine.m_state.m_player    = player_at( 5, 6, 7 );
			engine.m_mode              = run_mode_t::practice;
			practice_sources_t sources = fake_sources( engine, events, config );
			sources.m_host_problem     = []( void* context ) {
                return static_cast< fake_engine_t* >( context )->m_host_problem;
			};

			sources.m_ask_host = []( void* context, const bookmark_t& bookmark ) {
				static_cast< fake_engine_t* >( context )->m_asked.push_back( bookmark.m_position );
				return true;
			};

			sources.m_teleport_guest = []( void* context, const vector_t* position, const vector_t*, const vector_t* ) {
				static_cast< fake_engine_t* >( context )->m_guest_moves.push_back( position ? *position : vector_t{ } );
				return true;
			};

			Practice practice;

			if( !practice.install( sources ) )
				return false;

			const char* save[ 3 ]{ "p2sr_bookmark", "save", "1" };
			const char* load[ 3 ]{ "p2sr_bookmark", "load", "1" };

			// a host that can't take them: unavailable, with its reason.
			engine.m_host_problem = "your host doesn't run P2SR";
			practice.bookmark( 3, save, &collect, &engine );
			const bool no_host = engine.said( "unavailable on a coop guest: your host doesn't run P2SR" ) &&
			                     engine.m_asked.empty( );

			// a P2SR host: the guest saves here and its load goes to the host.
			engine.m_host_problem = nullptr;
			engine.m_lines.clear( );
			practice.bookmark( 3, save, &collect, &engine );
			engine.m_state.m_player = player_at( 50, 60, 70 );
			practice.bookmark( 3, load, &collect, &engine );
			const bool asked = engine.said( "bookmark 1 saved" ) && engine.m_asked.size( ) == 1 &&
			                   engine.m_asked[ 0 ].m_x == 5 && engine.m_teleports.empty( );

			// the answer is shown once.
			practice.host_answered( coop_teleport_answer_t::done );
			practice.host_answered( coop_teleport_answer_t::done );
			const bool loaded = engine.m_toasts == std::vector< std::string >{ "bookmark 1 loaded" };
			practice.bookmark( 3, load, &collect, &engine );
			practice.host_answered( coop_teleport_answer_t::refused );
			const bool refused = engine.m_toasts.size( ) == 2 &&
			                     engine.m_toasts[ 1 ].find( "refuses guest bookmarks" ) != std::string::npos;

			// run mode on the guest: nothing is sent.
			engine.m_mode = run_mode_t::run;
			practice.bookmark( 3, load, &collect, &engine );
			const bool run = engine.m_asked.size( ) == 2;

			// the host's checks.
			const vector_t spot{ 1.0f, 2.0f, 3.0f }, still{ };
			engine.m_state.m_coop_role = coop_role_t::host;
			const bool host_run        = practice.guest_load( spot, still, still ) == coop_teleport_answer_t::run_mode;
			engine.m_mode              = run_mode_t::practice;
			const bool moved           = practice.guest_load( spot, still, still ) == coop_teleport_answer_t::done &&
			                   engine.m_guest_moves.size( ) == 1 && engine.m_guest_moves[ 0 ].m_x == 1;
			const setting_id_t row = config.find( guest_bookmarks_setting );
			config.set_toggle( row, false );
			const bool refuses = practice.guest_load( spot, still, still ) == coop_teleport_answer_t::refused;
			config.set_toggle( row, true );
			engine.m_state.m_loading = true;
			const bool busy          = practice.guest_load( spot, still, still ) == coop_teleport_answer_t::busy;
			engine.m_state.m_loading = false;
			engine.m_rows            = false;
			const bool off           = practice.guest_load( spot, still, still ) == coop_teleport_answer_t::off;
			engine.m_rows            = true;
			const bool allowed       = practice.guest_load( spot, still, still ) == coop_teleport_answer_t::done &&
			                     engine.m_guest_moves.size( ) == 2;
			practice.remove( );

			return no_host && asked && loaded && refused && run && host_run && moved && row != invalid_setting &&
			       refuses && busy && off && allowed;
		}

		// entering practice mode puts sv_cheats on by itself; run mode puts
		// the value from before back.
		bool test_practice_mode_cheats( ) {
			fake_engine_t engine;
			Events        events;
			Config        config;
			copy_text( engine.m_state.m_map, sizeof( engine.m_state.m_map ), "sp_a1_intro3" );
			Practice practice;

			if( !practice.install( fake_sources( engine, events, config ) ) )
				return false;

			events.dispatch( mode_changed_event_t{ run_mode_t::practice, run_mode_t::run } );
			const bool on = engine.m_commands == std::vector< std::string >{ "sv_cheats 1" };
			engine.m_commands.clear( );
			events.dispatch( mode_changed_event_t{ run_mode_t::run, run_mode_t::practice } );
			const bool off = engine.m_commands == std::vector< std::string >{ "host_timescale 1.000", "sv_cheats 0" };

			// cheats that were on before stay on.
			engine.m_commands.clear( );
			engine.m_cheats = 1;
			events.dispatch( mode_changed_event_t{ run_mode_t::practice, run_mode_t::run } );
			events.dispatch( mode_changed_event_t{ run_mode_t::run, run_mode_t::practice } );
			const bool kept = engine.m_commands == std::vector< std::string >{ "host_timescale 1.000", "sv_cheats 1" };

			// a coop guest can't change the host's game, and the status says so.
			engine.m_commands.clear( );
			engine.m_cheats            = 0;
			engine.m_mode              = run_mode_t::practice;
			engine.m_state.m_coop_role = coop_role_t::guest;
			events.dispatch( mode_changed_event_t{ run_mode_t::practice, run_mode_t::run } );
			const bool guest = engine.m_commands.empty( ) && practice.cheats_problem( ) != nullptr;
			practice.remove( );

			// Solo Co-op runs with cheats, so leaving practice leaves them on.
			engine.m_state.m_coop_role = coop_role_t::none;
			practice_sources_t solo    = fake_sources( engine, events, config );
			solo.m_keep_cheats         = []( void* ) { return true; };
			Practice   solo_practice;
			const bool installed = solo_practice.install( solo );
			engine.m_commands.clear( );
			events.dispatch( mode_changed_event_t{ run_mode_t::practice, run_mode_t::run } );
			events.dispatch( mode_changed_event_t{ run_mode_t::run, run_mode_t::practice } );
			const bool solo_kept = installed && !solo_practice.cheats_problem( ) &&
			                       engine.m_commands ==
			                           std::vector< std::string >{ "sv_cheats 1", "host_timescale 1.000" };
			solo_practice.remove( );

			return on && off && kept && guest && solo_kept;
		}

		// noclip and timescale turn sv_cheats on only in practice mode, and
		// switching to run mode puts everything back as it was.
		bool test_practice_cheats( ) {
			fake_engine_t engine;
			Events        events;
			Config        config;
			copy_text( engine.m_state.m_map, sizeof( engine.m_state.m_map ), "sp_a1_intro3" );
			Practice practice;

			if( !practice.install( fake_sources( engine, events, config ) ) )
				return false;

			const char* noclip[ 1 ]{ "p2sr_noclip" };
			const char* slow[ 2 ]{ "p2sr_timescale", "0.5" };
			practice.noclip( 1, noclip, &collect, &engine );
			practice.timescale( 2, slow, &collect, &engine );
			const bool refused = engine.m_commands.empty( );

			engine.m_mode = run_mode_t::practice;
			practice.noclip( 1, noclip, &collect, &engine );
			engine.m_cheats = 1;  // the game has it on now
			practice.timescale( 2, slow, &collect, &engine );
			const bool on = engine.m_commands ==
			                std::vector< std::string >{ "sv_cheats 1", "noclip 1", "host_timescale 0.500" };

			engine.m_commands.clear( );
			events.dispatch( mode_changed_event_t{ run_mode_t::run, run_mode_t::practice } );
			const bool back = engine.m_commands ==
			                  std::vector< std::string >{ "noclip 0", "host_timescale 1.000", "sv_cheats 0" };

			// nothing left to put back the second time.
			engine.m_commands.clear( );
			events.dispatch( mode_changed_event_t{ run_mode_t::run, run_mode_t::practice } );
			practice.remove( );

			return refused && on && back && engine.m_commands.empty( );
		}

		// #844: a coop guest's noclip goes to the host's server, which runs it
		// while the host has sv_cheats on; the guest never sets sv_cheats.
		// timescale stays the host's.
		bool test_practice_guest_noclip( ) {
			fake_engine_t engine;
			Events        events;
			Config        config;
			copy_text( engine.m_state.m_map, sizeof( engine.m_state.m_map ), "mp_coop_doors" );
			engine.m_state.m_coop_role = coop_role_t::guest;
			engine.m_mode              = run_mode_t::practice;
			Practice practice;

			if( !practice.install( fake_sources( engine, events, config ) ) )
				return false;

			const char* noclip[ 1 ]{ "p2sr_noclip" };
			const char* slow[ 2 ]{ "p2sr_timescale", "0.5" };
			practice.noclip( 1, noclip, &collect, &engine );
			const bool cheats_off = engine.m_commands.empty( ) && engine.said( "host's game" );

			engine.m_cheats = 1;  // the host's practice mode turned it on
			practice.noclip( 1, noclip, &collect, &engine );
			practice.timescale( 2, slow, &collect, &engine );
			const bool on = engine.m_commands == std::vector< std::string >{ "noclip 1" } &&
			                engine.said( "coop guest" );

			// back to run mode, as the host's line says: noclip goes off, and
			// sv_cheats is left to the host.
			engine.m_commands.clear( );
			engine.m_mode = run_mode_t::run;
			events.dispatch( mode_changed_event_t{ run_mode_t::run, run_mode_t::practice } );
			const bool back = engine.m_commands == std::vector< std::string >{ "noclip 0" };
			practice.remove( );

			return cheats_off && on && back;
		}

		// #844: a coop host whose P2SR guest follows its mode holds sv_cheats
		// on for a moment after leaving practice, so the guest's noclip 0
		// still reaches the server; going back to practice first lets it go.
		bool test_practice_host_holds_cheats( ) {
			fake_engine_t engine;
			Events        events;
			Config        config;
			copy_text( engine.m_state.m_map, sizeof( engine.m_state.m_map ), "mp_coop_doors" );
			engine.m_state.m_coop_role = coop_role_t::host;
			practice_sources_t sources = fake_sources( engine, events, config );
			sources.m_guest_follows    = []( void* ) { return true; };
			Practice practice;

			if( !practice.install( sources ) )
				return false;

			const auto frame = [ & ]( float seconds ) {
				events.dispatch( frame_event_t{ 1, seconds, &engine.m_state } );
			};

			events.dispatch( mode_changed_event_t{ run_mode_t::practice, run_mode_t::run } );
			engine.m_commands.clear( );
			events.dispatch( mode_changed_event_t{ run_mode_t::run, run_mode_t::practice } );
			const bool held = engine.m_commands == std::vector< std::string >{ "host_timescale 1.000" };
			frame( 1.0f );
			const bool still = engine.m_commands.size( ) == 1;
			frame( 1.5f );
			frame( 1.0f );
			const bool released = engine.m_commands ==
			                      std::vector< std::string >{ "host_timescale 1.000", "sv_cheats 0" };

			// practice again while it is held: it goes out first, and the next
			// run mode puts that value back.
			engine.m_commands.clear( );
			events.dispatch( mode_changed_event_t{ run_mode_t::practice, run_mode_t::run } );
			events.dispatch( mode_changed_event_t{ run_mode_t::run, run_mode_t::practice } );
			events.dispatch( mode_changed_event_t{ run_mode_t::practice, run_mode_t::run } );
			const bool first = engine.m_commands == std::vector< std::string >{ "sv_cheats 1", "host_timescale 1.000",
			                                                                    "sv_cheats 0", "sv_cheats 1" };

			// removing the tools lets a held one go too.
			engine.m_commands.clear( );
			events.dispatch( mode_changed_event_t{ run_mode_t::run, run_mode_t::practice } );
			practice.remove( );
			const bool removed = engine.m_commands ==
			                     std::vector< std::string >{ "host_timescale 1.000", "sv_cheats 0" };

			return held && still && released && first && removed;
		}

		// #269, #424: every tool from a game bind of p2sr_practice <action>,
		// with the player told in a toast: the bookmark slot setting, noclip,
		// the timescale switch and a loop between bookmarks 1 and 2.
		bool test_practice_keys( ) {
			fake_engine_t engine;
			Events        events;
			Config        config;
			copy_text( engine.m_state.m_map, sizeof( engine.m_state.m_map ), "sp_a1_intro3" );
			engine.m_mode = run_mode_t::practice;
			Practice practice;

			if( !practice.install( fake_sources( engine, events, config ) ) || practice.action( "fly" ) ||
			    practice.action( nullptr ) )
				return false;

			const auto            press = [ & ]( const char* action ) { practice.action( action ); };
			constexpr const char *save = "save_bookmark", *load = "load_bookmark", *noclip = "noclip",
			                     *timescale = "timescale", *loop = "loop_bookmarks";

			// the slot setting picks the bookmark the keys use.
			if( !config.set_integer( config.find( bookmark_slot_setting ), 3 ) )
				return false;

			engine.m_state.m_player = player_at( 5, 6, 7 );
			press( save );
			engine.m_state.m_player = player_at( 50, 0, 0 );
			press( load );
			const bool slot = engine.m_teleports.size( ) == 1 && engine.m_teleports[ 0 ].m_x == 5 &&
			                  !engine.m_toasts.empty( ) && engine.m_toasts.back( ) == "bookmark 3 loaded";

			// noclip; then the timescale key switches to the practice speed and back.
			press( noclip );
			engine.m_cheats = 1;
			press( timescale );
			engine.m_timescale = 0.5f;
			press( timescale );
			const bool tools = engine.m_commands == std::vector< std::string >{ "sv_cheats 1", "noclip 1",
			                                                                    "host_timescale 0.500",
			                                                                    "host_timescale 1.000" };

			// the loop needs bookmarks 1 and 2 on this map; then it starts and stops.
			engine.m_teleports.clear( );
			press( loop );
			const bool needs = !practice.looping( ) &&
			                   engine.m_toasts.back( ) == "segment: save both bookmarks on this map first";
			config.set_integer( config.find( bookmark_slot_setting ), 1 );
			engine.m_state.m_player = player_at( 0, 0, 0 );
			press( save );
			config.set_integer( config.find( bookmark_slot_setting ), 2 );
			engine.m_state.m_player = player_at( 500, 0, 0 );
			press( save );
			press( loop );
			const bool looping = practice.looping( ) && engine.m_teleports.size( ) == 1 &&
			                     engine.m_teleports[ 0 ].m_x == 0;
			press( loop );
			const bool stopped = !practice.looping( );

			// run mode: the keys refuse, as the commands do.
			engine.m_mode        = run_mode_t::run;
			const auto teleports = engine.m_teleports.size( );
			press( load );
			const bool run = engine.m_teleports.size( ) == teleports;

			practice.remove( );
			return slot && tools && needs && looping && stopped && run;
		}

		// a segment between two bookmarks: it starts at the first, times each
		// pass to the second with a toast, goes back, and listens to frames
		// only while it loops.
		bool test_practice_segment( ) {
			fake_engine_t engine;
			Events        events;
			Config        config;
			copy_text( engine.m_state.m_map, sizeof( engine.m_state.m_map ), "sp_a1_intro3" );
			engine.m_state.m_interval_per_tick = 1.0f / 60.0f;
			engine.m_mode                      = run_mode_t::practice;
			Practice practice;

			if( !practice.install( fake_sources( engine, events, config ) ) )
				return false;

			const char* save[ 3 ]{ "p2sr_bookmark", "save", "1" };
			engine.m_state.m_player = player_at( 0, 0, 0 );
			practice.bookmark( 3, save, &collect, &engine );
			save[ 2 ]               = "2";
			engine.m_state.m_player = player_at( 500, 0, 0 );
			practice.bookmark( 3, save, &collect, &engine );

			const char* start[ 4 ]{ "p2sr_segment", "bookmarks", "1", "2" };
			engine.m_state.m_tick = 1000;
			practice.segment( 4, start, &collect, &engine );
			const bool started = practice.looping( ) && engine.m_teleports.size( ) == 1 &&
			                     engine.m_teleports[ 0 ].m_x == 0 && events.listener_count( event_t::frame ) == 1;

			// halfway, then at the end two seconds later.
			engine.m_state.m_tick              = 1060;
			engine.m_state.m_player.m_position = { 250, 0, 0 };
			events.dispatch( frame_event_t{ 1, 0.016f, &engine.m_state } );
			engine.m_state.m_tick              = 1120;
			engine.m_state.m_player.m_position = { 500, 0, 0 };
			events.dispatch( frame_event_t{ 2, 0.016f, &engine.m_state } );
			const bool timed = engine.m_toasts.size( ) == 1 &&
			                   engine.m_toasts[ 0 ].find( "2.00" ) != std::string::npos &&
			                   engine.m_teleports.size( ) == 2;

			// what a looping segment costs per frame while the end isn't reached
			// (event dispatch included); with no loop nothing listens at all.
			constexpr std::int32_t frames      = 200000;
			engine.m_state.m_player.m_position = { 250, 0, 0 };
			const auto begin                   = std::chrono::steady_clock::now( );

			for( std::int32_t frame = 0; frame < frames; ++frame ) {
				engine.m_state.m_tick = 2000 + frame;
				events.dispatch( frame_event_t{ static_cast< std::uint64_t >( frame ), 0.016f, &engine.m_state } );
			}

			const double nanoseconds =
			    std::chrono::duration< double, std::nano >( std::chrono::steady_clock::now( ) - begin ).count( ) /
			    frames;
			std::printf( "  segment loop frame: %.1f ns per frame (event dispatch included)\n", nanoseconds );
			const bool cheap = nanoseconds < 1000.0 && engine.m_toasts.size( ) == 1;

			// run mode ends the loop and stops the frames.
			events.dispatch( mode_changed_event_t{ run_mode_t::run, run_mode_t::practice } );
			const bool stopped = !practice.looping( ) && events.listener_count( event_t::frame ) == 0;
			practice.remove( );

			return started && timed && cheap && stopped;
		}

		// #619: instant savestates go to the bridge, also in challenge mode,
		// never in online coop (split screen works, #771); while they don't
		// work a save says why.
		bool test_practice_instant_savestates( ) {
			fake_engine_t engine;
			Events        events;
			Config        config;
			copy_text( engine.m_state.m_map, sizeof( engine.m_state.m_map ), "sp_a1_intro3" );
			engine.m_mode              = run_mode_t::practice;
			practice_sources_t sources = fake_sources( engine, events, config );
			sources.m_instant          = []( void* context, bool load, std::size_t slot ) {
                static_cast< fake_engine_t* >( context )->m_commands.emplace_back(
                    ( load ? "instant load " : "instant save " ) + std::to_string( slot ) );

                return true;
			};

			sources.m_instant_problem = []( void* context ) -> const char* {
				return static_cast< fake_engine_t* >( context )->m_timescale == 1.0f ? nullptr : "switched off";
			};

			sources.m_splitscreen = []( void* context ) {
				return static_cast< fake_engine_t* >( context )->m_splitscreen;
			};

			Practice practice;

			if( !practice.install( sources ) )
				return false;

			const char* save[ 3 ]{ "p2sr_savestate", "save", "2" };
			const char* load[ 3 ]{ "p2sr_savestate", "load", "2" };
			engine.m_timescale = 1.0f;

			// refused in Run mode, where the savestates row is off whatever
			// it is set to.
			const bool on = feature_info( feature_t::savestates ).m_default == 1;
			engine.m_mode = run_mode_t::run;
			practice.savestate( 3, save, &collect, &engine );
			practice.savestate( 3, load, &collect, &engine );
			const bool refused              = engine.m_commands.empty( );
			engine.m_mode                   = run_mode_t::practice;
			engine.m_state.m_challenge_mode = true;
			practice.savestate( 3, load, &collect, &engine );
			bool ok = engine.m_commands.empty( ) && engine.said( "isn't saved on this map" );
			practice.savestate( 3, save, &collect, &engine );
			Practice::instant_done( &practice, instant_done_t{ false, 2, true, 40.0, 1024, "" } );
			practice.savestate( 3, load, &collect, &engine );
			ok = ok && engine.m_commands == std::vector< std::string >{ "instant save 2", "instant load 2" };

			// online coop refuses; split screen has both players here.
			engine.m_state.m_coop_role = coop_role_t::host;
			practice.savestate( 3, save, &collect, &engine );
			practice.savestate( 3, load, &collect, &engine );
			ok = ok && engine.m_commands.size( ) == 2 && engine.said( "don't work in online coop" );

			// a scripted test's host may, its guest may not.
			sources.m_instant_online_test = true;
			Practice tested;
			ok = ok && tested.install( sources );
			tested.savestate( 3, save, &collect, &engine );
			ok                         = ok && engine.m_commands.size( ) == 3;
			engine.m_state.m_coop_role = coop_role_t::guest;
			tested.savestate( 3, save, &collect, &engine );
			ok = ok && engine.m_commands.size( ) == 3;
			tested.remove( );
			engine.m_commands.resize( 2 );
			engine.m_state.m_coop_role = coop_role_t::host;

			engine.m_splitscreen = true;
			practice.savestate( 3, save, &collect, &engine );
			practice.savestate( 3, load, &collect, &engine );
			ok = ok && engine.m_commands == std::vector< std::string >{ "instant save 2", "instant load 2",
			                                                            "instant save 2", "instant load 2" };
			engine.m_commands.resize( 2 );

			engine.m_splitscreen       = false;
			engine.m_state.m_coop_role = coop_role_t::none;
			engine.m_timescale         = 2.0f;
			practice.savestate( 3, save, &collect, &engine );
			practice.remove( );

			return on && refused && ok && engine.m_commands.size( ) == 2 && engine.said( "switched off" );
		}

		// #1019: savestates are instant ones or none. a start without them
		// only says what they need, a bind as a toast; run mode and a
		// switched-off row refuse first, and the binds use the slot setting.
		bool test_practice_savestates( ) {
			fake_engine_t engine;
			Events        events;
			Config        config;
			copy_text( engine.m_state.m_map, sizeof( engine.m_state.m_map ), "sp_a1_intro3" );
			practice_sources_t sources = fake_sources( engine, events, config );
			sources.m_instant          = []( void* context, bool load, std::size_t slot ) {
                static_cast< fake_engine_t* >( context )->m_commands.emplace_back(
                    ( load ? "instant load " : "instant save " ) + std::to_string( slot ) );

                return true;
			};

			// the client's answer in a start without them.
			sources.m_instant_problem = []( void* context ) -> const char* {
				return static_cast< fake_engine_t* >( context )->m_timescale == 1.0f
				           ? nullptr
				           : "savestates need Instant savestates";
			};

			Practice practice;

			if( !practice.install( sources ) )
				return false;

			const char* save[ 3 ]{ "p2sr_savestate", "save", "2" };
			const char* load[ 3 ]{ "p2sr_savestate", "load", "2" };
			const char* slot[ 3 ]{ "p2sr_savestate", "save", "0" };
			practice.savestate( 3, save, &collect, &engine );
			const bool run = engine.m_commands.empty( );

			engine.m_mode      = run_mode_t::practice;
			engine.m_timescale = 2.0f;
			practice.savestate( 3, save, &collect, &engine );
			practice.savestate( 3, load, &collect, &engine );

			if( !practice.action( "save_savestate" ) )
				return false;

			const bool need = engine.m_commands.empty( ) && engine.said( "savestates need Instant savestates" ) &&
			                  !engine.m_toasts.empty( ) &&
			                  engine.m_toasts.back( ) == "savestates need Instant savestates";

			engine.m_timescale = 1.0f;
			engine.m_rows      = false;
			practice.savestate( 3, save, &collect, &engine );
			const bool off = engine.m_commands.empty( ) && engine.said( "savestates is switched off" );
			engine.m_rows  = true;
			practice.savestate( 3, slot, &collect, &engine );
			const bool range = engine.m_commands.empty( ) && engine.said( "the slot is a number from 1 to 9" );

			// the binds' actions: slot 2 from the setting.
			if( !config.set_integer( config.find( savestate_slot_setting ), 2 ) ||
			    !practice.action( "save_savestate" ) )
				return false;

			Practice::instant_done( &practice, instant_done_t{ false, 2, true, 40.0, 1024, "" } );

			if( !practice.action( "load_savestate" ) )
				return false;

			const bool pressed = engine.m_commands == std::vector< std::string >{ "instant save 2", "instant load 2" };

			practice.remove( );
			return run && need && off && range && pressed;
		}

		// a set of two entity rules around three zone rules, as a base set has them.
		triggers::trigger_set_t zone_set( ) {
			triggers::trigger_set_t set;
			set.m_name = "Portal Gun";
			set.m_maps = { "sp_a1_intro3" };
			const struct {
				const char*           m_name;
				triggers::rule_kind_t m_kind;
				float                 m_x;
			} rules[]{
			    { "Start", triggers::rule_kind_t::load, 0 },
			    { "Portal Entry", triggers::rule_kind_t::zone, 100 },
			    { "Door Trigger", triggers::rule_kind_t::entity, 0 },
			    { "Portal Passthrough", triggers::rule_kind_t::zone, 500 },
			    { "Ledge", triggers::rule_kind_t::zone, 900 },
			};

			for( const auto& entry : rules ) {
				triggers::rule_t rule{ };
				rule.m_name        = entry.m_name;
				rule.m_kind        = entry.m_kind;
				rule.m_zone        = { { entry.m_x, 0, 0 }, { 64, 64, 128 }, 0 };
				rule.m_target_name = entry.m_kind == triggers::rule_kind_t::entity ? "door" : "";
				rule.m_input_name  = entry.m_kind == triggers::rule_kind_t::entity ? "Open" : "";
				set.m_rules.push_back( rule );
			}

			return set;
		}

		// #309: the choices list the set's zone rules after the "first" and
		// "next" entries, and a pick resolves names and those two entries.
		bool test_split_zones( ) {
			const triggers::trigger_set_t set = zone_set( );
			SplitZones                    zones;
			const bool                    empty = zones.count( ) == 0 &&
			                   std::strcmp( zones.start_choices( )[ 0 ].m_id, first_zone_choice ) == 0 &&
			                   std::strcmp( zones.end_choices( )[ 0 ].m_id, next_zone_choice ) == 0 &&
			                   !zones.start_choices( )[ 1 ].m_id;
			zones.set( set );
			const setting_choice_t* start = zones.start_choices( );
			const bool listed = zones.count( ) == 3 && std::strcmp( start[ 1 ].m_id, "Portal Entry" ) == 0 &&
			                    std::strcmp( start[ 2 ].m_label, "Portal Passthrough" ) == 0 &&
			                    std::strcmp( zones.end_choices( )[ 3 ].m_id, "Ledge" ) == 0 && !start[ 4 ].m_id;

			const triggers::rule_t *first = nullptr, *second = nullptr;
			const bool defaults = pick_split_zones( set, first_zone_choice, next_zone_choice, first, second ) &&
			                      first->m_name == "Portal Entry" && second->m_name == "Portal Passthrough";
			const bool named = pick_split_zones( set, "ledge", "Portal Entry", first, second ) &&
			                   first->m_name == "Ledge" && second->m_name == "Portal Entry";
			const bool next = pick_split_zones( set, "Portal Passthrough", next_zone_choice, first, second ) &&
			                  second->m_name == "Ledge";

			// the last zone has no next one; the same zone twice, an entity rule
			// and an unknown name are no segment.
			const bool refused = !pick_split_zones( set, "Ledge", next_zone_choice, first, second ) &&
			                     !pick_split_zones( set, "Ledge", "Ledge", first, second ) &&
			                     !pick_split_zones( set, "Door Trigger", "Ledge", first, second ) &&
			                     !pick_split_zones( set, "Portal Entry", "Nowhere", first, second );

			zones.clear( );
			return empty && listed && defaults && named && next && refused && zones.count( ) == 0 &&
			       !zones.start_choices( )[ 1 ].m_id;
		}

		// #309: Loop between splits loops between the two zones picked in
		// Settings (the map's first two by default), only in practice mode,
		// and its second press ends the loop.
		bool test_practice_split_loop( ) {
			TempFolder      folder{ "split_loop" };
			std::error_code error;
			std::filesystem::create_directories(
			    std::filesystem::u8path( triggers::user_path( folder.path( ), "sp_a1_intro3" ) ).parent_path( ),
			    error );

			if( !write_file( triggers::user_path( folder.path( ), "sp_a1_intro3" ),
			                 triggers::write_set( zone_set( ) ) ) )
				return false;

			fake_engine_t engine;
			Events        events;
			Config        config;
			copy_text( engine.m_state.m_map, sizeof( engine.m_state.m_map ), "sp_a1_intro3" );
			practice_sources_t sources = fake_sources( engine, events, config );
			sources.m_user_data        = folder.path( );
			Practice practice;

			if( !practice.install( sources ) )
				return false;

			const auto         press = [ & ]( ) { practice.action( "loop_splits" ); };
			const setting_id_t start = config.find( split_loop_start_setting ),
			                   end   = config.find( split_loop_end_setting );

			// run mode: refused, and the lists hold no zone (nothing was read).
			events.dispatch( map_loaded_event_t{ "sp_a1_intro3" } );
			press( );
			const bool run = !practice.looping( ) && engine.m_teleports.empty( ) &&
			                 !config.info( start )->m_choices[ 1 ].m_id;

			// practice mode reads the map's zones into the choices; the defaults loop
			// from the first zone to the next one.
			engine.m_mode = run_mode_t::practice;
			events.dispatch( mode_changed_event_t{ run_mode_t::practice, run_mode_t::run } );
			const bool listed = config.info( end )->m_choices[ 3 ].m_id &&
			                    std::strcmp( config.info( end )->m_choices[ 3 ].m_id, "Ledge" ) == 0;
			press( );
			const bool defaults = practice.looping( ) && engine.m_teleports.size( ) == 1 &&
			                      engine.m_teleports[ 0 ].m_x == 100 && !engine.m_toasts.empty( ) &&
			                      engine.m_toasts.back( ).find( "Loop between splits ends it" ) != std::string::npos;
			press( );
			const bool stopped = !practice.looping( );

			// picked zones, and a pass timed when the player reaches the end zone.
			engine.m_state.m_interval_per_tick = 1.0f / 60.0f;
			engine.m_state.m_tick              = 100;

			if( !config.set_text( start, "Portal Passthrough" ) || !config.set_text( end, "Ledge" ) )
				return false;

			press( );
			engine.m_state.m_tick              = 160;
			engine.m_state.m_player.m_position = { 900, 0, 0 };
			events.dispatch( frame_event_t{ 1, 0.016f, &engine.m_state } );
			const bool picked = engine.m_teleports.size( ) == 3 && engine.m_teleports[ 1 ].m_x == 500 &&
			                    engine.m_toasts.back( ).find( "1.00" ) != std::string::npos;
			press( );

			// the same zone twice says which controls to change.
			config.set_text( end, "Portal Passthrough" );
			press( );
			const bool same =
			    !practice.looping( ) &&
			    engine.m_toasts.back( ) ==
			        "segment: pick two different split zones of this map in Loop start split and Loop end split";
			practice.remove( );

			return run && listed && defaults && stopped && picked && same;
		}

		// #797, #852, #1129: the recorded partner's timeline on the run's
		// server clock and its path as p2-practice fills it in.
		bool test_partner_logic( ) {
			using namespace recorded_partner;
			std::vector< demos::demo_moment_t > moments;
			std::vector< demos::server_tick_t > server_ticks;

			for( std::int32_t tick = 10; tick <= 100; tick += 2 ) {
				moments.push_back( { tick, { static_cast< float >( tick ), 0.0f, 0.0f }, { }, { }, 0, 0, 0 } );
				server_ticks.push_back( { tick, 100 + tick } );
			}

			// the run's start from its last packet's server tick.
			const bool start =
			    run_start_tick( server_ticks, 60, true ) == 124 && run_start_tick( server_ticks, 0, true ) == 110 &&
			    run_start_tick( server_ticks, 500, true ) == 110 && run_start_tick( server_ticks, 10, true ) == 110 &&
			    run_start_tick( server_ticks, 10, false ) == 174 && run_start_tick( { }, 60, true ) == -1;
			const bool ticks = run_tick_for( 1005, 1000, 40 ) == 45 && run_tick_for( 990, 1000, 40 ) == 30;

			// #954: a guest's demo without the timer takes the start of the
			// host's demo of the same run (Laser Crusher's WR: 384, its last
			// packets at 965 and 969); never one of another run, never over
			// its own timer that it had later. a timer the guest had only until
			// it was stopped and started again (Turret Assassin's WR: 339, last
			// at 345) gives way to the host's (349, to its last packet).
			replay_demo_t coop_guest{ };
			coop_guest.m_run_start   = 412;
			coop_guest.m_last_server = 969;
			replay_demo_t timed      = coop_guest;
			timed.m_timer_start      = 400;
			timed.m_run_start        = 400;
			timed.m_timer_seen       = 960;
			replay_demo_t restarted  = coop_guest;
			restarted.m_timer_start = restarted.m_run_start = 339;
			restarted.m_timer_seen                          = 345;
			replay_demo_t stranger                          = coop_guest;
			const bool    timer = take_timer( 384, 960, 965, coop_guest ) && coop_guest.m_run_start == 384 &&
			                   coop_guest.m_timer_start == 384 && coop_guest.m_shared_timer &&
			                   !take_timer( 384, 959, 965, timed ) && timed.m_run_start == 400 &&
			                   !take_timer( 384, 960, 1100, stranger ) && !take_timer( -1, -1, 965, stranger ) &&
			                   take_timer( 349, 960, 965, restarted ) && restarted.m_run_start == 349 &&
			                   restarted.m_timer_seen == 960 && stranger.m_run_start == 412 && !stranger.m_shared_timer;

			// #853: the path in between moments, before and after them.
			path_t     path{ };
			const auto at_x = [ & ]( std::int32_t tick, float x ) {
				return path_at( moments, tick, path ) && std::fabs( path.m_position.m_x - x ) < 0.001f &&
				       !path.m_portal;
			};

			const bool between = at_x( 51, 51.0f ) && std::fabs( path.m_velocity.m_x - 60.0f ) < 0.001f &&
			                     at_x( 50, 50.0f ) && at_x( 3, 10.0f ) && at_x( 900, 100.0f );

			// #1129: across a portal each side goes on with its own velocity,
			// the near one up to half the step (it used to stand at the near
			// side until the far side's moment).
			std::vector< demos::demo_moment_t > portal;
			portal.push_back( { 10, { 0.0f, 0.0f, 0.0f }, { 120.0f, 0.0f, 0.0f }, { 0.0f, 90.0f, 0.0f }, 0, 0, 0 } );
			portal.push_back( { 13, { 900.0f, 0.0f, 0.0f }, { 120.0f, 0.0f, 0.0f }, { }, 0, 0, 0 } );
			bool crossed = path_at( portal, 10, path ) && path.m_portal && path.m_position.m_x == 0.0f &&
			               path_at( portal, 11, path ) && path.m_portal &&
			               std::fabs( path.m_position.m_x - 2.0f ) < 0.001f && path.m_velocity.m_x == 120.0f &&
			               path.m_angles.m_y == 90.0f && path_at( portal, 12, path ) && path.m_portal &&
			               std::fabs( path.m_position.m_x - 898.0f ) < 0.001f && path_at( portal, 13, path ) &&
			               !path.m_portal && path.m_position.m_x == 900.0f;

			// #1516: a trip between near portals is no faster than a player
			// can move; the robot's own trip count marks it.
			std::vector< demos::demo_moment_t > near_trip;
			near_trip.push_back( { 10, { 0.0f, 0.0f, 0.0f }, { }, { }, 0, 0, 0 } );
			near_trip.push_back( { 13, { 0.0f, 0.0f, 255.0f }, { }, { }, 0, 0, 0 } );
			const bool                          unmarked = path_at( near_trip, 11, path ) && !path.m_portal;
			std::vector< demos::demo_moment_t > walked   = near_trip;
			walked[ 1 ].m_position.m_z                   = 15.0f;
			mark_trips( walked, { 14 }, { } );
			mark_trips( near_trip, { 14 }, { } );
			crossed = crossed && unmarked && !walked[ 1 ].m_portal && near_trip[ 1 ].m_portal &&
			          path_at( near_trip, 11, path ) && path.m_portal && path.m_position.m_z == 0.0f;

			// slower than that (135 units in 3 ticks, Turret Assassin) it is one when it is
			// shorter through a pair, and who is in it is on the way into the one portal
			// and on from the other.
			std::vector< demos::gate_t > pair( 2 );

			for( std::size_t index = 0; index < 2; ++index ) {
				pair[ index ].m_kind     = demos::gate_kind_t::portal;
				pair[ index ].m_owner    = 1;
				pair[ index ].m_portal   = static_cast< std::int32_t >( index ) + 1;
				pair[ index ].m_open     = 12;
				pair[ index ].m_close    = -1;
				pair[ index ].m_position = { 0.0f, 0.0f, middle_height + ( index == 0 ? -30.0f : 165.0f ) };
			}

			const auto placed = [ & ]( float from, float to, const std::vector< demos::gate_t >& gates ) {
				demos::robot_track_t track;
				track.m_moments = { { 7, { 0.0f, 0.0f, from }, { }, false },
				                    { 10, { 0.0f, 0.0f, from }, { }, false },
				                    { 13, { 0.0f, 0.0f, to }, { }, false },
				                    { 16, { 0.0f, 0.0f, to + 1.0f }, { }, false } };
				track.m_trips   = { 14 };
				mark_trips( track, gates );
				vector_t place{ };

				// how far along they are is known at the packets, a tick before their moments.
				if( known_at( track.m_moments, 11 ) != 9 || known_at( track.m_moments, 12 ) != 12 ||
				    track.m_moments[ 1 ].m_trip || track.m_moments[ 3 ].m_trip ||
				    !runner_place( track.m_moments, 11, place ) )
					return -1.0f;

				return place.m_z;
			};

			const auto about = []( float place, float wanted ) { return std::fabs( place - wanted ) < 0.01f; };
			crossed          = crossed && about( placed( 0.0f, 135.0f, pair ), 155.0f ) &&
			          about( placed( 0.0f, 135.0f, { } ), 90.0f ) && about( placed( 60.0f, 75.0f, pair ), 70.0f );

			// a guest's moments every 3 ticks of a jump (z = 300 t - 300 t²,
			// t in seconds): the curve through them with each one's velocity
			// is the jump itself, not straight lines between them.
			std::vector< demos::demo_moment_t > jump;
			const auto                          height = []( std::int32_t tick ) {
                const float t = static_cast< float >( tick ) / 60.0f;
                return 300.0f * t - 300.0f * t * t;
			};

			for( std::int32_t tick = 0; tick <= 12; tick += 3 )
				jump.push_back( { tick, { 0.0f, 0.0f, height( tick ) }, { }, { }, 0, 0, 0 } );

			const bool curved = path_at( jump, 4, path ) && std::fabs( path.m_position.m_z - height( 4 ) ) < 0.01f &&
			                    path_at( jump, 5, path ) && std::fabs( path.m_position.m_z - height( 5 ) ) < 0.01f &&
			                    std::fabs( path.m_velocity.m_z - 250.0f ) < 0.1f;

			// Gel Maze's orange walks into a wall at y 896 (its box 16 wide):
			// the curve doesn't go on into it.
			std::vector< demos::demo_moment_t > wall;

			for( const auto& [ tick, y ] : { std::pair{ 1080, 874.119f }, std::pair{ 1082, 879.861f },
			                                 std::pair{ 1086, 879.969f }, std::pair{ 1089, 878.644f } } )
				wall.push_back( { tick, { 608.0f, y, 446.0f }, { }, { }, 0, 0, 0 } );

			bool stopped = true;

			for( std::int32_t tick = 1080; tick <= 1089; ++tick )
				stopped = stopped && path_at( wall, tick, path ) && path.m_position.m_y <= 879.969f;

			// moments further apart than max_moment_gap: none made up between.
			std::vector< demos::demo_moment_t > gap;
			gap.push_back( { 10, { 0.0f, 0.0f, 0.0f }, { }, { }, 0, 0, 0 } );
			gap.push_back( { 10 + max_moment_gap + 1, { 100.0f, 0.0f, 0.0f }, { }, { }, 0, 0, 0 } );
			const bool held  = path_at( gap, 20, path ) && path.m_position.m_x == 0.0f && !path.m_portal;
			const bool found = between && crossed && curved && stopped && held && !path_at( { }, 5, path );

			// #1129: leaving the ground the rise it makes is taken when faster,
			// not over a portal or faster than jump_reach a tick.
			path_t       up{ { 0.0f, 0.0f, 2.0f }, { 0.0f, 0.0f, 10.0f }, { }, false };
			const path_t below{ { 0.0f, 0.0f, 0.0f }, { }, { }, false };
			give_rise( up, below );
			path_t portal_up{ { 0.0f, 0.0f, 2.0f }, { 0.0f, 0.0f, 10.0f }, { }, true },
			    far_up{ { 0.0f, 0.0f, 80.0f }, { 0.0f, 0.0f, 10.0f }, { }, false };
			path_t falling{ { 0.0f, 0.0f, -2.0f }, { 0.0f, 0.0f, -100.0f }, { }, false };
			give_rise( portal_up, below );
			give_rise( far_up, below );
			give_rise( falling, below );
			const bool rise = up.m_velocity.m_z == 120.0f && portal_up.m_velocity.m_z == 10.0f &&
			                  far_up.m_velocity.m_z == 10.0f && falling.m_velocity.m_z == -100.0f;

			// #1129: placed in the other player, it gives way the shortest way,
			// across or up; a crouched player is shorter; nothing for one apart
			// or not known.
			player_state_t other{ };
			other.m_known          = true;
			const vector_t aside   = clear_of( { 10.0f, 0.0f, 0.0f }, false, other );
			const vector_t on_top  = clear_of( { 0.0f, 0.0f, 60.0f }, false, other );
			const vector_t under   = clear_of( { -2.0f, 3.0f, -60.0f }, false, other );
			const vector_t apart_x = clear_of( { 40.0f, 0.0f, 0.0f }, false, other );
			const vector_t low     = clear_of( { 0.0f, 0.0f, -40.0f }, true, other );
			player_state_t ducked  = other;
			ducked.m_ducked        = true;
			const vector_t over    = clear_of( { 0.0f, 0.0f, 40.0f }, false, ducked );
			const vector_t unknown = clear_of( { 10.0f, 0.0f, 0.0f }, false, player_state_t{ } );
			bool           clear   = std::fabs( aside.m_x - 32.05f ) < 0.001f && aside.m_y == 0.0f &&
			             std::fabs( on_top.m_z - 72.05f ) < 0.001f && on_top.m_x == 0.0f &&
			             std::fabs( under.m_z + 72.05f ) < 0.001f && apart_x.m_x == 40.0f && over.m_z == 40.0f &&
			             low.m_z == -40.0f && unknown.m_x == 10.0f;

			// #1551: with a body, only the rest of its width off them, sideways:
			// 3 units and a hair, however far they walked into it; on their head
			// or theirs on it, not at all.
			const vector_t graze  = beside( { 29.5f, 3.0f, 0.0f }, false, other );
			const vector_t pushed = beside( { 5.0f, -20.0f, 0.0f }, false, other );
			const vector_t head   = beside( { 10.0f, 0.0f, 69.0f }, false, other );
			const vector_t off    = beside( { 33.0f, 0.0f, 0.0f }, false, other );
			clear                 = clear && std::fabs( graze.m_x - 32.05f ) < 0.001f && graze.m_y == 3.0f &&
			        std::fabs( pushed.m_y + 23.05f ) < 0.001f && pushed.m_x == 5.0f && head.m_x == 10.0f &&
			        head.m_z == 69.0f && off.m_x == 33.0f;

			// a press of attack, attack2 or use, not a hold or another button.
			demos::usercmd_t pressed{ }, held_down{ }, jumping{ };
			pressed.m_buttons   = button_attack;
			held_down.m_buttons = button_attack | button_jump;
			jumping.m_buttons   = button_jump | button_duck;
			demos::usercmd_t use{ }, attack2{ };
			use.m_buttons     = button_use | button_attack;
			attack2.m_buttons = button_attack2;
			const bool fire   = fires( pressed, nullptr ) && fires( pressed, &jumping ) &&
			                  !fires( held_down, &pressed ) && fires( use, &held_down ) &&
			                  fires( attack2, &held_down ) && !fires( jumping, nullptr ) &&
			                  !fires( jumping, &jumping ) && !fires( { }, nullptr );

			// a guest's demo: tick_counts out of the demo's order, another
			// slot's command, one without a tick; a moment before any command.
			const auto made_command = []( std::int32_t demo_tick, std::uint8_t slot, std::int32_t tick_count,
			                              float yaw ) {
				demos::demo_usercmd_t made{ };
				made.m_tick                 = demo_tick;
				made.m_slot                 = slot;
				made.m_command.m_tick       = tick_count;
				made.m_command.m_angles.m_y = yaw;

				return made;
			};

			std::vector< demos::demo_usercmd_t > commands;
			commands.push_back( made_command( 5, 0, 300, 1.0f ) );
			commands.push_back( made_command( 6, 0, 302, 2.0f ) );
			commands.push_back( made_command( 6, 1, 301, 3.0f ) );
			commands.push_back( made_command( 7, 0, 301, 4.0f ) );
			commands.push_back( made_command( 8, 0, 0, 5.0f ) );
			commands.push_back( made_command( 9, 0, 302, 6.0f ) );
			std::vector< demos::demo_moment_t > guest;
			guest.push_back( { 4, { 4.0f, 0.0f, 0.0f }, { }, { }, 0, 0, 0 } );
			guest.push_back( { 7, { 7.0f, 0.0f, 0.0f }, { }, { }, 0, 0, 302 } );
			guest.push_back( { 8, { 8.0f, 0.0f, 0.0f }, { }, { }, 0, 0, 301 } );

			// #912: a guest's commands ran 4 ticks late on the run's server;
			// its moments stay on their ticks.
			auto late_commands = commands;
			auto late_moments  = guest;
			to_run_clock( late_commands, late_moments, 4 );
			const bool late = late_commands.size( ) == 4 && late_commands[ 0 ].m_tick == 304 &&
			                  late_commands[ 0 ].m_command.m_tick == 300 &&
			                  demos::usercmd_at( late_commands, 306 )->m_command.m_angles.m_y == 6.0f &&
			                  !demos::usercmd_at( late_commands, 303 ) && late_moments.size( ) == 2 &&
			                  late_moments[ 0 ].m_tick == 301;
			to_run_clock( commands, guest );
			const bool clock = late && commands.size( ) == 4 && commands[ 0 ].m_tick == 300 &&
			                   commands[ 1 ].m_tick == 301 && commands[ 1 ].m_command.m_angles.m_y == 4.0f &&
			                   commands[ 2 ].m_command.m_angles.m_y == 2.0f &&
			                   demos::usercmd_at( commands, 302 )->m_command.m_angles.m_y == 6.0f &&
			                   !demos::usercmd_at( commands, 299 ) && guest.size( ) == 2 && guest[ 0 ].m_tick == 301 &&
			                   guest[ 0 ].m_position.m_x == 8.0f && guest[ 1 ].m_tick == 302;

			demos::usercmd_t recorded{ };
			recorded.m_angles  = { 1.0f, 2.0f, 3.0f };
			recorded.m_forward = 175.0f;
			recorded.m_buttons = button_jump;
			recorded.m_weapon  = 9;
			player_command_t command{ };
			command_from( recorded, command );

			const bool copied = command.m_angles.m_y == 2.0f && command.m_forward == 175.0f &&
			                    command.m_buttons == button_jump && robot_slot( robot_t::blue ) == 0 &&
			                    robot_slot( robot_t::orange ) == 1;
			if( !( start && ticks && timer && found && rise && clear && copied && clock && fire ) )
				std::printf( "    partner logic: start %d ticks %d timer %d found %d (between %d crossed %d curved %d "
				             "held %d) rise %d clear %d copied %d clock %d fire %d\n",
				             start, ticks, timer, found, between, crossed, curved, held, rise, clear, copied, clock,
				             fire );

			return start && ticks && timer && found && rise && clear && copied && clock && fire;
		}

		// a guest's demo of the partner: packets every 2 ticks from 10 to 100
		// at x = tick, on server tick 500 + tick, and a command every tick made
		// for the server's 501 + tick, whose yaw is that tick. the one made
		// for 561 presses attack, the next holds it. with signals, the
		// guest taunts on the server's 560, points on 570 and counts down on
		// 580.
		std::string partner_demo( bool signals = false ) {
			std::vector< std::uint8_t > demo = demo_bytes( "mp_coop_doors", 100 );

			if( signals )
				add_coop_start( demo, 1 );

			for( std::int32_t tick = 10; tick <= 100; ++tick ) {
				const std::int32_t made = 501 + tick;

				if( signals && tick % 2 == 0 ) {
					coop_packet_t packet{ };
					packet.m_tick        = tick;
					packet.m_server_tick = static_cast< std::uint32_t >( 500 + tick );
					packet.m_origin      = { static_cast< float >( tick ), 0.0f, 0.0f };
					packet.m_enters      = tick == 10;
					packet.m_conditions  = tick == 10                 ? 0
					                       : tick == 60               ? 1
					                       : tick == 70               ? 2
					                       : tick == 80               ? 2
					                       : tick == 64 || tick == 76 ? 0
					                                                  : -1;
					packet.m_taunt       = tick == 60 ? "laugh" : nullptr;

					if( tick == 80 ) {
						packet.m_ping    = "countdown";
						packet.m_pinger  = 2;
						packet.m_delay   = 3.0f;
						packet.m_ping_at = { -300.0f, 400.0f, 20.0f };
					}

					add_coop_packet( demo, packet );
				}
				else if( tick % 2 == 0 )
					add_server_packet( demo, tick, static_cast< std::uint32_t >( 500 + tick ),
					                   { static_cast< float >( tick ), 0.0f, 0.0f } );

				// number, tick, pitch absent, yaw, roll absent, forward,
				// side and up absent, buttons, then nothing (10 more absent
				// fields).
				std::vector< std::uint8_t > body( 32, 0 );
				std::size_t                 at{ };
				const auto                  put = [ & ]( std::uint32_t value, std::size_t count ) {
                    for( std::size_t bit = 0; bit < count; ++bit, ++at ) {
                        const std::uint32_t one = ( value >> bit ) & 1u;
                        body[ at / 8 ] = static_cast< std::uint8_t >( body[ at / 8 ] | one << ( at % 8 ) );
                    }
				};

				const float   yaw = static_cast< float >( made ), forward = 175.0f;
				std::uint32_t yaw_bits{ }, forward_bits{ };
				std::memcpy( &yaw_bits, &yaw, 4 );
				std::memcpy( &forward_bits, &forward, 4 );
				put( 1, 1 ), put( static_cast< std::uint32_t >( tick ), 32 );
				put( 1, 1 ), put( static_cast< std::uint32_t >( made ), 32 );
				put( 0, 1 ), put( 1, 1 ), put( yaw_bits, 32 ), put( 0, 1 );
				put( 1, 1 ), put( forward_bits, 32 );
				put( 0, 1 ), put( 0, 1 ), put( 1, 1 ), put( made == 561 || made == 562 ? button_attack : 0u, 32 );
				add_frame( demo, 5, tick );
				add_int( demo, tick );
				add_int( demo, static_cast< std::int32_t >( body.size( ) ) );
				demo.insert( demo.end( ), body.begin( ), body.end( ) );
			}

			add_frame( demo, 7, 101 );
			return std::string( demo.begin( ), demo.end( ) );
		}

		// #914: what the partner dropped, as drops on the run's clock, and
		// the entity of ours that is the run's.
		struct drop_world_t {
			std::vector< server_entity_t > m_entities;  // by index; a null class is none
		};

		bool test_partner_drops( ) {
			using namespace recorded_partner;
			const auto point = []( std::int32_t tick, float x, float z ) {
				return demos::demo_moment_t{ tick, { x, 0.0f, z }, { }, { 0.0f, 90.0f, 0.0f }, 0, 0, tick };
			};

			// held from 100 to 130, let go by 133, at rest at 145; picked up
			// again at 200 and let go at 230, then taken by the other player
			// at 240 (its rest); a third held to the demo's end.
			std::vector< demos::carried_t > carried( 3 );
			carried[ 0 ] = { 104,
			                 "CPropWeightedCube",
			                 100,
			                 130,
			                 133,
			                 145,
			                 -1,
			                 { point( 100, 0.0f, 0.0f ), point( 127, 50.0f, 30.0f ), point( 130, 60.0f, 30.0f ),
			                   point( 133, 60.0f, 27.0f ), point( 136, 60.0f, 18.0f ), point( 145, 60.0f, 18.0f ) } };
			carried[ 1 ] = {
			    104, "CPropWeightedCube",
			    200, 230,
			    233, 240,
			    -1,  { point( 200, 60.0f, 18.0f ), point( 230, 90.0f, 30.0f ), point( 233, 90.0f, 28.0f ) } };
			carried[ 2 ] = { 67,  "CPropWeightedCube",
			                 300, 400,
			                 -1,  400,
			                 -1,  { point( 300, 0.0f, 0.0f ), point( 400, 9.0f, 0.0f ) } };
			std::vector< partner_drop_t > drops;
			drops_from( carried, drops );

			// the first is checked before its next pickup's packet, less the margin.
			const bool timeline = drops.size( ) == 2 && drops[ 0 ].m_entity == 104 && drops[ 0 ].m_from == 131 &&
			                      drops[ 0 ].m_to == 145 && drops[ 0 ].m_check == 200 - pickup_margin &&
			                      drops[ 0 ].m_path.size( ) == 4 && drops[ 0 ].m_path.front( ).m_tick == 130 &&
			                      drops[ 1 ].m_from == 231 && drops[ 1 ].m_to == 240 &&
			                      drops[ 1 ].m_check == 240 + rest_check_ticks && drops[ 0 ].m_ours == -2 &&
			                      !drops[ 0 ].m_checked;

			// on the path from the drop: between packets, falling (on the curve
			// through them), and still at the end.
			path_t     path{ };
			const bool falling = path_at( drops[ 0 ].m_path, 134, path ) && path.m_position.m_x == 60.0f &&
			                     path.m_position.m_z < 27.0f && path.m_position.m_z > 18.0f &&
			                     path.m_velocity.m_z < 0.0f && path.m_velocity.m_x == 0.0f &&
			                     path.m_angles.m_y == 90.0f;
			const bool still = path_at( drops[ 0 ].m_path, 145, path ) && path.m_position.m_z == 18.0f &&
			                   path.m_velocity.m_x == 0.0f && path.m_velocity.m_z == 0.0f;
			const bool first = first_drop( drops, 100 ) == 0 && first_drop( drops, 192 ) == 0 &&
			                   first_drop( drops, 193 ) == 1 && first_drop( drops, 300 ) == 1 &&
			                   first_drop( drops, 301 ) == 2;

			// our entities: the run's index holds a cube near its place; else
			// the nearest cube within reach, never a button or one too far.
			drop_world_t world;
			world.m_entities.resize( 200 );
			world.m_entities[ 104 ]  = { "prop_weighted_cube", { 70.0f, 0.0f, 30.0f }, { }, {} };
			world.m_entities[ 50 ]   = { "prop_weighted_cube", { 400.0f, 0.0f, 0.0f }, { }, {} };
			world.m_entities[ 51 ]   = { "prop_floor_button", { 0.0f, 0.0f, 0.0f }, { }, {} };
			world.m_entities[ 52 ]   = { "prop_physics_override", { 10.0f, 0.0f, 0.0f }, { }, {} };
			const entity_fn_t lookup = []( void* context, std::int32_t index, server_entity_t& entity ) {
				const auto& found = *static_cast< drop_world_t* >( context );
				if( index < 0 || static_cast< std::size_t >( index ) >= found.m_entities.size( ) ||
				    !found.m_entities[ static_cast< std::size_t >( index ) ].m_class )
					return false;

				entity = found.m_entities[ static_cast< std::size_t >( index ) ];
				return true;
			};

			const bool own     = match_entity( 104, { 60.0f, 0.0f, 30.0f }, lookup, &world ) == 104;
			const bool nearest = match_entity( 7, { 0.0f, 0.0f, 0.0f }, lookup, &world ) == 52 &&
			                     match_entity( 7, { 390.0f, 0.0f, 0.0f }, lookup, &world ) == 50;
			const bool far = match_entity( 104, { 0.0f, 0.0f, 700.0f }, lookup, &world ) == -1 &&
			                 match_entity( 104, { }, nullptr, nullptr ) == -1 &&
			                 match_entity( 104, { 0.0f, 0.0f, 400.0f }, lookup, &world ) ==
			                     104;  // its own index farther
			const bool carries = carriable( "prop_weighted_cube" ) && carriable( "prop_physics" ) &&
			                     carriable( "npc_portal_turret_floor" ) && carriable( "prop_monster_box" ) &&
			                     !carriable( "prop_floor_button" ) && !carriable( "player" ) && !carriable( nullptr );

			const bool matching = own && nearest && far && carries;
			if( !( timeline && falling && still && first && matching ) )
				std::printf( "    partner drops: timeline %d (%zu) falling %d still %d first %d own %d nearest %d far "
				             "%d carries %d\n",
				             timeline, drops.size( ), falling, still, first, own, nearest, far, carries );

			return timeline && falling && still && first && matching;
		}

		struct partner_rig_t {
			std::string                    m_path;
			recorded_partner::demo_state_t m_state{ recorded_partner::demo_state_t::ready };
			std::int32_t                   m_player{ -1 };
			command_source_fn_t            m_source{ };
			void*                          m_source_context{ };
			std::vector< vector_t >        m_teleports;  // moves
			std::vector< vector_t >        m_angles;     // a move's angles
			std::vector< vector_t >        m_placed;     // placements
			std::vector< vector_t >        m_placed_velocity;
			std::vector< std::string >     m_commands;
			std::vector< std::string >     m_toasts;
			std::vector< std::string >     m_maps;                // the maps a demo was asked for
			std::vector< robot_t >         m_robots;              // and the robots
			std::string                    m_blue_path;           // blue's demo, when not the same file
			std::string                    m_no_demo;             // a map whose run has no demo of the partner
			std::vector< std::string >     m_names;               // the scoreboard's partner names; "" gave it back
			std::int32_t                   m_partner_slot{ -1 };  // the recorded partner's player, for a test drive

			recorded_partner::RecordedPartner*
			                           m_partner{ };  // armed by a chamber start it asks for, as the client does
			std::vector< std::string > m_starts;

			recorded_partner::sources_t sources( Events& events, Config& config ) {
				recorded_partner::sources_t sources{ };
				sources.m_events = &events;
				sources.m_config = &config;
				sources.m_demo   = []( void* context, const char* map, robot_t robot, char* path, std::size_t size,
                                     std::int32_t* ticks ) {
                    auto& rig = *static_cast< partner_rig_t* >( context );
                    rig.m_maps.emplace_back( map );
                    rig.m_robots.push_back( robot );

                    if( rig.m_no_demo == map )
                        return recorded_partner::demo_state_t::no_demo;
                    copy_text( path, size,
                               robot == robot_t::blue && !rig.m_blue_path.empty( ) ? rig.m_blue_path.c_str( )
					                                                                 : rig.m_path.c_str( ) );

                    if( ticks )
                        *ticks = 60 - recorded_partner::demo_tail;

                    return rig.m_state;
				};

				sources.m_set_source = []( void* context, std::int32_t player, command_source_fn_t source,
				                           void* source_context ) {
					auto& rig            = *static_cast< partner_rig_t* >( context );
					rig.m_player         = player;
					rig.m_source         = source;
					rig.m_source_context = source_context;

					return true;
				};

				sources.m_teleport = []( void* context, std::int32_t, const vector_t* position, const vector_t* angles,
				                         const vector_t* ) {
					auto& rig = *static_cast< partner_rig_t* >( context );

					if( position ) {
						rig.m_teleports.push_back( *position );
						rig.m_angles.push_back( angles ? *angles : vector_t{ } );
					}

					return true;
				};

				sources.m_place = []( void* context, std::int32_t, const vector_t& position,
				                      const vector_t& velocity ) {
					auto& rig = *static_cast< partner_rig_t* >( context );
					rig.m_placed.push_back( position );
					rig.m_placed_velocity.push_back( velocity );

					return true;
				};

				sources.m_run = []( void* context, const char* command ) {
					static_cast< partner_rig_t* >( context )->m_commands.emplace_back( command );
					return true;
				};

				sources.m_toast = []( void* context, const char* text ) {
					static_cast< partner_rig_t* >( context )->m_toasts.emplace_back( text );
				};

				sources.m_sweep = []( void*, const vector_t&, const vector_t&, const vector_t&, const vector_t&,
				                      const std::int32_t*, std::size_t, std::int32_t, sweep_t& out ) {
					out = { };
					return true;
				};

				sources.m_name = []( void* context, const char* name ) {
					static_cast< partner_rig_t* >( context )->m_names.emplace_back( name ? name : "" );
					return true;
				};

				sources.m_start = []( void* context, const char* map ) {
					auto& rig = *static_cast< partner_rig_t* >( context );
					rig.m_starts.emplace_back( map );

					return rig.m_partner && rig.m_partner->arm( map );
				};

				sources.m_context = this;
				return sources;
			}
		};

		// #797, #1108, #1129: armed for a map, the partner's demo is read, the
		// level's start sets its commands on orange, it is placed on its run
		// every tick (a teleport when far off), its shots are
		// its commands', the run's end is said, and leaving practice hands the
		// controls back.
		bool test_recorded_partner( ) {
			TempFolder    folder{ "recorded_partner" };
			partner_rig_t rig;
			rig.m_path      = folder.file( "partner.dem" );
			rig.m_blue_path = folder.file( "blue.dem" );
			write_file( rig.m_path, partner_demo( ) );
			write_file( rig.m_blue_path, partner_demo( ) );
			Events                            events;
			Config                            config;
			recorded_partner::RecordedPartner partner;

			if( !partner.install( rig.sources( events, config ) ) )
				return false;

			const bool off = !partner.arm( "mp_coop_doors" );
			partner.set_enabled( true );
			const bool refused = !partner.arm( "sp_a1_intro1" ) && partner.arm( "mp_coop_doors" );

			// the demo is read on its own thread; frames take it.
			game_state_t state{ };
			copy_text( state.m_map, sizeof( state.m_map ), "mp_coop_doors" );
			state.m_tick = 990;
			const frame_event_t frame{ 1, 0.016f, &state };

			for( int wait = 0; wait < 200 && rig.m_player < 0; ++wait ) {
				events.dispatch( frame );
				events.dispatch( level_start_event_t{ "mp_coop_doors", 1000 } );
				std::this_thread::sleep_for( std::chrono::milliseconds( 10 ) );
			}

			for( int wait = 0; wait < 200; ++wait ) {
				events.dispatch( frame );
				player_command_t probe{ };
				if( rig.m_source && rig.m_source( rig.m_source_context, 1005, probe ) )
					break;

				std::this_thread::sleep_for( std::chrono::milliseconds( 10 ) );
			}

			// #954: the other robot's demo is asked for too, for the run's
			// timer; this one has none, so the run is still placed by its time.
			const bool orange = rig.m_player == 1 && rig.m_commands.empty( ) && rig.m_robots.size( ) >= 2 &&
			                    rig.m_robots[ 0 ] == robot_t::orange && rig.m_robots[ 1 ] == robot_t::blue;

			// the run starts at the server's 540 (the last packet's 600 less
			// its 60 ticks with the demo's tail): our 1005 is the run's 545, the command made for it.
			player_command_t command{ };
			const bool driven = rig.m_source( rig.m_source_context, 1005, command ) && command.m_angles.m_y == 545.0f &&
			                    command.m_forward == 175.0f && !rig.m_source( rig.m_source_context, 999, command ) &&
			                    rig.m_source( rig.m_source_context, 1061, command ) &&
			                    !rig.m_source( rig.m_source_context, 1062, command );

			// near its run: placed at x 50, between the packets after the
			// commands made for the run's 549 and 551, with the run's 60 a
			// second; far off: a teleport to x 51,
			// once per tick, with no notice.
			state.m_partner.m_known    = true;
			state.m_partner.m_position = { 46.0f, 0.0f, 0.0f };
			state.m_tick               = 1010;
			events.dispatch( frame );
			const bool stayed = rig.m_teleports.empty( ) && rig.m_placed.size( ) == 1 &&
			                    std::fabs( rig.m_placed[ 0 ].m_x - 50.0f ) < 0.001f &&
			                    std::fabs( rig.m_placed_velocity[ 0 ].m_x - 60.0f ) < 0.001f;
			state.m_partner.m_position = { 500.0f, 0.0f, 0.0f };
			state.m_tick               = 1011;
			events.dispatch( frame );
			events.dispatch( frame );
			const bool far = rig.m_teleports.size( ) == 1 && std::fabs( rig.m_teleports[ 0 ].m_x - 51.0f ) < 0.001f &&
			                 rig.m_placed.size( ) == 1 && rig.m_toasts.empty( );

			// the command made for 561 presses attack with the run's view; the
			// partner isn't moved for it.
			player_command_t shot{ };
			rig.m_source( rig.m_source_context, 1021, shot );
			const bool fired = ( shot.m_buttons & button_attack ) != 0 && shot.m_angles.m_y == 561.0f &&
			                   rig.m_teleports.size( ) == 1;

			// past its last command (made for 601), the run's end is said once.
			state.m_tick = 1062;
			events.dispatch( frame );
			state.m_tick = 1063;
			events.dispatch( frame );
			const bool ended = rig.m_toasts.size( ) == 1 && rig.m_toasts[ 0 ].find( "ended" ) != std::string::npos &&
			                   rig.m_teleports.size( ) == 1;

			// run mode: the controls go back.
			events.dispatch( mode_changed_event_t{ run_mode_t::run, run_mode_t::practice } );
			const bool stopped = !partner.armed( ) && rig.m_source == nullptr;

			// blue: the player takes orange at the level's start.
			config.set_text( config.find( recorded_partner::robot_setting ), "blue" );
			partner.arm( "mp_coop_doors" );
			events.dispatch( level_start_event_t{ "mp_coop_doors", 2000 } );
			const bool blue = rig.m_player == 0 && rig.m_commands.size( ) == 1 &&
			                  rig.m_commands[ 0 ] == "p2sr_switch_robot";

			// a single-player map: the session ends.
			events.dispatch( map_loaded_event_t{ "sp_a1_intro1" } );
			const bool other_map = !partner.armed( ) && !partner.session( ) && rig.m_source == nullptr;
			partner.remove( );
			std::printf( "    recorded partner: off %d refused %d orange %d driven %d stayed %d far %d fired %d ended "
			             "%d stopped %d blue %d other %d\n",
			             off, refused, orange, driven, stayed, far, fired, ended, stopped, blue, other_map );

			return off && refused && orange && driven && stayed && far && fired && ended && stopped && blue &&
			       other_map;
		}

		// takes the partner's demo for a map: frames until the source drives
		// the partner at the level's tick 5.
		bool partner_drives( Events& events, partner_rig_t& rig, const char* map, std::int32_t start ) {
			game_state_t state{ };
			copy_text( state.m_map, sizeof( state.m_map ), map );
			state.m_tick = start;
			const frame_event_t frame{ 1, 0.016f, &state };
			events.dispatch( level_start_event_t{ map, start } );

			for( int wait = 0; wait < 200; ++wait ) {
				events.dispatch( frame );
				player_command_t probe{ };
				if( rig.m_source && rig.m_source( rig.m_source_context, start + 5, probe ) )
					return true;

				std::this_thread::sleep_for( std::chrono::milliseconds( 10 ) );
			}

			return false;
		}

		// #1497: Adaptive is the default, and what a timing no longer there reads
		// as. a savestate from while the partner stood puts the standing clock
		// back, one from after it the clock that goes on; Exact from the next
		// level start.
		bool test_recorded_partner_waits( ) {
			TempFolder    folder{ "recorded_partner_waits" };
			partner_rig_t rig;
			rig.m_path = folder.file( "partner.dem" );
			write_file( rig.m_path, partner_demo( ) );
			Events events;
			Config config;
			write_file( folder.file( settings_file_name ), "version = 3\nrecorded_partner_timing = no_longer\n" );
			const bool                        loaded = config.load( folder.path( ) );
			recorded_partner::RecordedPartner partner;

			if( !partner.install( rig.sources( events, config ) ) )
				return false;

			partner.set_enabled( true );
			const setting_id_t timing   = config.find( recorded_partner::timing_setting );
			const bool         defaults = loaded && timing != invalid_setting &&
			                      std::strcmp( config.text( timing ), "adaptive" ) == 0 &&
			                      recorded_partner::timing_setting_info( ).m_default_text == std::string( "adaptive" );

			// the run starts at the server's 540: it stands at 586, our 1046, for 150 ticks.
			const bool drives = defaults && partner.arm( "mp_coop_doors" ) &&
			                    partner_drives( events, rig, "mp_coop_doors", 1000 ) && partner.test_hold( 46, 150 );

			game_state_t state{ };
			copy_text( state.m_map, sizeof( state.m_map ), "mp_coop_doors" );
			state.m_partner.m_known    = true;
			state.m_partner.m_position = { 42.0f, 0.0f, 0.0f };
			const frame_event_t frame{ 1, 0.016f, &state };
			const auto          play = [ & ]( std::int32_t first, std::int32_t last ) {
                for( state.m_tick = first; state.m_tick <= last; ++state.m_tick )
                    events.dispatch( frame );
			};

			const auto forward = [ & ]( std::int32_t tick ) {
				player_command_t command{ };
				return rig.m_source && rig.m_source( rig.m_source_context, tick, command ) ? command.m_forward : -1.0f;
			};

			play( 1001, 1150 );
			const bool waiting = forward( 1150 ) == 0.0f && partner.waited( ) > 0;
			partner.savestate_done( false, 1, true );
			play( 1151, 1200 );
			const bool goes = forward( 1201 ) == 175.0f;
			partner.savestate_done( false, 2, true );

			partner.savestate_done( true, 1, true );
			play( 1151, 1160 );
			bool kept = forward( 1160 ) == 0.0f;
			partner.savestate_done( true, 2, true );
			play( 1201, 1202 );
			kept = kept && forward( 1202 ) == 175.0f;

			char body[ 32 ]{ };
			partner.body_status( body, sizeof( body ) );
			const bool adaptive = std::strcmp( body, "exact" ) != 0;
			config.set_text( timing, "strict" );
			events.dispatch( level_start_event_t{ "mp_coop_doors", 2000 } );
			partner.body_status( body, sizeof( body ) );
			const bool exact = adaptive && std::strcmp( body, "exact" ) == 0 && rig.m_toasts.empty( );
			partner.remove( );

			if( !( drives && waiting && goes && kept && exact ) )
				std::printf( "    partner waits: drives %d waiting %d goes %d kept %d exact %d (%zu toasts)\n", drives,
				             waiting, goes, kept, exact, rig.m_toasts.size( ) );

			return drives && waiting && goes && kept && exact;
		}

		// #856: the guest's taunt, its ping without a place and its countdown
		// play as the second player's commands at the run's ticks, each once;
		// a restart plays them again; after a jump ahead the skipped ones
		// don't. an old file's switch for them is ignored.
		bool test_recorded_partner_signals( ) {
			TempFolder    folder{ "recorded_partner_signals" };
			partner_rig_t rig;
			rig.m_path = folder.file( "partner.dem" );
			write_file( rig.m_path, partner_demo( true ) );
			write_file( folder.file( "settings.ini" ), "version = 3\nrecorded_partner_pings = 0\n" );
			Events                            events;
			Config                            config;
			recorded_partner::RecordedPartner partner;

			if( !config.load( folder.path( ) ) || !partner.install( rig.sources( events, config ) ) ||
			    config.find( "recorded_partner_pings" ) != invalid_setting )
				return false;

			partner.set_enabled( true );
			partner.arm( "mp_coop_doors" );

			if( !partner_drives( events, rig, "mp_coop_doors", 1000 ) )
				return false;

			game_state_t state{ };
			copy_text( state.m_map, sizeof( state.m_map ), "mp_coop_doors" );
			state.m_partner.m_known = true;
			const frame_event_t frame{ 1, 0.016f, &state };
			const auto          play = [ & ]( std::int32_t from, std::int32_t to ) {
                for( std::int32_t tick = from; tick <= to; ++tick ) {
                    state.m_tick = tick;
                    events.dispatch( frame );
                }
			};

			// the run starts at the server's 540: its 560 is our 1020.
			play( 1001, 1019 );
			const bool early = rig.m_commands.empty( );
			play( 1020, 1045 );
			const bool played = rig.m_commands.size( ) == 3 && rig.m_commands[ 0 ] == "cmd2 taunt laugh" &&
			                    rig.m_commands[ 1 ].rfind( "cmd1 script ", 0 ) == 0 &&
			                    rig.m_commands[ 1 ].find( R"("Command","signify look -1 0 ")" ) != std::string::npos &&
			                    rig.m_commands[ 2 ] ==
			                        "cmd2 signify countdown -1 3.00 -300.00 400.00 20.00 0.000 0.000 1.000";

			// a restart: again.
			events.dispatch( level_start_event_t{ "mp_coop_doors", 2000 } );
			play( 2001, 2045 );
			const bool again = rig.m_commands.size( ) == 6 && rig.m_commands[ 3 ] == rig.m_commands[ 0 ];

			// a jump past the taunt and the point skips them.
			events.dispatch( level_start_event_t{ "mp_coop_doors", 4000 } );
			play( 4001, 4001 );
			play( 4035, 4045 );
			const bool jumped = rig.m_commands.size( ) == 7 && rig.m_commands[ 6 ] == rig.m_commands[ 2 ];
			partner.remove( );

			if( !( early && played && again && jumped ) )
				std::printf( "    partner signals: early %d played %d again %d jumped %d (%zu commands)\n", early,
				             played, again, jumped, rig.m_commands.size( ) );

			return early && played && again && jumped;
		}

		// #856: the console lines: a taunt and a whole ping as cmd<n>; a ping
		// without a place as three script lines that trace from the partner's
		// eye along the view; names the game wouldn't take and other slots are
		// refused.
		bool test_partner_signal_commands( ) {
			using recorded_partner::signal_command;
			demos::demo_signal_t signal{ };
			signal.m_kind = demos::signal_kind_t::taunt;
			copy_text( signal.m_name, sizeof( signal.m_name ), "robotDance" );
			std::string command;
			const bool  taunt = signal_command( signal, 0, { }, command ) && command == "cmd1 taunt robotDance";

			signal.m_kind     = demos::signal_kind_t::ping;
			signal.m_delay    = 0.5f;
			signal.m_position = { 1.0f, -2.5f, 64.0f };
			signal.m_normal   = { 1.0f, 0.0f, 0.0f };
			copy_text( signal.m_name, sizeof( signal.m_name ), "box_pickup" );
			const bool ping = signal_command( signal, 1, { }, command ) &&
			                  command == "cmd2 signify box_pickup -1 0.50 1.00 -2.50 64.00 1.000 0.000 0.000";

			signal.m_kind = demos::signal_kind_t::point;
			copy_text( signal.m_name, sizeof( signal.m_name ), "look" );
			const bool  looked = signal_command( signal, 0, { 90.0f, 0.0f, 0.0f }, command );
			std::size_t lines{ }, longest{ }, start{ };
			while( start <= command.size( ) ) {
				const std::size_t end = std::min( command.find( '\n', start ), command.size( ) );
				longest               = std::max( longest, end - start );
				++lines;
				start = end + 1;
			}

			// straight down: the view ray reaches 8192 below the eye.
			const bool point = looked && lines == 3 && longest < 512 &&
			                   command.find( R"({::p2sr_e<-Entities.FindByClassname(null,"player")})" ) !=
			                       std::string::npos &&
			                   command.find( "{::p2sr_a<-Vector(0.00,0.00,-8192.00)}" ) != std::string::npos &&
			                   command.find( R"("Command","signify look -1 0 ")" ) != std::string::npos &&
			                   command.find( ';' ) == std::string::npos;

			copy_text( signal.m_name, sizeof( signal.m_name ), "look;quit" );
			const bool refused = !signal_command( signal, 0, { }, command ) && command.empty( ) &&
			                     ( copy_text( signal.m_name, sizeof( signal.m_name ), "look" ), true ) &&
			                     !signal_command( signal, 2, { }, command );

			const std::vector< recorded_partner::partner_signal_t > signals{
			    { 10, "a" }, { 20, "b" }, { 20, "c" }, { 30, "d" } };

			const bool found = recorded_partner::first_signal( signals, 5 ) == 0 &&
			                   recorded_partner::first_signal( signals, 20 ) == 1 &&
			                   recorded_partner::first_signal( signals, 21 ) == 3 &&
			                   recorded_partner::first_signal( signals, 31 ) == 4;
			if( !( taunt && ping && point && refused && found ) )
				std::printf(
				    "    signal commands: taunt %d ping %d point %d (%zu lines, longest %zu) refused %d found %d\n%s\n",
				    taunt, ping, point, lines, longest, refused, found, command.c_str( ) );

			return taunt && ping && point && refused && found;
		}

		// #854: the partner belongs to the session: a second coop map arms
		// it for that map (a restart keeps it), a map without a demo plays
		// without one and the next has one again; a single-player map, the
		// menu, run mode or the feature off ends the session, and only the
		// menu leaves it for the end screen's Next chamber.
		bool test_recorded_partner_session( ) {
			TempFolder    folder{ "recorded_partner_session" };
			partner_rig_t rig;
			rig.m_path = folder.file( "partner.dem" );
			write_file( rig.m_path, partner_demo( ) );
			Events                            events;
			Config                            config;
			recorded_partner::RecordedPartner partner;

			if( !partner.install( rig.sources( events, config ) ) )
				return false;

			partner.set_enabled( true );

			// Doors, then Buttons: each map's demo, and the partner plays it.
			const bool doors = partner.arm( "mp_coop_doors" ) && partner.session( ) &&
			                   partner_drives( events, rig, "mp_coop_doors", 1000 );
			events.dispatch( map_loaded_event_t{ "mp_coop_doors" } );
			const bool restart = partner.armed( ) && rig.m_maps.back( ) == "mp_coop_doors" && rig.m_source != nullptr;
			events.dispatch( map_loaded_event_t{ "mp_coop_race_2" } );
			const bool buttons = partner.armed( ) && partner.session( ) && rig.m_maps.back( ) == "mp_coop_race_2" &&
			                     rig.m_source == nullptr && partner_drives( events, rig, "mp_coop_race_2", 3000 );

			// a map without a demo of the partner: none, and it says so; the
			// session goes on, and the next map has one again.
			rig.m_no_demo = "mp_coop_laser_2";
			events.dispatch( map_loaded_event_t{ "mp_coop_laser_2" } );
			events.dispatch( level_start_event_t{ "mp_coop_laser_2", 4000 } );
			player_command_t probe{ };
			const bool       no_demo = partner.session( ) && !rig.m_toasts.empty( ) &&
			                     rig.m_toasts.back( ).find( "no demo" ) != std::string::npos &&
			                     !( rig.m_source && rig.m_source( rig.m_source_context, 4005, probe ) );
			events.dispatch( map_loaded_event_t{ "mp_coop_rat_maze" } );
			const bool next = partner_drives( events, rig, "mp_coop_rat_maze", 5000 );

			// the menu: the session ends, and Next chamber may carry it on
			// until a map loads.
			game_state_t menu{ };
			events.dispatch( frame_event_t{ 1, 0.016f, &menu } );
			const bool at_menu = !partner.session( ) && !partner.armed( ) && rig.m_source == nullptr &&
			                     partner.left_to_menu( );
			events.dispatch( map_loaded_event_t{ "mp_coop_rat_maze" } );
			const bool menu_gone = !partner.left_to_menu( ) && !partner.armed( );

			// started from a map, the menu before its load doesn't end it.
			const bool rearmed = partner.arm( "mp_coop_doors" );
			events.dispatch( frame_event_t{ 1, 0.016f, &menu } );
			const bool before_load = rearmed && partner.session( ) && partner.armed( ) && !partner.left_to_menu( );

			// a single-player map, run mode and the feature off end it too,
			// without carrying it on.
			events.dispatch( map_loaded_event_t{ "sp_a1_intro1" } );
			const bool single = !partner.session( ) && !partner.armed( ) && !partner.left_to_menu( );
			partner.arm( "mp_coop_doors" );
			events.dispatch( mode_changed_event_t{ run_mode_t::run, run_mode_t::practice } );
			const bool run_mode = !partner.session( ) && !partner.left_to_menu( );
			partner.arm( "mp_coop_doors" );
			partner.set_enabled( false );
			const bool feature_off = !partner.session( ) && !partner.armed( );
			events.dispatch( map_loaded_event_t{ "mp_coop_race_2" } );
			const bool stays_off = !partner.armed( );
			partner.remove( );
			std::printf( "    recorded partner session: doors %d restart %d buttons %d no demo %d next %d menu %d gone "
			             "%d before load %d single %d run %d off %d %d\n",
			             doors, restart, buttons, no_demo, next, at_menu, menu_gone, before_load, single, run_mode,
			             feature_off, stays_off );

			return doors && restart && buttons && no_demo && next && at_menu && menu_gone && before_load && single &&
			       run_mode && feature_off && stays_off;
		}

		// #855: the row reads from the player's side (You play) while its
		// stored value stays the partner's robot, so a saved config keeps the
		// same partner; an orange partner takes its runner's name (the demo's
		// client) on the scoreboard, and a blue one, the first player, doesn't.
		bool test_recorded_partner_you_play( ) {
			TempFolder    folder{ "recorded_partner_you_play" };
			partner_rig_t rig;
			rig.m_path = folder.file( "partner.dem" );
			write_file( rig.m_path, partner_demo( ) );
			write_file( folder.file( "config.ini" ), "version = 2\nrecorded_partner_robot = \"blue\"\n" );
			Events                            events;
			Config                            config;
			recorded_partner::RecordedPartner partner;

			if( !config.load( folder.path( ) ) || !partner.install( rig.sources( events, config ) ) )
				return false;

			partner.set_enabled( true );

			const setting_id_t    setting = config.find( recorded_partner::robot_setting );
			const setting_info_t* info    = config.info( setting );
			const bool row = info && std::strcmp( info->m_label, "You play" ) == 0 && info->m_choice_count == 2 &&
			                 std::strcmp( info->m_choices[ 0 ].m_id, "orange" ) == 0 &&
			                 std::strcmp( info->m_choices[ 0 ].m_label, "Blue (Atlas)" ) == 0 &&
			                 std::strcmp( info->m_choices[ 1 ].m_id, "blue" ) == 0 &&
			                 std::strcmp( info->m_choices[ 1 ].m_label, "Orange (P-body)" ) == 0;

			// the saved "blue": the partner plays blue, the player takes orange, no name.
			const bool kept = std::strcmp( config.text( setting ), "blue" ) == 0 && partner.arm( "mp_coop_doors" ) &&
			                  partner_drives( events, rig, "mp_coop_doors", 1000 ) && rig.m_player == 0 &&
			                  rig.m_commands.size( ) == 1 && rig.m_commands[ 0 ] == "p2sr_switch_robot" &&
			                  rig.m_names.empty( );

			// You play Blue: an orange partner, named after its runner until the session ends.
			config.set_text( setting, "orange" );
			const bool named = partner.arm( "mp_coop_doors" ) && partner_drives( events, rig, "mp_coop_doors", 2000 ) &&
			                   rig.m_player == 1 && rig.m_commands.size( ) == 1 && !rig.m_names.empty( ) &&
			                   rig.m_names.back( ) == "player";
			events.dispatch( level_start_event_t{ "mp_coop_doors", 3000 } );
			const bool restart = rig.m_names.back( ) == "player";
			partner.stop( );
			const bool        given_back = rig.m_names.back( ).empty( );
			const std::size_t names      = rig.m_names.size( );
			partner.stop( );
			const bool once = rig.m_names.size( ) == names;
			partner.remove( );
			std::printf( "    recorded partner you play: row %d kept %d named %d restart %d given back %d once %d\n",
			             row, kept, named, restart, given_back, once );

			return row && kept && named && restart && given_back && once;
		}

		// You play changed while a session's chamber runs starts it again, once,
		// with the partner on the other robot; not when it is changed back
		// before a frame, while loading, on another map or without a session.
		bool test_recorded_partner_role_switch( ) {
			TempFolder    folder{ "recorded_partner_role_switch" };
			partner_rig_t rig;
			rig.m_path = folder.file( "partner.dem" );
			write_file( rig.m_path, partner_demo( ) );
			Events                            events;
			Config                            config;
			recorded_partner::RecordedPartner partner;

			if( !partner.install( rig.sources( events, config ) ) )
				return false;

			partner.set_enabled( true );
			rig.m_partner = &partner;

			game_state_t state{ };
			copy_text( state.m_map, sizeof( state.m_map ), "mp_coop_doors" );
			state.m_tick     = 1010;
			const auto frame = [ & ] { events.dispatch( frame_event_t{ 1, 0.016f, &state } ); };

			partner.set_player_robot( robot_t::orange );
			frame( );
			const bool no_session = rig.m_starts.empty( );
			partner.set_player_robot( robot_t::blue );

			const bool blue = partner.arm( "mp_coop_doors" ) && partner_drives( events, rig, "mp_coop_doors", 1000 ) &&
			                  partner.slot( ) == 1 && rig.m_commands.empty( );
			partner.set_player_robot( robot_t::orange );
			partner.set_player_robot( robot_t::blue );
			frame( );
			const bool taken_back = blue && rig.m_starts.empty( ) && partner.slot( ) == 1;

			partner.set_player_robot( robot_t::orange );
			state.m_loading = true;
			frame( );
			const bool loading = rig.m_starts.empty( );
			state.m_loading    = false;
			frame( );
			frame( );
			const bool once = rig.m_starts.size( ) == 1 && rig.m_starts[ 0 ] == "mp_coop_doors" && partner.session( ) &&
			                  partner.slot( ) == 0;
			const bool orange = partner_drives( events, rig, "mp_coop_doors", 2000 ) && rig.m_player == 0 &&
			                    rig.m_commands.size( ) == 1 && rig.m_commands[ 0 ] == "p2sr_switch_robot";

			// the next chamber keeps the new role without another start.
			events.dispatch( map_loaded_event_t{ "mp_coop_race_2" } );
			const bool next = partner_drives( events, rig, "mp_coop_race_2", 3000 ) && rig.m_player == 0 &&
			                  rig.m_starts.size( ) == 1;

			// a run without the other robot's demo says so and starts no second time; the way back starts it again.
			rig.m_no_demo = "mp_coop_race_2";
			copy_text( state.m_map, sizeof( state.m_map ), "mp_coop_race_2" );
			partner.set_player_robot( robot_t::blue );
			frame( );
			frame( );
			const bool no_demo = rig.m_starts.size( ) == 2 && !rig.m_toasts.empty( ) &&
			                     rig.m_toasts.back( ).find( "no demo" ) != std::string::npos && partner.session( );
			rig.m_no_demo.clear( );
			partner.set_player_robot( robot_t::orange );
			frame( );
			const bool back = rig.m_starts.size( ) == 3 && partner_drives( events, rig, "mp_coop_race_2", 4000 ) &&
			                  rig.m_player == 0;
			partner.remove( );
			std::printf( "    recorded partner role switch: no session %d taken back %d loading %d once %d orange %d "
			             "next %d no demo %d back %d\n",
			             no_session, taken_back, loading, once, orange, next, no_demo, back );

			return no_session && taken_back && loading && once && orange && next && no_demo && back;
		}

		// #857: the Practice screen's view: You play reads and writes the
		// stored partner robot, and the demo is asked for the partner's side,
		// except while the partner in play waits for another map's.
		bool test_recorded_partner_practice_view( ) {
			partner_rig_t rig;
			rig.m_state = recorded_partner::demo_state_t::downloading;
			Events                            events;
			Config                            config;
			recorded_partner::RecordedPartner partner;
			const bool off = partner.demo( "mp_coop_doors" ) == recorded_partner::demo_state_t::unknown &&
			                 partner.player_robot( ) == robot_t::blue;

			if( !partner.install( rig.sources( events, config ) ) )
				return false;

			partner.set_enabled( true );

			const setting_id_t setting = config.find( recorded_partner::robot_setting );
			const bool         blue    = partner.player_robot( ) == robot_t::blue &&
			                  std::strcmp( config.text( setting ), "orange" ) == 0;
			partner.set_player_robot( robot_t::orange );
			const bool orange = partner.player_robot( ) == robot_t::orange &&
			                    std::strcmp( config.text( setting ), "blue" ) == 0;
			partner.set_player_robot( robot_t::none );
			const bool kept = partner.player_robot( ) == robot_t::orange;

			const bool asked = partner.demo( "mp_coop_doors" ) == recorded_partner::demo_state_t::downloading &&
			                   rig.m_maps.size( ) == 1 && rig.m_maps[ 0 ] == "mp_coop_doors";

			// the partner in play waits for Doors: Lasers isn't asked for.
			const bool armed = partner.arm( "mp_coop_doors" );
			rig.m_maps.clear( );
			const bool waits = partner.demo( "mp_coop_lasers" ) == recorded_partner::demo_state_t::unknown &&
			                   rig.m_maps.empty( ) &&
			                   partner.demo( "mp_coop_doors" ) == recorded_partner::demo_state_t::downloading &&
			                   rig.m_maps.size( ) == 1;
			partner.remove( );
			std::printf(
			    "    recorded partner practice view: off %d blue %d orange %d kept %d asked %d armed %d waits %d\n",
			    off, blue, orange, kept, asked, armed, waits );

			return off && blue && orange && kept && asked && armed && waits;
		}

		// #915: two replays drive two players at once, each from its own demo
		// on its own clock through its own command source; a player far off
		// is moved alone; letting one go keeps the other's.
		bool test_replay_two_slots( ) {
			using namespace recorded_partner;
			struct rig_t {
				command_source_fn_t         m_source[ 2 ]{ };
				void*                       m_context[ 2 ]{ };
				std::vector< std::int32_t > m_moved;  // the players teleported
			} rig;
			replay_sources_t sources{ };
			sources.m_set_source = []( void* context, std::int32_t player, command_source_fn_t source,
			                           void* source_context ) {
				auto& rig = *static_cast< rig_t* >( context );

				if( player < 0 || player > 1 )
					return false;

				rig.m_source[ player ]  = source;
				rig.m_context[ player ] = source_context;

				return true;
			};

			sources.m_teleport = []( void* context, std::int32_t player, const vector_t*, const vector_t*,
			                         const vector_t* ) {
				static_cast< rig_t* >( context )->m_moved.push_back( player );
				return true;
			};

			sources.m_run     = []( void*, const char* ) { return true; };
			sources.m_place   = []( void*, std::int32_t, const vector_t&, const vector_t& ) { return true; };
			sources.m_context = &rig;

			// one demo, two runs, to its end: 60 ticks from the server's 540, 30
			// from 570.
			const std::string demo  = partner_demo( );
			const auto*       bytes = reinterpret_cast< const std::uint8_t* >( demo.data( ) );
			replay_demo_t     blue, orange;
			const bool        read = read_replay( bytes, demo.size( ), 0, 60 - demo_tail, blue ) &&
			                  read_replay( bytes, demo.size( ), 1, 30 - demo_tail, orange ) &&
			                  blue.m_run_start == 540 && orange.m_run_start == 570 &&
			                  std::strcmp( blue.m_map, "mp_coop_doors" ) == 0;
			Replay first, second;
			first.set_sources( sources, "test" );
			second.set_sources( sources, "test" );
			blue.m_timer_start = blue.m_run_start;  // as if its timer was read
			first.use( blue, 0 );
			second.use( orange, 1 );
			const bool both = first.start( 1000 ) && second.start( 2000 ) && rig.m_context[ 0 ] == &first &&
			                  rig.m_context[ 1 ] == &second;

			// our 1005 is the first run's 545, our 2005 the second's 575.
			player_command_t one{ }, other{ };
			const bool own = both && rig.m_source[ 0 ]( rig.m_context[ 0 ], 1005, one ) && one.m_angles.m_y == 545.0f &&
			                 rig.m_source[ 1 ]( rig.m_context[ 1 ], 2005, other ) && other.m_angles.m_y == 575.0f;

			// #916: our timer's start stands for the run's from then on.
			first.timer_started( 1003 );
			bool timer = first.start_tick( ) == 1003 && rig.m_source[ 0 ]( rig.m_context[ 0 ], 1008, one ) &&
			             one.m_angles.m_y == 545.0f && second.start_tick( ) == 2000;

			// each tick, the run is where its timer counted as many ticks as
			// ours: a tick our timer missed holds the run back; a demo
			// without its timer keeps its start.
			first.timer_ticks( 1010, 7 );
			second.timer_ticks( 2010, 7 );
			const bool counted = first.start_tick( ) == 1003 && second.start_tick( ) == 2000;
			first.timer_ticks( 1010, -1 );
			const bool unknown = first.start_tick( ) == 1003;
			first.timer_started( 1000 );
			timer = timer && counted && unknown;

			player_state_t strayed{ };
			strayed.m_known    = true;
			strayed.m_position = { 500.0f, 0.0f, 0.0f };
			const bool moved   = first.follow( 1010, strayed ) == follow_t::none && rig.m_moved.size( ) == 1 &&
			                   rig.m_moved[ 0 ] == 0 && second.follow( 2010, strayed ) == follow_t::none &&
			                   rig.m_moved.size( ) == 2 && rig.m_moved[ 1 ] == 1 && first.jumps( ) == 1 &&
			                   second.jumps( ) == 1;

			first.release( );
			const bool released = !rig.m_source[ 0 ] && rig.m_source[ 1 ] && !first.started( ) && second.started( ) &&
			                      first.ready( );
			second.clear( );

			const bool cleared = !rig.m_source[ 1 ] && !second.ready( ) && second.slot( ) == -1;
			if( !( read && both && own && timer && moved && released && cleared ) )
				std::printf( "    replay two slots: read %d both %d own %d (%.0f %.0f) timer %d moved %d released %d "
				             "cleared %d\n",
				             read, both, own, static_cast< double >( one.m_angles.m_y ),
				             static_cast< double >( other.m_angles.m_y ), timer, moved, released, cleared );

			return read && both && own && timer && moved && released && cleared;
		}

		// #916: the run's own timer and crouch in its demo's packets, what
		// its player saw at a tick, and the test drive's crouch window.
		bool test_drive_run_state( ) {
			using namespace recorded_partner;

			// a timer counting from 96, sent from 100; restarted at 321 (as
			// a coop run's when the guest is in), one packet without it.
			const std::vector< demos::runner_state_t > single{ { 100, 4.0f / 60.0f, false, true },
			                                                   { 102, 6.0f / 60.0f, false, true },
			                                                   { 668, 572.0f / 60.0f, false, false } };
			const std::vector< demos::runner_state_t > coop{ { 112, 15.0f / 60.0f, false, true },
			                                                 { 300, 203.0f / 60.0f, false, true },
			                                                 { 322, 1.0f / 60.0f, true, true },
			                                                 { 323, -1.0f, true, false },
			                                                 { 1433, 1112.0f / 60.0f, false, false } };
			const float                                interval = 1.0f / 60.0f;
			const bool                                 timer =
			    demos::timer_start_tick( single, interval ) == 96 && demos::timer_start_tick( coop, interval ) == 321 &&
			    demos::timer_start_tick( { }, interval ) == -1 &&
			    demos::timer_start_tick( { { 10, -1.0f, false, false } }, interval ) == -1 &&
			    demos::timer_last_tick( coop ) == 1433 &&
			    demos::timer_last_tick( { { 10, 0.0f, false, false }, { 13, -1.0f, false, false } } ) == 10 &&
			    demos::timer_last_tick( { } ) == -1;
			const bool at = demos::runner_at( coop, 111 ) == nullptr && demos::runner_at( coop, 322 )->m_ducked &&
			                demos::runner_at( coop, 400 )->m_tick == 323 &&
			                demos::runner_at( coop, 5000 )->m_tick == 1433;
			const bool near = crouched_near( coop, 319 ) && crouched_near( coop, 900 ) && !crouched_near( coop, 318 ) &&
			                  !crouched_near( coop, 1436 ) && !crouched_near( { }, 5 );

			// the view: the packet's after the command, which has a portal's
			// turn; between a guest's packets, the command's own.
			std::vector< demos::demo_usercmd_t > commands( 3 );

			for( std::int32_t index = 0; index < 3; ++index ) {
				commands[ static_cast< std::size_t >( index ) ].m_tick                 = 600 + index;
				commands[ static_cast< std::size_t >( index ) ].m_command.m_angles.m_y = 10.0f *
				                                                                         static_cast< float >( index );
			}

			std::vector< demos::demo_moment_t > moments( 1 );
			moments[ 0 ].m_tick   = 597;
			moments[ 0 ].m_angles = { -10.0f, 170.0f, 0.0f };
			vector_t   view{ };
			const bool turned  = view_at( commands, moments, 4, 601, view ) && view.m_x == -10.0f && view.m_y == 170.0f;
			const bool command = view_at( commands, moments, 0, 602, view ) && view.m_y == 20.0f &&
			                     view_at( commands, moments, 0, 900, view ) && view.m_y == 20.0f &&
			                     !view_at( commands, moments, 0, 599, view );

			const bool apart = view_apart( { 0.0f, 179.0f, 0.0f }, { 0.5f, -179.0f, 0.0f } ) == 2.0f &&
			                   view_apart( { 3.0f, 10.0f, 0.0f }, { 0.0f, 10.0f, 0.0f } ) == 3.0f;
			if( !( timer && at && near && turned && command && apart ) )
				std::printf( "    drive run state: timer %d at %d near %d turned %d command %d apart %d\n", timer, at,
				             near, turned, command, apart );

			return timer && at && near && turned && command && apart;
		}

		// #919: what keeps a driven player's view steady: a view between two
		// of the run's ticks, the tick the client draws its player at, a
		// replay placing against the player's newest command, its view each
		// frame between the run's ticks, and the drawn motion against the
		// run's.
		// placed playback: the partner is put where its
		// run is each tick (a step further than jump_reach is a teleport) and
		// clear of the other player; our timer's start begins the timeline
		// again with fresh clocks; past the run's end it isn't placed.
		// without the engine's placement it doesn't start, and a placement
		// the game refuses stops it, said once.
		bool test_partner_placed( ) {
			using namespace recorded_partner;

			// a run going +x a unit a tick from 600 to 699.
			replay_demo_t demo{ };

			for( std::int32_t tick = 600; tick < 700; ++tick ) {
				const float          into = static_cast< float >( tick - 600 );
				demos::usercmd_t     command{ };
				demos::demo_moment_t moment{ };
				command.m_angles = { 0.0f, into, 0.0f };
				moment           = { tick, { into, 0.0f, 0.0f }, { 60.0f, 0.0f, 0.0f }, command.m_angles, 0, 0, tick };
				demo.m_commands.push_back( { tick, 0, command } );
				demo.m_moments.push_back( moment );
			}

			demo.m_run_start = 600;
			demo.m_lag       = 0;

			struct rig_t {
				command_source_fn_t        m_source{ };
				void*                      m_source_context{ };
				std::vector< vector_t >    m_placed;
				std::vector< vector_t >    m_teleported;
				bool                       m_refuse{ };
				std::vector< std::string > m_problems;
			} rig;
			replay_sources_t sources{ };
			sources.m_set_source = []( void* context, std::int32_t, command_source_fn_t source, void* source_context ) {
				auto& own            = *static_cast< rig_t* >( context );
				own.m_source         = source;
				own.m_source_context = source_context;

				return true;
			};

			sources.m_teleport = []( void* context, std::int32_t, const vector_t* position, const vector_t*,
			                         const vector_t* ) {
				if( position )
					static_cast< rig_t* >( context )->m_teleported.push_back( *position );

				return true;
			};

			sources.m_run   = []( void*, const char* ) { return true; };
			sources.m_place = []( void* context, std::int32_t, const vector_t& position, const vector_t& ) {
				auto& own = *static_cast< rig_t* >( context );
				own.m_placed.push_back( position );

				return !own.m_refuse;
			};

			sources.m_problem = []( void* context, const char* why ) {
				static_cast< rig_t* >( context )->m_problems.emplace_back( why );
			};

			sources.m_context = &rig;
			Replay           unplaced;
			replay_sources_t without = sources;
			without.m_place          = nullptr;
			unplaced.set_sources( without, "test" );
			unplaced.set_exact( true );
			replay_demo_t copy = demo;
			unplaced.use( copy, 0 );
			const bool closed = !unplaced.start( 1000 ) && !unplaced.started( );

			// Exact: a body (Adaptive) stops at the other player instead.
			Replay replay;
			replay.set_sources( sources, "test" );
			replay.set_exact( true );
			replay.use( demo, 0 );
			player_command_t command{ };
			const bool       started = closed && replay.start( 1000 ) && rig.m_source &&
			                     rig.m_source( rig.m_source_context, 1009, command );

			// near its run: placed where its newest command left the run.
			player_state_t player{ };
			player.m_known    = true;
			player.m_position = { 9.5f, 0.0f, 0.0f };
			replay.follow( 1010, player );
			const bool placed = rig.m_placed.size( ) == 1 && rig.m_placed[ 0 ].m_x == 9.0f && rig.m_teleported.empty( );

			// far off: a teleport, counted as a jump.
			player.m_position     = { 500.0f, 0.0f, 0.0f };
			const follow_t far    = replay.follow( 1011, player );
			const bool     jumped = far == follow_t::none && rig.m_teleported.size( ) == 1 &&
			                    rig.m_teleported[ 0 ].m_x == 9.0f && replay.jumps( ) == 1;

			// the other player where its run is: it is put beside them.
			player_state_t other{ };
			other.m_known    = true;
			other.m_position = { 10.0f, 4.0f, 0.0f };
			replay.watch( other );
			player.m_position = { 10.0f, 0.0f, 0.0f };
			replay.follow( 1012, player );
			const bool beside = rig.m_placed.size( ) == 2 && std::fabs( rig.m_placed[ 1 ].m_y + 28.05f ) < 0.001f &&
			                    rig.m_placed[ 1 ].m_x == 9.0f;
			replay.watch( player_state_t{ } );

			// our timer starts later: the run plays from there, its newest
			// command forgotten.
			replay.timer_started( 1005 );
			const bool restarted = replay.start_tick( ) == 1005 && replay.player_tick( 1012 ) == 607;

			// past the run's last command it ends, once, and isn't placed.
			player.m_position = { 99.0f, 0.0f, 0.0f };
			const bool ended  = replay.follow( 1105, player ) == follow_t::ended && rig.m_placed.size( ) == 2;
			const bool once   = replay.follow( 1106, player ) == follow_t::none && rig.m_placed.size( ) == 2;
			replay.release( );

			// the game refuses to place it: it stops, its controls go back,
			// and the problem is said once.
			rig.m_refuse = true;
			replay.start( 2000 );
			player.m_position = { 10.0f, 0.0f, 0.0f };

			const bool refused = replay.follow( 2010, player ) == follow_t::failed && !replay.started( ) &&
			                     rig.m_problems.size( ) == 1 && replay.follow( 2011, player ) == follow_t::none;
			if( !( started && placed && jumped && beside && restarted && ended && once && refused ) )
				std::printf( "    partner placed: started %d placed %d jumped %d beside %d restarted %d ended %d once "
				             "%d refused %d\n",
				             started, placed, jumped, beside, restarted, ended, once, refused );

			return started && placed && jumped && beside && restarted && ended && once && refused;
		}

		bool test_drive_motion( ) {
			using namespace recorded_partner;
			const vector_t half    = view_between( { 0.0f, 170.0f, 0.0f }, { 10.0f, -170.0f, 0.0f }, 0.5f );
			const bool     between = half.m_x == 5.0f && half.m_y == 180.0f;
			const bool     drawn   = drawn_tick( 100, 2, 0.0f ) == 98.0 &&
			                   std::fabs( drawn_tick( 100, 2, 0.5f / 60.0f ) - 98.5 ) < 1e-4 &&
			                   drawn_tick( 100, 2, 1.0f ) == 100.0;

			// a run going +x a unit a tick from 600 on, its view turning a
			// degree a tick.
			replay_demo_t demo{ };

			for( std::int32_t tick = 600; tick < 700; ++tick ) {
				const float          into = static_cast< float >( tick - 600 );
				demos::usercmd_t     command{ };
				demos::demo_moment_t moment{ };
				command.m_angles = { 0.0f, into, 0.0f };
				moment           = { tick, { into, 0.0f, 0.0f }, { 60.0f, 0.0f, 0.0f }, command.m_angles, 0, 0, tick };
				demo.m_commands.push_back( { tick, 0, command } );
				demo.m_moments.push_back( moment );
			}

			demo.m_run_start = 600;
			demo.m_lag       = 0;
			vector_t   view{ };
			path_t     path{ };
			const bool partway = view_at( demo.m_commands, demo.m_moments, 0, 610.25, view ) && view.m_y == 10.25f &&
			                     path_at( demo.m_moments, 610.25, path ) && path.m_position.m_x == 10.25f;

			struct rig_t {
				command_source_fn_t     m_source{ };
				void*                   m_source_context{ };
				std::vector< vector_t > m_placed;
				std::vector< vector_t > m_views;
			} rig;
			replay_sources_t sources{ };
			sources.m_set_source = []( void* context, std::int32_t, command_source_fn_t source, void* source_context ) {
				auto& own            = *static_cast< rig_t* >( context );
				own.m_source         = source;
				own.m_source_context = source_context;

				return true;
			};

			sources.m_teleport = []( void*, std::int32_t, const vector_t*, const vector_t*, const vector_t* ) {
				return true;
			};

			sources.m_place = []( void* context, std::int32_t, const vector_t& position, const vector_t& ) {
				static_cast< rig_t* >( context )->m_placed.push_back( position );
				return true;
			};

			sources.m_run      = []( void*, const char* ) { return true; };
			sources.m_set_view = []( void* context, std::int32_t, const vector_t& angles ) {
				static_cast< rig_t* >( context )->m_views.push_back( angles );
				return true;
			};

			sources.m_context = &rig;
			Replay replay;
			replay.set_sources( sources, "test" );
			replay.use( demo, 0 );
			player_command_t command{ };
			const bool       started = replay.start( 1000 ) && rig.m_source &&
			                     rig.m_source( rig.m_source_context, 1009, command );

			// the server is at the run's 610, the player's newest command the
			// run's 609: it is placed where that left the run, then where the
			// next one, a tick behind the server, does.
			player_state_t player{ };
			player.m_known    = true;
			player.m_position = { 9.0f, 0.0f, -4.0f };
			replay.follow( 1010, player );
			player.m_position = { 11.0f, 0.0f, -2.0f };
			const bool handed = rig.m_source( rig.m_source_context, 1011, command );
			replay.follow( 1012, player );
			const bool placed = handed && rig.m_placed.size( ) == 2 &&
			                    std::fabs( rig.m_placed[ 0 ].m_x - 9.0f ) < 1e-4f && rig.m_placed[ 0 ].m_z == 0.0f &&
			                    std::fabs( rig.m_placed[ 1 ].m_x - 11.0f ) < 1e-4f && replay.player_tick( 1012 ) == 611;

			// each frame the view where the client draws: a step behind the
			// player's newest command, plus the time since it came.
			const double first = replay.view( 1012, 0.5f / 60.0f );
			rig.m_source( rig.m_source_context, 1013, command );
			const double second = replay.view( 1014, 0.5f / 60.0f );
			const bool   views  = std::fabs( first - 610.5 ) < 1e-4 && std::fabs( second - 611.5 ) < 1e-4 &&
			                   rig.m_views.size( ) == 2 && std::fabs( rig.m_views[ 0 ].m_y - 10.5f ) < 1e-3f &&
			                   std::fabs( rig.m_views[ 1 ].m_y - 11.5f ) < 1e-3f;

			// the motion: the drawn eye bobs 3 units once where the run went
			// level; a step across a portal isn't counted.
			std::vector< frame_sample_t > frames;

			for( int index = 0; index < 5; ++index ) {
				const float    x = static_cast< float >( index );
				frame_sample_t frame{
				    0.017f * x,        0,   0,     0.0,       { x, 0.0f, index == 1 ? 67.0f : 64.0f }, { }, { },
				    { x, 0.0f, 0.0f }, { }, false, index == 4 };
				frames.push_back( frame );
			}

			const motion_t motion = compare_motion( frames.data( ), frames.size( ) );

			const bool moved = motion.m_steps == 3 && motion.m_up_most == 3.0f &&
			                   std::fabs( motion.m_up - std::sqrt( 6.0f ) ) < 1e-4f && motion.m_across == 0.0f &&
			                   motion.m_turn == 0.0f && motion.m_hitches == 2;
			if( !( between && drawn && partway && started && placed && views && moved ) )
				std::printf( "    drive motion: between %d drawn %d partway %d started %d placed %d views %d (%.3f "
				             "%.3f) moved %d (%u steps, up %.3f)\n",
				             between, drawn, partway, started, placed, views, first, second, moved, motion.m_steps,
				             static_cast< double >( motion.m_up ) );

			return between && drawn && partway && started && placed && views && moved;
		}

		// #922: a run whose packets come a server step (two ticks) apart and
		// whose commands between them hold the packet before's view: the
		// view goes evenly from one packet's to the next's, across a portal
		// it is the next's at once, and between packets too far apart it
		// goes by the commands. a drawn view standing still in a turn counts.
		bool test_drive_view_steps( ) {
			using namespace recorded_partner;
			replay_demo_t demo{ };

			for( std::int32_t tick = 600; tick < 630; ++tick ) {
				const std::int32_t packet = tick - tick % 2;
				demos::usercmd_t   command{ };
				command.m_angles = { 0.0f, static_cast< float >( packet - 600 ), 0.0f };
				demo.m_commands.push_back( { tick, 0, command } );
				const bool through = tick >= 606;  // through a portal at 606

				if( tick % 2 == 0 && tick <= 610 ) {
					const vector_t place{ static_cast< float >( tick - 600 ) + ( through ? 1000.0f : 0.0f ), 0.0f,
					                      0.0f };
					const vector_t angles{
					    0.0f, through ? 90.0f + static_cast< float >( tick - 606 ) : static_cast< float >( tick - 600 ),
					    0.0f };
					demo.m_moments.push_back( { tick, place, { 60.0f, 0.0f, 0.0f }, angles, 0, 0, tick } );
				}
			}

			demo.m_moments.push_back(
			    { 620, { 1020.0f, 0.0f, 0.0f }, { 60.0f, 0.0f, 0.0f }, { 0.0f, 104.0f, 0.0f }, 0, 0, 620 } );
			const auto yaw_at = [ & ]( double tick ) {
				vector_t view{ };
				return view_at( demo.m_commands, demo.m_moments, 0, tick, view ) ? view.m_y : -1.0f;
			};

			const bool even = yaw_at( 600.5 ) == 0.5f && yaw_at( 601.0 ) == 1.0f && yaw_at( 601.5 ) == 1.5f &&
			                  yaw_at( 602.0 ) == 2.0f;
			const bool portal = yaw_at( 604.0 ) == 4.0f && yaw_at( 605.0 ) == 90.0f && yaw_at( 606.0 ) == 90.0f &&
			                    yaw_at( 607.0 ) == 91.0f;
			const bool sparse  = yaw_at( 615.5 ) == 15.0f && yaw_at( 616.5 ) == 16.0f;
			const bool refused = yaw_at( 599.0 ) == -1.0f;

			// turning a degree each 1/100 s, still for three frames, turning
			// again while the run turns on: one hold of 3/100 s; standing still
			// at the end isn't one. the same steps while the run's view stands
			// still (the game's own view punch) aren't either.
			const float                   yaws[]{ 0.0f, 1.0f, 2.0f, 2.0f, 2.0f, 2.0f, 3.0f, 4.0f, 4.0f, 4.0f };
			std::vector< frame_sample_t > frames, punched;

			for( std::size_t index = 0; index < std::size( yaws ); ++index ) {
				frame_sample_t frame{ };
				frame.m_time = 0.01f * static_cast< float >( index );
				frame.m_view = { 0.0f, yaws[ index ], 0.0f };
				punched.push_back( frame );
				frame.m_run_view = { 0.0f, static_cast< float >( index ), 0.0f };
				frames.push_back( frame );
			}

			const motion_t motion = compare_motion( frames.data( ), frames.size( ) );

			const bool held = motion.m_holds == 1 && std::fabs( motion.m_held - 0.03f ) < 1e-4f &&
			                  compare_motion( punched.data( ), punched.size( ) ).m_holds == 0;
			if( !( even && portal && sparse && refused && held ) )
				std::printf( "    drive view steps: even %d (%.3f %.3f) portal %d (%.3f) sparse %d (%.3f) refused %d "
				             "held %d (%u, %.3f)\n",
				             even, static_cast< double >( yaw_at( 600.5 ) ), static_cast< double >( yaw_at( 601.5 ) ),
				             portal, static_cast< double >( yaw_at( 605.0 ) ), sparse,
				             static_cast< double >( yaw_at( 615.5 ) ), refused, held, motion.m_holds,
				             static_cast< double >( motion.m_held ) );

			return even && portal && sparse && refused && held;
		}

		// #931: a view checked against the run's: one two ticks ahead and a
		// degree high shows as closest two ticks later, with its pitch
		// offset; a still view far from a turning run shows as far apart.
		bool test_partner_view_check( ) {
			using namespace recorded_partner;
			replay_demo_t demo{ };

			for( std::int32_t tick = 600; tick < 700; ++tick ) {
				demos::usercmd_t command{ };
				command.m_angles = { 0.0f, static_cast< float >( tick - 600 ), 0.0f };
				demo.m_commands.push_back( { tick, 0, command } );
				demo.m_moments.push_back( { tick, { }, { }, command.m_angles, 0, 0, tick } );
			}

			demo.m_lag = 0;
			view_check_t ahead{ }, still{ };

			for( std::int32_t tick = 610; tick < 690; ++tick ) {
				check_view( ahead, demo, { 1.0f, static_cast< float >( tick + 2 - 600 ), 0.0f },
				            static_cast< double >( tick ) );
				check_view( still, demo, { 0.0f, 0.0f, 0.0f }, static_cast< double >( tick ) );
			}

			const double samples = static_cast< double >( ahead.m_samples );
			const bool   lagged  = ahead.m_samples == 80 && std::fabs( ahead.m_pitch / samples - 1.0 ) < 1e-6 &&
			                    std::fabs( ahead.m_yaw / samples - 2.0 ) < 1e-6 &&
			                    ahead.m_apart[ view_check_lags + 2 ] / samples == 1.0 && ahead.m_most == 2.0f;

			const bool distant = still.m_samples == 80 && still.m_most == 89.0f &&
			                     still.m_apart[ view_check_lags ] / 80.0 == 49.5;
			if( !( lagged && distant ) )
				std::printf( "    partner view check: lagged %d (%.3f %.3f) far %d (%.3f)\n", lagged,
				             ahead.m_yaw / samples, static_cast< double >( ahead.m_most ), distant,
				             static_cast< double >( still.m_most ) );

			return lagged && distant;
		}

		// #915: p2sr_test_drive's drive: a wrong player or file is refused; a
		// demo read starts on its map's level start, not another's, and never
		// on the recorded partner's player; off gives the controls back.
		bool test_test_drive( ) {
			using namespace recorded_partner;
			TempFolder    folder{ "test_drive" };
			partner_rig_t rig;
			rig.m_path = folder.file( "blue.dem" );
			write_file( rig.m_path, partner_demo( ) );
			Events                            events;
			Config                            config;
			const recorded_partner::sources_t partner = rig.sources( events, config );
			test_drive_sources_t              sources{ };
			sources.m_events       = &events;
			sources.m_replay       = recorded_partner::replay_sources( partner );
			sources.m_player       = []( void*, std::int32_t ) { return player_state_t{ }; };
			sources.m_partner_slot = []( void* context ) {
				return static_cast< partner_rig_t* >( context )->m_partner_slot;
			};

			TestDrive drive;

			if( !drive.install( sources ) )
				return false;

			const bool refused = !drive.drive( 2, rig.m_path, 0 ) && !drive.drive( 0, folder.file( "none.dem" ), 0 );
			const bool reading = drive.drive( 0, rig.m_path, 60 - recorded_partner::demo_tail );

			for( int wait = 0; wait < 200 && !drive.replay( 0 ).done( ); ++wait )
				std::this_thread::sleep_for( std::chrono::milliseconds( 10 ) );

			game_state_t state{ };
			events.dispatch( frame_event_t{ 1, 0.016f, &state } );
			events.dispatch( level_start_event_t{ "mp_coop_laser_2", 500 } );
			const bool other_map = drive.replay( 0 ).ready( ) && !drive.replay( 0 ).started( ) && rig.m_player < 0;
			events.dispatch( level_start_event_t{ "mp_coop_doors", 1000 } );
			player_command_t command{ };
			const bool       started = drive.replay( 0 ).started( ) && rig.m_player == 0 &&
			                     rig.m_source( rig.m_source_context, 1005, command ) && command.m_angles.m_y == 545.0f;

			rig.m_partner_slot = 0;
			events.dispatch( level_start_event_t{ "mp_coop_doors", 2000 } );
			const bool partners = !drive.replay( 0 ).started( ) && rig.m_source == nullptr;
			rig.m_partner_slot  = 1;
			events.dispatch( level_start_event_t{ "mp_coop_doors", 3000 } );
			drive.stop( );
			const bool stopped = rig.m_source == nullptr && !drive.replay( 0 ).ready( ) && same_run( 600, 640 ) &&
			                     !same_run( 600, 700 );
			drive.remove( );

			if( !( refused && reading && other_map && started && partners && stopped ) )
				std::printf( "    test drive: refused %d reading %d other map %d started %d partner's %d stopped %d\n",
				             refused, reading, other_map, started, partners, stopped );

			return refused && reading && other_map && started && partners && stopped;
		}

		constexpr test_t tests[]{
		    { "practice replay two slots", test_replay_two_slots },
		    { "practice test drive", test_test_drive },
		    { "practice test drive run state", test_drive_run_state },
		    { "practice test drive motion", test_drive_motion },
		    { "practice recorded partner placed", test_partner_placed },
		    { "practice test drive view steps", test_drive_view_steps },
		    { "practice recorded partner view check", test_partner_view_check },
		    { "practice recorded partner logic", test_partner_logic },
		    { "practice recorded partner drops", test_partner_drops },
		    { "practice recorded partner", test_recorded_partner },
		    { "practice recorded partner signals", test_recorded_partner_signals },
		    { "practice recorded partner waits", test_recorded_partner_waits },
		    { "practice recorded partner signal commands", test_partner_signal_commands },
		    { "practice recorded partner session", test_recorded_partner_session },
		    { "practice recorded partner you play", test_recorded_partner_you_play },
		    { "practice recorded partner role switch", test_recorded_partner_role_switch },
		    { "practice recorded partner practice view", test_recorded_partner_practice_view },
		    { "practice split zones", test_split_zones },
		    { "practice split zone loop", test_practice_split_loop },
		    { "practice bookmarks", test_bookmarks },
		    { "practice tools savestates", test_practice_savestates },
		    { "practice instant savestates", test_practice_instant_savestates },
		    { "practice segment loop", test_segment_loop },
		    { "practice restore", test_restore },
		    { "practice tools bookmarks", test_practice_bookmarks },
		    { "practice guest bookmarks", test_practice_guest_bookmarks },
		    { "practice mode cheats", test_practice_mode_cheats },
		    { "practice tools cheats", test_practice_cheats },
		    { "practice tool rows", test_practice_tool_rows },
		    { "practice guest noclip", test_practice_guest_noclip },
		    { "practice host holds cheats", test_practice_host_holds_cheats },
		    { "practice tools segment", test_practice_segment },
		    { "practice keys", test_practice_keys },
		};
	}

	// practice tests go here, in this file only.
	test_table_t practice_tests( ) noexcept {
		return make_table( tests );
	}
}
