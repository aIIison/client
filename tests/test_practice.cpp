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
			std::size_t slot = 0;
			if( !( bookmarks.save( 1, "sp_a1_intro3", player_at( 1, 2, 3 ) ) &&
			       !bookmarks.save( 0, "sp_a1_intro3", { } ) &&
			       !bookmarks.save( bookmark_slots + 1, "sp_a1_intro3", { } ) && !bookmarks.save( 2, "", { } ) ) )
				return false;

			const bookmark_t* found = bookmarks.find( 1, "sp_a1_intro3" );
			if( !( found && found->m_position.m_x == 1 && found->m_angles.m_y == 20 && found->m_velocity.m_z == 3 ) )
				return false;

			// a bookmark belongs to its map; an empty slot has none.
			if( !( !bookmarks.find( 1, "sp_a1_intro4" ) && !bookmarks.find( 2, "sp_a1_intro3" ) ) )
				return false;

			bookmarks.clear( );
			if( !( !bookmarks.find( 1, "sp_a1_intro3" ) ) )
				return false;

			return parse_slot( "9", slot ) && slot == 9 && !parse_slot( "0", slot ) && !parse_slot( "10", slot ) &&
			       !parse_slot( "x", slot );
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
			if( !( !loop.frame( { 0, 0, 0 }, 130, ticks ) ) )
				return false;

			if( !( !loop.frame( { 100, 0, 0 }, 100, ticks ) ) )
				return false;
			// no time has passed yet
			if( !( loop.frame( { 90, 20, 0 }, 160, ticks ) && ticks == 60 ) )
				return false;

			loop.restart( 200 );
			if( !( loop.frame( { 100, 0, 30 }, 245, ticks ) && ticks == 45 ) )
				return false;

			if( !( !reached_end( segment, { 100 + segment_end_radius + 1, 0, 0 } ) ) )
				return false;

			// a zone end: inside its box only; a zone start stands on its floor.
			segment_t zoned{ };
			zoned.m_end_is_zone   = true;
			zoned.m_zone.m_center = { 0, 0, 64 };
			zoned.m_zone.m_size   = { 64, 64, 128 };
			const vector_t floor  = zone_floor( zoned.m_zone );
			if( !( reached_end( zoned, { 10, -10, 64 } ) && !reached_end( zoned, { 40, 0, 64 } ) &&
			       std::fabs( floor.m_z - 1.0f ) < 0.001f ) )
				return false;

			loop.stop( );

			return !loop.running( );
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
			if( !( count == 3 && std::strcmp( commands[ 0 ], "noclip 0" ) == 0 &&
			       std::strcmp( commands[ 1 ], "host_timescale 1.000" ) == 0 &&
			       std::strcmp( commands[ 2 ], "sv_cheats 0" ) == 0 ) )
				return false;

			float value = 0;

			return restore.take_commands( commands ) == 0 && parse_timescale( "0.5", value ) && value == 0.5f &&
			       !parse_timescale( "0", value ) && !parse_timescale( "11", value ) &&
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

			static bool run( void* context, const char* command ) {
				static_cast< fake_engine_t* >( context )->m_commands.emplace_back( command );

				return true;
			}

			static bool teleport( void* context, const vector_t* position, const vector_t*, const vector_t* ) {
				static_cast< fake_engine_t* >( context )->m_teleports.push_back( position ? *position : vector_t{ } );

				return true;
			}

			static bool cvar( void* context, const char* name, float& value ) {
				const auto& engine = *static_cast< fake_engine_t* >( context );
				value              = std::strcmp( name, "sv_cheats" ) == 0 ? engine.m_cheats : engine.m_timescale;

				return true;
			}

			static void toast( void* context, const char* text ) {
				static_cast< fake_engine_t* >( context )->m_toasts.emplace_back( text );
			}

			static run_mode_t mode( void* context ) {
				return static_cast< fake_engine_t* >( context )->m_mode;
			}

			static bool row( void* context, feature_t ) {
				return static_cast< fake_engine_t* >( context )->m_rows;
			}

			static bool instant( void* context, bool load, std::size_t slot ) {
				static_cast< fake_engine_t* >( context )->m_commands.emplace_back(
				    ( load ? "instant load " : "instant save " ) + std::to_string( slot ) );

				return true;
			}

			static const char* host_problem( void* context ) {
				return static_cast< fake_engine_t* >( context )->m_host_problem;
			}

			static bool ask_host( void* context, const bookmark_t& bookmark ) {
				static_cast< fake_engine_t* >( context )->m_asked.push_back( bookmark.m_position );

				return true;
			}

			static bool teleport_guest( void* context, const vector_t* position, const vector_t*, const vector_t* ) {
				static_cast< fake_engine_t* >( context )->m_guest_moves.push_back( position ? *position : vector_t{ } );

				return true;
			}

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
			sources.m_run       = fake_engine_t::run;
			sources.m_teleport  = fake_engine_t::teleport;
			sources.m_cvar      = fake_engine_t::cvar;
			sources.m_toast     = fake_engine_t::toast;
			sources.m_mode      = fake_engine_t::mode;
			sources.m_row       = fake_engine_t::row;

			return sources;
		}

		// run mode refuses; practice mode saves and loads through the teleport;
		// a coop guest and a switched-off row refuse with a reason.
		bool test_practice_bookmarks( ) {
			// // an engine in a map, with the tools installed.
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

			// // run mode: neither save nor load moves the player.
			practice.bookmark( 3, save, &collect, &engine );
			practice.bookmark( 3, load, &collect, &engine );
			if( !( engine.m_teleports.empty( ) ) )
				return false;

			// // practice mode: the load goes back to the saved spot.
			engine.m_mode = run_mode_t::practice;
			practice.bookmark( 3, save, &collect, &engine );
			engine.m_state.m_player = player_at( 50, 60, 70 );
			practice.bookmark( 3, load, &collect, &engine );
			if( !( engine.m_teleports.size( ) == 1 && engine.m_teleports[ 0 ].m_x == 5 &&
			       engine.said( "bookmark 2 loaded" ) ) )
				return false;

			// // refused for a coop guest without a host, and with the row off.
			engine.m_state.m_coop_role = coop_role_t::guest;
			practice.bookmark( 3, load, &collect, &engine );
			if( !( engine.m_teleports.size( ) == 1 && engine.said( "coop guest" ) ) )
				return false;

			engine.m_state.m_coop_role = coop_role_t::none;
			engine.m_rows              = false;
			practice.bookmark( 3, load, &collect, &engine );
			if( !( engine.m_teleports.size( ) == 1 &&
			       engine.said( "switched off or couldn't start in this game session" ) ) )
				return false;

			practice.remove( );

			return true;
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

		bool row_noclip( void* context ) {
			return static_cast< Practice* >( context )->noclipping( );
		}

		bool row_timescale( void* context ) {
			return static_cast< Practice* >( context )->timescaled( );
		}

		bool row_loop( void* context ) {
			return static_cast< Practice* >( context )->looping( );
		}

		void act( void* context, const char* action ) {
			static_cast< Practice* >( context )->action( action );
		}

		void bind_noclip( void* context, std::int32_t ) {
			act( context, "noclip" );
		}

		void bind_timescale( void* context, std::int32_t ) {
			act( context, "timescale" );
		}

		void bind_bookmarks( void* context, std::int32_t action ) {
			act( context, action == 0 ? "save_bookmark" : "load_bookmark" );
		}

		void bind_savestates( void* context, std::int32_t action ) {
			act( context, action == 0 ? "save_savestate" : "load_savestate" );
		}

		void bind_loop( void* context, std::int32_t ) {
			act( context, "loop_splits" );
		}

		void bind_serial( void* context, std::int32_t ) {
			act( context, "slot_serial" );
		}

		// noclip: the row runs the bind's commands and shows it on; the bind switches it off and
		// the row follows.
		bool shows_noclip( Practice& practice, settings::SettingsModel& model, const Config& config,
		                   fake_engine_t& engine ) {
			const setting_id_t noclip_row = config.find( practice::noclip_row_setting );

			// // off at first.
			const settings::row_t* row = tool_row( model, practice::noclip_row_setting, config );
			if( !( row && row->m_tool && !row->m_on && row->m_actions == 0 ) )
				return false;

			// // the row switches it on.
			if( !( model.toggle( noclip_row ) && engine.m_commands == std::vector< std::string >{ "noclip 1" } &&
			       practice.noclipping( ) ) )
				return false;

			row = tool_row( model, practice::noclip_row_setting, config );
			if( !( row && row->m_on && !row->m_changed && !model.tools_changed( ) ) )
				return false;

			// // the bind switches it off.
			if( !( practice.action( "noclip" ) && !practice.noclipping( ) && model.tools_changed( ) ) )
				return false;

			model.rebuild( );
			row = tool_row( model, practice::noclip_row_setting, config );
			if( !( row && !row->m_on && config.saved( noclip_row ) == 0.0 ) )
				return false;

			return true;
		}

		// timescale: the row switches to the practice timescale and back, and shows the game's
		// speed whoever set it.
		bool shows_timescale( Practice& practice, settings::SettingsModel& model, const Config& config,
		                      fake_engine_t& engine ) {
			const setting_id_t     timescale_row = config.find( practice::timescale_row_setting );
			const settings::row_t* row{ };

			// // the row switches to the practice speed.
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

			// // the bind switches back.
			if( !( practice.action( "timescale" ) && engine.m_commands.back( ) == "host_timescale 1.000" ) )
				return false;

			engine.m_timescale = 1.0f;
			if( !( model.tools_changed( ) ) )
				return false;

			return true;
		}

		// bookmarks: Save and Load beside the slot row, as the binds; the row's value still steps.
		bool saves_bookmarks( settings::SettingsModel& model, const Config& config, fake_engine_t& engine ) {
			const setting_id_t     slot_row = config.find( practice::bookmark_slot_setting );
			const settings::row_t* row{ };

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

			return true;
		}

		// savestates save and load the slot, the loop row does what the bind does, EHM sets the serial.
		bool works_other_rows( Practice& practice, settings::SettingsModel& model, const Config& config,
		                       fake_engine_t& engine ) {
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

			return true;
		}

		// Run mode refuses the rows as it does the binds.
		bool refuses_in_run_mode( Practice& practice, settings::SettingsModel& model, const Config& config,
		                          fake_engine_t& engine, Events& events ) {
			const setting_id_t noclip_row = config.find( practice::noclip_row_setting );

			events.dispatch( mode_changed_event_t{ run_mode_t::run, run_mode_t::practice } );
			engine.m_mode = run_mode_t::run;
			engine.m_commands.clear( );
			model.toggle( noclip_row );
			if( !( engine.m_commands.empty( ) && !practice.noclipping( ) ) )
				return false;

			return true;
		}

		// the Session settings rows of the tools do what the binds do, through the same Practice actions,
		// and show what a bind did.
		bool test_practice_tool_rows( ) {
			// // an engine in practice mode, with the tools installed.
			fake_engine_t engine;
			Events        events;
			Config        config;
			copy_text( engine.m_state.m_map, sizeof( engine.m_state.m_map ), "sp_a1_intro3" );
			engine.m_state.m_player    = player_at( 5, 6, 7 );
			engine.m_mode              = run_mode_t::practice;
			engine.m_cheats            = 1;
			practice_sources_t sources = fake_sources( engine, events, config );
			sources.m_instant          = fake_engine_t::instant;

			Practice practice;

			if( !practice.install( sources ) )
				return false;

			// // the rows as the client hands them to Settings.
			settings::SettingsModel model( config, true );
			settings::row_tool_t    noclip{ practice::noclip_row_setting };
			noclip.m_state = row_noclip;
			noclip.m_act   = bind_noclip;

			settings::row_tool_t timescale{ practice::timescale_row_setting };
			timescale.m_state = row_timescale;
			timescale.m_act   = bind_timescale;

			settings::row_tool_t bookmarks{
			    practice::bookmark_slot_setting,     nullptr, nullptr, nullptr, { "save", "export" },
			    { "Save bookmark", "Load bookmark" } };
			bookmarks.m_act = bind_bookmarks;

			settings::row_tool_t savestates{
			    practice::savestate_slot_setting,      nullptr, nullptr, nullptr, { "save", "export" },
			    { "Save savestate", "Load savestate" } };
			savestates.m_act = bind_savestates;

			settings::row_tool_t loop{ practice::loop_row_setting };
			loop.m_state = row_loop;
			loop.m_act   = bind_loop;

			settings::row_tool_t serial{ practice::ehm_serial_setting, nullptr, nullptr, nullptr, { "check" },
			                             { "Set slot serial" } };
			serial.m_act = bind_serial;

			for( settings::row_tool_t* tool : { &noclip, &timescale, &bookmarks, &savestates, &loop, &serial } ) {
				tool->m_context = &practice;
				if( !( model.set_row_tool( *tool ) ) )
					return false;
			}

			// // each row, then run mode.
			if( !( shows_noclip( practice, model, config, engine ) &&
			       shows_timescale( practice, model, config, engine ) && saves_bookmarks( model, config, engine ) &&
			       works_other_rows( practice, model, config, engine ) &&
			       refuses_in_run_mode( practice, model, config, engine, events ) ) )
				return false;

			practice.remove( );

			return true;
		}

		// a host that can't take them: unavailable, with its reason.
		bool refuses_without_host( Practice& practice, fake_engine_t& engine ) {
			const char* save[ 3 ]{ "p2sr_bookmark", "save", "1" };
			const char* load[ 3 ]{ "p2sr_bookmark", "load", "1" };

			engine.m_host_problem = "your host doesn't run P2SR";
			practice.bookmark( 3, save, &collect, &engine );
			if( !( engine.said( "unavailable on a coop guest: your host doesn't run P2SR" ) &&
			       engine.m_asked.empty( ) ) )
				return false;

			return true;
		}

		// a P2SR host: the guest saves here, its load goes to the host and the answer is shown once.
		bool loads_through_host( Practice& practice, fake_engine_t& engine ) {
			const char* save[ 3 ]{ "p2sr_bookmark", "save", "1" };
			const char* load[ 3 ]{ "p2sr_bookmark", "load", "1" };

			engine.m_host_problem = nullptr;
			engine.m_lines.clear( );
			practice.bookmark( 3, save, &collect, &engine );
			engine.m_state.m_player = player_at( 50, 60, 70 );
			practice.bookmark( 3, load, &collect, &engine );
			if( !( engine.said( "bookmark 1 saved" ) && engine.m_asked.size( ) == 1 && engine.m_asked[ 0 ].m_x == 5 &&
			       engine.m_teleports.empty( ) ) )
				return false;

			// the answer is shown once.
			practice.host_answered( coop_teleport_answer_t::done );
			practice.host_answered( coop_teleport_answer_t::done );
			if( !( engine.m_toasts == std::vector< std::string >{ "bookmark 1 loaded" } ) )
				return false;

			practice.bookmark( 3, load, &collect, &engine );
			practice.host_answered( coop_teleport_answer_t::refused );
			if( !( engine.m_toasts.size( ) == 2 &&
			       engine.m_toasts[ 1 ].find( "refuses guest bookmarks" ) != std::string::npos ) )
				return false;

			// run mode on the guest: nothing is sent.
			engine.m_mode = run_mode_t::run;
			practice.bookmark( 3, load, &collect, &engine );
			if( !( engine.m_asked.size( ) == 2 ) )
				return false;

			return true;
		}

		// the host moves the guest only in Practice mode, with its bookmarks and the row on, in a map.
		bool host_checks_loads( Practice& practice, fake_engine_t& engine, Config& config ) {
			// // run mode refuses, practice mode moves the guest.
			const vector_t spot{ 1.0f, 2.0f, 3.0f }, still{ };
			engine.m_state.m_coop_role = coop_role_t::host;
			if( !( practice.guest_load( spot, still, still ) == coop_teleport_answer_t::run_mode ) )
				return false;

			engine.m_mode = run_mode_t::practice;
			if( !( practice.guest_load( spot, still, still ) == coop_teleport_answer_t::done &&
			       engine.m_guest_moves.size( ) == 1 && engine.m_guest_moves[ 0 ].m_x == 1 ) )
				return false;

			// // then the row off, a load running and the feature off.
			const setting_id_t row = config.find( guest_bookmarks_setting );
			config.set_toggle( row, false );
			if( !( practice.guest_load( spot, still, still ) == coop_teleport_answer_t::refused ) )
				return false;

			config.set_toggle( row, true );
			engine.m_state.m_loading = true;
			if( !( practice.guest_load( spot, still, still ) == coop_teleport_answer_t::busy ) )
				return false;

			engine.m_state.m_loading = false;
			engine.m_rows            = false;
			if( !( practice.guest_load( spot, still, still ) == coop_teleport_answer_t::off ) )
				return false;

			engine.m_rows = true;
			if( !( practice.guest_load( spot, still, still ) == coop_teleport_answer_t::done &&
			       engine.m_guest_moves.size( ) == 2 ) )
				return false;

			return row != invalid_setting;
		}

		// a coop guest's bookmarks go through its P2SR host: the guest keeps its own spots and sends a load,
		// and the host moves its player only when it may.
		bool test_practice_guest_bookmarks( ) {
			// // a coop guest in practice mode, with a host to ask.
			fake_engine_t engine;
			Events        events;
			Config        config;
			copy_text( engine.m_state.m_map, sizeof( engine.m_state.m_map ), "mp_coop_doors" );
			engine.m_state.m_coop_role = coop_role_t::guest;
			engine.m_state.m_player    = player_at( 5, 6, 7 );
			engine.m_mode              = run_mode_t::practice;
			practice_sources_t sources = fake_sources( engine, events, config );
			sources.m_host_problem     = fake_engine_t::host_problem;

			sources.m_ask_host = fake_engine_t::ask_host;

			sources.m_teleport_guest = fake_engine_t::teleport_guest;

			Practice practice;

			if( !practice.install( sources ) )
				return false;

			// // the guest's side, then the host's.
			if( !( refuses_without_host( practice, engine ) && loads_through_host( practice, engine ) &&
			       host_checks_loads( practice, engine, config ) ) )
				return false;

			practice.remove( );

			return true;
		}

		bool always( void* ) {
			return true;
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
			if( !( engine.m_commands == std::vector< std::string >{ "sv_cheats 1" } ) )
				return false;

			engine.m_commands.clear( );
			events.dispatch( mode_changed_event_t{ run_mode_t::run, run_mode_t::practice } );
			if( !( engine.m_commands == std::vector< std::string >{ "host_timescale 1.000", "sv_cheats 0" } ) )
				return false;

			// cheats that were on before stay on.
			engine.m_commands.clear( );
			engine.m_cheats = 1;
			events.dispatch( mode_changed_event_t{ run_mode_t::practice, run_mode_t::run } );
			events.dispatch( mode_changed_event_t{ run_mode_t::run, run_mode_t::practice } );
			if( !( engine.m_commands == std::vector< std::string >{ "host_timescale 1.000", "sv_cheats 1" } ) )
				return false;

			// a coop guest can't change the host's game, and the status says so.
			engine.m_commands.clear( );
			engine.m_cheats            = 0;
			engine.m_mode              = run_mode_t::practice;
			engine.m_state.m_coop_role = coop_role_t::guest;
			events.dispatch( mode_changed_event_t{ run_mode_t::practice, run_mode_t::run } );
			if( !( engine.m_commands.empty( ) && practice.cheats_problem( ) != nullptr ) )
				return false;

			practice.remove( );

			// Solo Co-op runs with cheats, so leaving practice leaves them on.
			engine.m_state.m_coop_role = coop_role_t::none;
			practice_sources_t solo    = fake_sources( engine, events, config );
			solo.m_keep_cheats         = always;
			Practice solo_practice;
			if( !( solo_practice.install( solo ) ) )
				return false;

			engine.m_commands.clear( );
			events.dispatch( mode_changed_event_t{ run_mode_t::practice, run_mode_t::run } );
			events.dispatch( mode_changed_event_t{ run_mode_t::run, run_mode_t::practice } );
			if( !( !solo_practice.cheats_problem( ) &&
			       engine.m_commands == std::vector< std::string >{ "sv_cheats 1", "host_timescale 1.000" } ) )
				return false;

			solo_practice.remove( );

			return true;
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
			if( !( engine.m_commands.empty( ) ) )
				return false;

			engine.m_mode = run_mode_t::practice;
			practice.noclip( 1, noclip, &collect, &engine );
			engine.m_cheats = 1;  // the game has it on now
			practice.timescale( 2, slow, &collect, &engine );
			if( !( engine.m_commands ==
			       std::vector< std::string >{ "sv_cheats 1", "noclip 1", "host_timescale 0.500" } ) )
				return false;

			engine.m_commands.clear( );
			events.dispatch( mode_changed_event_t{ run_mode_t::run, run_mode_t::practice } );
			if( !( engine.m_commands ==
			       std::vector< std::string >{ "noclip 0", "host_timescale 1.000", "sv_cheats 0" } ) )
				return false;

			// nothing left to put back the second time.
			engine.m_commands.clear( );
			events.dispatch( mode_changed_event_t{ run_mode_t::run, run_mode_t::practice } );
			practice.remove( );

			return engine.m_commands.empty( );
		}

		// a coop guest's noclip goes to the host's server while the host has sv_cheats on; the guest never
		// sets sv_cheats and timescale stays the host's.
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
			if( !( engine.m_commands.empty( ) && engine.said( "host's game" ) ) )
				return false;

			engine.m_cheats = 1;  // the host's practice mode turned it on
			practice.noclip( 1, noclip, &collect, &engine );
			practice.timescale( 2, slow, &collect, &engine );
			if( !( engine.m_commands == std::vector< std::string >{ "noclip 1" } && engine.said( "coop guest" ) ) )
				return false;

			// back to run mode, as the host's line says: noclip goes off, and
			// sv_cheats is left to the host.
			engine.m_commands.clear( );
			engine.m_mode = run_mode_t::run;
			events.dispatch( mode_changed_event_t{ run_mode_t::run, run_mode_t::practice } );
			if( !( engine.m_commands == std::vector< std::string >{ "noclip 0" } ) )
				return false;

			practice.remove( );

			return true;
		}

		// a coop host whose guest follows its mode holds sv_cheats on for a moment after leaving practice,
		// so the guest's noclip 0 still arrives; going back to practice lets it go.
		bool test_practice_host_holds_cheats( ) {
			fake_engine_t engine;
			Events        events;
			Config        config;
			copy_text( engine.m_state.m_map, sizeof( engine.m_state.m_map ), "mp_coop_doors" );
			engine.m_state.m_coop_role = coop_role_t::host;
			practice_sources_t sources = fake_sources( engine, events, config );
			sources.m_guest_follows    = always;
			Practice practice;

			if( !practice.install( sources ) )
				return false;

			events.dispatch( mode_changed_event_t{ run_mode_t::practice, run_mode_t::run } );
			engine.m_commands.clear( );
			events.dispatch( mode_changed_event_t{ run_mode_t::run, run_mode_t::practice } );
			if( !( engine.m_commands == std::vector< std::string >{ "host_timescale 1.000" } ) )
				return false;

			events.dispatch( frame_event_t{ 1, 1.0f, &engine.m_state } );
			if( !( engine.m_commands.size( ) == 1 ) )
				return false;

			events.dispatch( frame_event_t{ 1, 1.5f, &engine.m_state } );
			events.dispatch( frame_event_t{ 1, 1.0f, &engine.m_state } );
			if( !( engine.m_commands == std::vector< std::string >{ "host_timescale 1.000", "sv_cheats 0" } ) )
				return false;

			// practice again while it is held: it goes out first, and the next
			// run mode puts that value back.
			engine.m_commands.clear( );
			events.dispatch( mode_changed_event_t{ run_mode_t::practice, run_mode_t::run } );
			events.dispatch( mode_changed_event_t{ run_mode_t::run, run_mode_t::practice } );
			events.dispatch( mode_changed_event_t{ run_mode_t::practice, run_mode_t::run } );
			if( !( engine.m_commands ==
			       std::vector< std::string >{ "sv_cheats 1", "host_timescale 1.000", "sv_cheats 0", "sv_cheats 1" } ) )
				return false;

			// removing the tools lets a held one go too.
			engine.m_commands.clear( );
			events.dispatch( mode_changed_event_t{ run_mode_t::run, run_mode_t::practice } );
			practice.remove( );
			if( !( engine.m_commands == std::vector< std::string >{ "host_timescale 1.000", "sv_cheats 0" } ) )
				return false;

			return true;
		}

		// the slot setting picks the bookmark the keys use.
		bool uses_picked_slot( Practice& practice, fake_engine_t& engine, Config& config ) {
			if( !config.set_integer( config.find( bookmark_slot_setting ), 3 ) )
				return false;

			engine.m_state.m_player = player_at( 5, 6, 7 );
			practice.action( "save_bookmark" );
			engine.m_state.m_player = player_at( 50, 0, 0 );
			practice.action( "load_bookmark" );
			if( !( engine.m_teleports.size( ) == 1 && engine.m_teleports[ 0 ].m_x == 5 && !engine.m_toasts.empty( ) &&
			       engine.m_toasts.back( ) == "bookmark 3 loaded" ) )
				return false;

			return true;
		}

		// noclip; then the timescale key switches to the practice speed and back.
		bool toggles_tools( Practice& practice, fake_engine_t& engine ) {
			practice.action( "noclip" );
			engine.m_cheats = 1;
			practice.action( "timescale" );
			engine.m_timescale = 0.5f;
			practice.action( "timescale" );
			if( !( engine.m_commands == std::vector< std::string >{ "sv_cheats 1", "noclip 1", "host_timescale 0.500",
			                                                        "host_timescale 1.000" } ) )
				return false;

			return true;
		}

		// the loop needs bookmarks 1 and 2 on this map; then it starts and stops.
		bool loops_bookmarks( Practice& practice, fake_engine_t& engine, Config& config ) {
			engine.m_teleports.clear( );
			practice.action( "loop_bookmarks" );
			if( !( !practice.looping( ) &&
			       engine.m_toasts.back( ) == "segment: save both bookmarks on this map first" ) )
				return false;

			config.set_integer( config.find( bookmark_slot_setting ), 1 );
			engine.m_state.m_player = player_at( 0, 0, 0 );
			practice.action( "save_bookmark" );
			config.set_integer( config.find( bookmark_slot_setting ), 2 );
			engine.m_state.m_player = player_at( 500, 0, 0 );
			practice.action( "save_bookmark" );
			practice.action( "loop_bookmarks" );
			if( !( practice.looping( ) && engine.m_teleports.size( ) == 1 && engine.m_teleports[ 0 ].m_x == 0 ) )
				return false;

			practice.action( "loop_bookmarks" );
			if( !( !practice.looping( ) ) )
				return false;

			return true;
		}

		// run mode: the keys refuse, as the commands do.
		bool refuses_keys( Practice& practice, fake_engine_t& engine ) {
			engine.m_mode        = run_mode_t::run;
			const auto teleports = engine.m_teleports.size( );
			practice.action( "load_bookmark" );
			if( !( engine.m_teleports.size( ) == teleports ) )
				return false;

			return true;
		}

		// every tool from a game bind of p2sr_practice <action>, with the player told in a toast.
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

			if( !( uses_picked_slot( practice, engine, config ) && toggles_tools( practice, engine ) &&
			       loops_bookmarks( practice, engine, config ) && refuses_keys( practice, engine ) ) )
				return false;

			practice.remove( );
			return true;
		}

		// halfway, then at the end two seconds later.
		bool times_pass( fake_engine_t& engine, Events& events ) {
			engine.m_state.m_tick              = 1060;
			engine.m_state.m_player.m_position = { 250, 0, 0 };
			events.dispatch( frame_event_t{ 1, 0.016f, &engine.m_state } );
			engine.m_state.m_tick              = 1120;
			engine.m_state.m_player.m_position = { 500, 0, 0 };
			events.dispatch( frame_event_t{ 2, 0.016f, &engine.m_state } );
			if( !( engine.m_toasts.size( ) == 1 && engine.m_toasts[ 0 ].find( "2.00" ) != std::string::npos &&
			       engine.m_teleports.size( ) == 2 ) )
				return false;

			return true;
		}

		// what a looping segment costs per frame while the end isn't reached (event dispatch included);
		// with no loop nothing listens at all.
		bool costs_little( fake_engine_t& engine, Events& events ) {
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
			if( !( nanoseconds < 1000.0 && engine.m_toasts.size( ) == 1 ) )
				return false;

			return true;
		}

		// run mode ends the loop and stops the frames.
		bool ends_in_run_mode( const Practice& practice, Events& events ) {
			events.dispatch( mode_changed_event_t{ run_mode_t::run, run_mode_t::practice } );
			if( !( !practice.looping( ) && events.listener_count( event_t::frame ) == 0 ) )
				return false;

			return true;
		}

		// a segment between two bookmarks: it starts at the first, times each
		// pass to the second with a toast, goes back, and listens to frames
		// only while it loops.
		bool test_practice_segment( ) {
			// // an engine in a map, with the tools installed.
			fake_engine_t engine;
			Events        events;
			Config        config;
			copy_text( engine.m_state.m_map, sizeof( engine.m_state.m_map ), "sp_a1_intro3" );
			engine.m_state.m_interval_per_tick = default_interval_per_tick;
			engine.m_mode                      = run_mode_t::practice;
			Practice practice;

			if( !practice.install( fake_sources( engine, events, config ) ) )
				return false;

			// // bookmarks 1 and 2.
			const char* save[ 3 ]{ "p2sr_bookmark", "save", "1" };
			engine.m_state.m_player = player_at( 0, 0, 0 );
			practice.bookmark( 3, save, &collect, &engine );
			save[ 2 ]               = "2";
			engine.m_state.m_player = player_at( 500, 0, 0 );
			practice.bookmark( 3, save, &collect, &engine );

			// // the loop starts at bookmark 1.
			const char* start[ 4 ]{ "p2sr_segment", "bookmarks", "1", "2" };
			engine.m_state.m_tick = 1000;
			practice.segment( 4, start, &collect, &engine );
			if( !( practice.looping( ) && engine.m_teleports.size( ) == 1 && engine.m_teleports[ 0 ].m_x == 0 &&
			       events.listener_count( event_t::frame ) == 1 ) )
				return false;

			if( !( times_pass( engine, events ) && costs_little( engine, events ) &&
			       ends_in_run_mode( practice, events ) ) )
				return false;

			practice.remove( );

			return true;
		}

		const char* switched_off( void* context ) {
			return static_cast< fake_engine_t* >( context )->m_timescale == 1.0f ? nullptr : "switched off";
		}

		bool splitscreen( void* context ) {
			return static_cast< fake_engine_t* >( context )->m_splitscreen;
		}

		// refused in Run mode, where the savestates row is off whatever it is set to; in practice a
		// load needs a save.
		bool saves_in_practice( Practice& practice, fake_engine_t& engine ) {
			const char* save[ 3 ]{ "p2sr_savestate", "save", "2" };
			const char* load[ 3 ]{ "p2sr_savestate", "load", "2" };

			if( !( feature_info( feature_t::savestates ).m_default == 1 ) )
				return false;

			// // nothing in run mode.
			engine.m_mode = run_mode_t::run;
			practice.savestate( 3, save, &collect, &engine );
			practice.savestate( 3, load, &collect, &engine );
			if( !( engine.m_commands.empty( ) ) )
				return false;

			// // no load before a save, then both reach the bridge.
			engine.m_mode                   = run_mode_t::practice;
			engine.m_state.m_challenge_mode = true;
			practice.savestate( 3, load, &collect, &engine );
			if( !( engine.m_commands.empty( ) && engine.said( "isn't saved on this map" ) ) )
				return false;

			practice.savestate( 3, save, &collect, &engine );
			Practice::instant_done( &practice, instant_done_t{ false, 2, true, 40.0, 1024, "" } );
			practice.savestate( 3, load, &collect, &engine );
			if( !( engine.m_commands == std::vector< std::string >{ "instant save 2", "instant load 2" } ) )
				return false;

			return true;
		}

		// online coop refuses.
		bool refuses_online_coop( Practice& practice, fake_engine_t& engine ) {
			const char* save[ 3 ]{ "p2sr_savestate", "save", "2" };
			const char* load[ 3 ]{ "p2sr_savestate", "load", "2" };

			engine.m_state.m_coop_role = coop_role_t::host;
			practice.savestate( 3, save, &collect, &engine );
			practice.savestate( 3, load, &collect, &engine );
			if( !( engine.m_commands.size( ) == 2 && engine.said( "don't work in online coop" ) ) )
				return false;

			return true;
		}

		// a scripted test's host may, its guest may not.
		bool lets_test_host_save( fake_engine_t& engine, practice_sources_t sources ) {
			const char* save[ 3 ]{ "p2sr_savestate", "save", "2" };

			sources.m_instant_online_test = true;
			Practice tested;
			if( !( tested.install( sources ) ) )
				return false;

			tested.savestate( 3, save, &collect, &engine );
			if( !( engine.m_commands.size( ) == 3 ) )
				return false;

			engine.m_state.m_coop_role = coop_role_t::guest;
			tested.savestate( 3, save, &collect, &engine );
			if( !( engine.m_commands.size( ) == 3 ) )
				return false;

			tested.remove( );
			engine.m_commands.resize( 2 );
			engine.m_state.m_coop_role = coop_role_t::host;

			return true;
		}

		// split screen has both players here; a save that doesn't work says why.
		bool works_in_splitscreen( Practice& practice, fake_engine_t& engine ) {
			const char* save[ 3 ]{ "p2sr_savestate", "save", "2" };
			const char* load[ 3 ]{ "p2sr_savestate", "load", "2" };

			engine.m_splitscreen = true;
			practice.savestate( 3, save, &collect, &engine );
			practice.savestate( 3, load, &collect, &engine );
			if( !( engine.m_commands == std::vector< std::string >{ "instant save 2", "instant load 2",
			                                                        "instant save 2", "instant load 2" } ) )
				return false;

			engine.m_commands.resize( 2 );

			engine.m_splitscreen       = false;
			engine.m_state.m_coop_role = coop_role_t::none;
			engine.m_timescale         = 2.0f;
			practice.savestate( 3, save, &collect, &engine );

			return true;
		}

		// instant savestates go to the bridge, also in challenge mode and split screen, never in online coop;
		// while they don't work a save says why.
		bool test_practice_instant_savestates( ) {
			// // an engine with instant savestates.
			fake_engine_t engine;
			Events        events;
			Config        config;
			copy_text( engine.m_state.m_map, sizeof( engine.m_state.m_map ), "sp_a1_intro3" );
			engine.m_mode              = run_mode_t::practice;
			practice_sources_t sources = fake_sources( engine, events, config );
			sources.m_instant          = fake_engine_t::instant;

			sources.m_instant_problem = switched_off;

			sources.m_splitscreen = splitscreen;

			Practice practice;

			if( !practice.install( sources ) )
				return false;

			// // when a save and a load go through.
			engine.m_timescale = 1.0f;

			if( !( saves_in_practice( practice, engine ) && refuses_online_coop( practice, engine ) &&
			       lets_test_host_save( engine, sources ) && works_in_splitscreen( practice, engine ) ) )
				return false;

			practice.remove( );

			return engine.m_commands.size( ) == 2 && engine.said( "switched off" );
		}

		// the client's answer in a start without instant savestates.
		const char* needs_instant( void* context ) {
			return static_cast< fake_engine_t* >( context )->m_timescale == 1.0f ? nullptr
			                                                                     : "savestates need Instant savestates";
		}

		// the binds' actions: slot 2 from the setting.
		bool binds_use_slot( Practice& practice, fake_engine_t& engine, Config& config ) {
			if( !config.set_integer( config.find( savestate_slot_setting ), 2 ) ||
			    !practice.action( "save_savestate" ) )
				return false;

			Practice::instant_done( &practice, instant_done_t{ false, 2, true, 40.0, 1024, "" } );

			if( !practice.action( "load_savestate" ) )
				return false;

			if( !( engine.m_commands == std::vector< std::string >{ "instant save 2", "instant load 2" } ) )
				return false;

			return true;
		}

		// savestates are instant ones or none: a start without them says what they need, and run mode and a
		// switched-off row refuse first.
		bool test_practice_savestates( ) {
			fake_engine_t engine;
			Events        events;
			Config        config;
			copy_text( engine.m_state.m_map, sizeof( engine.m_state.m_map ), "sp_a1_intro3" );
			practice_sources_t sources = fake_sources( engine, events, config );
			sources.m_instant          = fake_engine_t::instant;

			// the client's answer in a start without them.
			sources.m_instant_problem = needs_instant;

			Practice practice;

			if( !practice.install( sources ) )
				return false;

			const char* save[ 3 ]{ "p2sr_savestate", "save", "2" };
			const char* load[ 3 ]{ "p2sr_savestate", "load", "2" };
			const char* slot[ 3 ]{ "p2sr_savestate", "save", "0" };
			practice.savestate( 3, save, &collect, &engine );
			if( !( engine.m_commands.empty( ) ) )
				return false;

			engine.m_mode      = run_mode_t::practice;
			engine.m_timescale = 2.0f;
			practice.savestate( 3, save, &collect, &engine );
			practice.savestate( 3, load, &collect, &engine );

			if( !practice.action( "save_savestate" ) )
				return false;

			if( !( engine.m_commands.empty( ) && engine.said( "savestates need Instant savestates" ) &&
			       !engine.m_toasts.empty( ) && engine.m_toasts.back( ) == "savestates need Instant savestates" ) )
				return false;

			engine.m_timescale = 1.0f;
			engine.m_rows      = false;
			practice.savestate( 3, save, &collect, &engine );
			if( !( engine.m_commands.empty( ) && engine.said( "savestates is switched off" ) ) )
				return false;

			engine.m_rows = true;
			practice.savestate( 3, slot, &collect, &engine );
			if( !( engine.m_commands.empty( ) && engine.said( "the slot is a number from 1 to 9" ) ) )
				return false;

			if( !binds_use_slot( practice, engine, config ) )
				return false;

			practice.remove( );
			return true;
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

		// the choices list the set's zone rules after the "first" and "next" entries, and a pick resolves
		// names and those two entries.
		bool test_split_zones( ) {
			const triggers::trigger_set_t set = zone_set( );
			SplitZones                    zones;
			if( !( zones.count( ) == 0 && std::strcmp( zones.start_choices( )[ 0 ].m_id, first_zone_choice ) == 0 &&
			       std::strcmp( zones.end_choices( )[ 0 ].m_id, next_zone_choice ) == 0 &&
			       !zones.start_choices( )[ 1 ].m_id ) )
				return false;

			zones.set( set );
			const setting_choice_t* start = zones.start_choices( );
			if( !( zones.count( ) == 3 && std::strcmp( start[ 1 ].m_id, "Portal Entry" ) == 0 &&
			       std::strcmp( start[ 2 ].m_label, "Portal Passthrough" ) == 0 &&
			       std::strcmp( zones.end_choices( )[ 3 ].m_id, "Ledge" ) == 0 && !start[ 4 ].m_id ) )
				return false;

			const triggers::rule_t *first = nullptr, *second = nullptr;
			if( !( pick_split_zones( set, first_zone_choice, next_zone_choice, first, second ) &&
			       first->m_name == "Portal Entry" && second->m_name == "Portal Passthrough" ) )
				return false;

			if( !( pick_split_zones( set, "ledge", "Portal Entry", first, second ) && first->m_name == "Ledge" &&
			       second->m_name == "Portal Entry" ) )
				return false;

			if( !( pick_split_zones( set, "Portal Passthrough", next_zone_choice, first, second ) &&
			       second->m_name == "Ledge" ) )
				return false;

			// the last zone has no next one; the same zone twice, an entity rule
			// and an unknown name are no segment.
			if( !( !pick_split_zones( set, "Ledge", next_zone_choice, first, second ) &&
			       !pick_split_zones( set, "Ledge", "Ledge", first, second ) &&
			       !pick_split_zones( set, "Door Trigger", "Ledge", first, second ) &&
			       !pick_split_zones( set, "Portal Entry", "Nowhere", first, second ) ) )
				return false;

			zones.clear( );
			return zones.count( ) == 0 && !zones.start_choices( )[ 1 ].m_id;
		}

		// run mode: refused, and the lists hold no zone (nothing was read).
		bool refuses_loop( Practice& practice, fake_engine_t& engine, Events& events, Config& config ) {
			const setting_id_t start = config.find( split_loop_start_setting );

			events.dispatch( map_loaded_event_t{ "sp_a1_intro3" } );
			practice.action( "loop_splits" );
			if( !( !practice.looping( ) && engine.m_teleports.empty( ) && !config.info( start )->m_choices[ 1 ].m_id ) )
				return false;

			return true;
		}

		// practice mode reads the map's zones into the choices; the defaults loop from the first zone
		// to the next one.
		bool loops_default_zones( Practice& practice, fake_engine_t& engine, Events& events, Config& config ) {
			const setting_id_t end = config.find( split_loop_end_setting );

			engine.m_mode = run_mode_t::practice;
			events.dispatch( mode_changed_event_t{ run_mode_t::practice, run_mode_t::run } );
			if( !( config.info( end )->m_choices[ 3 ].m_id &&
			       std::strcmp( config.info( end )->m_choices[ 3 ].m_id, "Ledge" ) == 0 ) )
				return false;

			practice.action( "loop_splits" );
			if( !( practice.looping( ) && engine.m_teleports.size( ) == 1 && engine.m_teleports[ 0 ].m_x == 100 &&
			       !engine.m_toasts.empty( ) &&
			       engine.m_toasts.back( ).find( "Loop between splits ends it" ) != std::string::npos ) )
				return false;

			practice.action( "loop_splits" );
			if( !( !practice.looping( ) ) )
				return false;

			return true;
		}

		// picked zones, and a pass timed when the player reaches the end zone.
		bool times_picked_zones( Practice& practice, fake_engine_t& engine, Events& events, Config& config ) {
			const setting_id_t start = config.find( split_loop_start_setting );
			const setting_id_t end   = config.find( split_loop_end_setting );

			engine.m_state.m_interval_per_tick = default_interval_per_tick;
			engine.m_state.m_tick              = 100;

			if( !config.set_text( start, "Portal Passthrough" ) || !config.set_text( end, "Ledge" ) )
				return false;

			practice.action( "loop_splits" );
			engine.m_state.m_tick              = 160;
			engine.m_state.m_player.m_position = { 900, 0, 0 };
			events.dispatch( frame_event_t{ 1, 0.016f, &engine.m_state } );
			if( !( engine.m_teleports.size( ) == 3 && engine.m_teleports[ 1 ].m_x == 500 &&
			       engine.m_toasts.back( ).find( "1.00" ) != std::string::npos ) )
				return false;

			practice.action( "loop_splits" );

			return true;
		}

		// the same zone twice says which controls to change.
		bool explains_same_zone( Practice& practice, fake_engine_t& engine, Config& config ) {
			const setting_id_t end = config.find( split_loop_end_setting );

			config.set_text( end, "Portal Passthrough" );
			practice.action( "loop_splits" );
			if( !( !practice.looping( ) &&
			       engine.m_toasts.back( ) ==
			           "segment: pick two different split zones of this map in Loop start split and Loop end split" ) )
				return false;

			return true;
		}

		// Loop between splits loops between the two zones picked in Settings, only in practice mode, and a
		// second press ends the loop.
		bool test_practice_split_loop( ) {
			// // a map with zones of its own.
			TempFolder      folder{ "split_loop" };
			std::error_code error;
			std::filesystem::create_directories(
			    std::filesystem::u8path( triggers::user_path( folder.path( ), "sp_a1_intro3" ) ).parent_path( ),
			    error );

			if( !write_file( triggers::user_path( folder.path( ), "sp_a1_intro3" ),
			                 triggers::write_set( zone_set( ) ) ) )
				return false;

			// // an engine in a map, with the tools installed.
			fake_engine_t engine;
			Events        events;
			Config        config;
			copy_text( engine.m_state.m_map, sizeof( engine.m_state.m_map ), "sp_a1_intro3" );
			practice_sources_t sources = fake_sources( engine, events, config );
			sources.m_user_data        = folder.path( );
			Practice practice;

			if( !practice.install( sources ) )
				return false;

			// // the loop, mode by mode and pick by pick.
			if( !( refuses_loop( practice, engine, events, config ) &&
			       loops_default_zones( practice, engine, events, config ) &&
			       times_picked_zones( practice, engine, events, config ) &&
			       explains_same_zone( practice, engine, config ) ) )
				return false;

			practice.remove( );

			return true;
		}

		using namespace recorded_partner;

		// the path at a tick, given back in path, is at x on the ground, through no portal.
		bool path_is_at( const std::vector< demos::demo_moment_t >& moments, std::int32_t tick, float x,
		                 recorded_partner::path_t& path ) {
			return recorded_partner::path_at( moments, tick, path ) && std::fabs( path.m_position.m_x - x ) < 0.001f &&
			       !path.m_portal;
		}

		// where a runner going from one height to another is at tick 11, through these gates.
		float placed_through( float from, float to, const std::vector< demos::gate_t >& gates ) {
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
		}

		bool placed_at( float place, float wanted ) {
			return std::fabs( place - wanted ) < 0.01f;
		}

		// z of a jump at a tick: 300 t - 300 t², t in seconds.
		float jump_height( std::int32_t tick ) {
			const float t = static_cast< float >( tick ) / 60.0f;

			return 300.0f * t - 300.0f * t * t;
		}

		demos::demo_usercmd_t made_command( std::int32_t demo_tick, std::uint8_t slot, std::int32_t tick_count,
		                                    float yaw ) {
			demos::demo_usercmd_t made{ };
			made.m_tick                 = demo_tick;
			made.m_slot                 = slot;
			made.m_command.m_tick       = tick_count;
			made.m_command.m_angles.m_y = yaw;

			return made;
		}

		// the run's start from its last packet's server tick.
		bool counts_run_ticks( const std::vector< demos::server_tick_t >& server_ticks ) {
			if( !( run_start_tick( server_ticks, 60, true ) == 124 && run_start_tick( server_ticks, 0, true ) == 110 &&
			       run_start_tick( server_ticks, 500, true ) == 110 &&
			       run_start_tick( server_ticks, 10, true ) == 110 &&
			       run_start_tick( server_ticks, 10, false ) == 174 && run_start_tick( { }, 60, true ) == -1 ) )
				return false;

			if( !( run_tick_for( 1005, 1000, 40 ) == 45 && run_tick_for( 990, 1000, 40 ) == 30 ) )
				return false;

			return true;
		}

		// a guest's demo without the timer takes the start of the host's demo of the same run (Laser
		// Crusher's WR), never one of another run, never over its own timer that it had later.
		bool shares_host_timer( ) {
			// // the guest's demo, and ones with a timer of their own.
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

			// // only the same run's start is taken.
			if( !( take_timer( 384, 960, 965, coop_guest ) && coop_guest.m_run_start == 384 &&
			       coop_guest.m_timer_start == 384 && coop_guest.m_shared_timer &&
			       !take_timer( 384, 959, 965, timed ) && timed.m_run_start == 400 &&
			       !take_timer( 384, 960, 1100, stranger ) && !take_timer( -1, -1, 965, stranger ) &&
			       take_timer( 349, 960, 965, restarted ) && restarted.m_run_start == 349 &&
			       restarted.m_timer_seen == 960 && stranger.m_run_start == 412 && !stranger.m_shared_timer ) )
				return false;

			return true;
		}

		// the path in between moments, before and after them.
		bool follows_path( const std::vector< demos::demo_moment_t >& moments ) {
			path_t path{ };

			if( !( path_is_at( moments, 51, 51.0f, path ) && std::fabs( path.m_velocity.m_x - 60.0f ) < 0.001f &&
			       path_is_at( moments, 50, 50.0f, path ) && path_is_at( moments, 3, 10.0f, path ) &&
			       path_is_at( moments, 900, 100.0f, path ) ) )
				return false;

			return true;
		}

		// across a portal each side goes on with its own velocity, the near one up to half the step.
		bool crosses_portals( ) {
			path_t path{ };

			std::vector< demos::demo_moment_t > portal;
			portal.push_back( { 10, { 0.0f, 0.0f, 0.0f }, { 120.0f, 0.0f, 0.0f }, { 0.0f, 90.0f, 0.0f }, 0, 0, 0 } );
			portal.push_back( { 13, { 900.0f, 0.0f, 0.0f }, { 120.0f, 0.0f, 0.0f }, { }, 0, 0, 0 } );
			if( !( path_at( portal, 10, path ) && path.m_portal && path.m_position.m_x == 0.0f &&
			       path_at( portal, 11, path ) && path.m_portal && std::fabs( path.m_position.m_x - 2.0f ) < 0.001f &&
			       path.m_velocity.m_x == 120.0f && path.m_angles.m_y == 90.0f && path_at( portal, 12, path ) &&
			       path.m_portal && std::fabs( path.m_position.m_x - 898.0f ) < 0.001f && path_at( portal, 13, path ) &&
			       !path.m_portal && path.m_position.m_x == 900.0f ) )
				return false;

			return true;
		}

		// a trip between near portals is no faster than a player can move; the robot's own trip count
		// marks it.
		bool marks_near_trips( ) {
			path_t path{ };

			std::vector< demos::demo_moment_t > near_trip;
			near_trip.push_back( { 10, { 0.0f, 0.0f, 0.0f }, { }, { }, 0, 0, 0 } );
			near_trip.push_back( { 13, { 0.0f, 0.0f, 255.0f }, { }, { }, 0, 0, 0 } );
			if( !( path_at( near_trip, 11, path ) && !path.m_portal ) )
				return false;

			std::vector< demos::demo_moment_t > walked = near_trip;
			walked[ 1 ].m_position.m_z                 = 15.0f;
			mark_trips( walked, { 14 }, { } );
			mark_trips( near_trip, { 14 }, { } );
			if( !( !walked[ 1 ].m_portal && near_trip[ 1 ].m_portal && path_at( near_trip, 11, path ) &&
			       path.m_portal && path.m_position.m_z == 0.0f ) )
				return false;

			return true;
		}

		// slower than that (135 units in 3 ticks) it is a trip when it is shorter through a pair, and
		// who is in it is on the way into the one portal and on from the other.
		bool places_through_portals( ) {
			std::vector< demos::gate_t > pair( 2 );

			for( std::size_t index = 0; index < 2; ++index ) {
				pair[ index ].m_kind     = demos::gate_kind_t::portal;
				pair[ index ].m_owner    = 1;
				pair[ index ].m_portal   = static_cast< std::int32_t >( index ) + 1;
				pair[ index ].m_open     = 12;
				pair[ index ].m_close    = -1;
				pair[ index ].m_position = { 0.0f, 0.0f, middle_height + ( index == 0 ? -30.0f : 165.0f ) };
			}

			if( !( placed_at( placed_through( 0.0f, 135.0f, pair ), 155.0f ) &&
			       placed_at( placed_through( 0.0f, 135.0f, { } ), 90.0f ) &&
			       placed_at( placed_through( 60.0f, 75.0f, pair ), 70.0f ) ) )
				return false;

			return true;
		}

		// a guest's moments every 3 ticks of a jump: the curve through them with each one's velocity is
		// the jump itself.
		bool curves_jumps( ) {
			path_t path{ };

			std::vector< demos::demo_moment_t > jump;
			for( std::int32_t tick = 0; tick <= 12; tick += 3 )
				jump.push_back( { tick, { 0.0f, 0.0f, jump_height( tick ) }, { }, { }, 0, 0, 0 } );

			if( !( path_at( jump, 4, path ) && std::fabs( path.m_position.m_z - jump_height( 4 ) ) < 0.01f &&
			       path_at( jump, 5, path ) && std::fabs( path.m_position.m_z - jump_height( 5 ) ) < 0.01f &&
			       std::fabs( path.m_velocity.m_z - 250.0f ) < 0.1f ) )
				return false;

			return true;
		}

		// Gel Maze's orange walks into a wall at y 896: the curve doesn't go on into it.
		bool stops_at_walls( ) {
			path_t path{ };

			std::vector< demos::demo_moment_t > wall;

			for( const auto& [ tick, y ] : { std::pair{ 1080, 874.119f }, std::pair{ 1082, 879.861f },
			                                 std::pair{ 1086, 879.969f }, std::pair{ 1089, 878.644f } } )
				wall.push_back( { tick, { 608.0f, y, 446.0f }, { }, { }, 0, 0, 0 } );

			for( std::int32_t tick = 1080; tick <= 1089; ++tick ) {
				if( !( path_at( wall, tick, path ) && path.m_position.m_y <= 879.969f ) )
					return false;
			}

			return true;
		}

		// moments further apart than max_moment_gap: none made up between.
		bool holds_over_gaps( ) {
			path_t path{ };

			std::vector< demos::demo_moment_t > gap;
			gap.push_back( { 10, { 0.0f, 0.0f, 0.0f }, { }, { }, 0, 0, 0 } );
			gap.push_back( { 10 + max_moment_gap + 1, { 100.0f, 0.0f, 0.0f }, { }, { }, 0, 0, 0 } );
			if( !( path_at( gap, 20, path ) && path.m_position.m_x == 0.0f && !path.m_portal ) )
				return false;

			if( !( !path_at( { }, 5, path ) ) )
				return false;

			return true;
		}

		// leaving the ground the rise it makes is taken when faster, not over a portal or faster than
		// jump_reach a tick.
		bool takes_the_rise( ) {
			path_t       up{ { 0.0f, 0.0f, 2.0f }, { 0.0f, 0.0f, 10.0f }, { }, false };
			const path_t below{ { 0.0f, 0.0f, 0.0f }, { }, { }, false };
			give_rise( up, below );
			path_t portal_up{ { 0.0f, 0.0f, 2.0f }, { 0.0f, 0.0f, 10.0f }, { }, true },
			    far_up{ { 0.0f, 0.0f, 80.0f }, { 0.0f, 0.0f, 10.0f }, { }, false };
			path_t falling{ { 0.0f, 0.0f, -2.0f }, { 0.0f, 0.0f, -100.0f }, { }, false };
			give_rise( portal_up, below );
			give_rise( far_up, below );
			give_rise( falling, below );
			if( !( up.m_velocity.m_z == 120.0f && portal_up.m_velocity.m_z == 10.0f && far_up.m_velocity.m_z == 10.0f &&
			       falling.m_velocity.m_z == -100.0f ) )
				return false;

			return true;
		}

		// placed in the other player, it gives way the shortest way; a crouched player is shorter.
		bool gives_way( ) {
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
			if( !( std::fabs( aside.m_x - 32.05f ) < 0.001f && aside.m_y == 0.0f &&
			       std::fabs( on_top.m_z - 72.05f ) < 0.001f && on_top.m_x == 0.0f &&
			       std::fabs( under.m_z + 72.05f ) < 0.001f && apart_x.m_x == 40.0f && over.m_z == 40.0f &&
			       low.m_z == -40.0f && unknown.m_x == 10.0f ) )
				return false;

			return true;
		}

		// with a body, only the rest of its width off them, sideways.
		bool steps_beside( ) {
			player_state_t other{ };
			other.m_known = true;

			const vector_t graze  = beside( { 29.5f, 3.0f, 0.0f }, false, other );
			const vector_t pushed = beside( { 5.0f, -20.0f, 0.0f }, false, other );
			const vector_t head   = beside( { 10.0f, 0.0f, 69.0f }, false, other );
			const vector_t off    = beside( { 33.0f, 0.0f, 0.0f }, false, other );
			if( !( std::fabs( graze.m_x - 32.05f ) < 0.001f && graze.m_y == 3.0f &&
			       std::fabs( pushed.m_y + 23.05f ) < 0.001f && pushed.m_x == 5.0f && head.m_x == 10.0f &&
			       head.m_z == 69.0f && off.m_x == 33.0f ) )
				return false;

			return true;
		}

		// a press of attack, attack2 or use, not a hold or another button.
		bool fires_on_presses( ) {
			demos::usercmd_t pressed{ }, held_down{ }, jumping{ };
			pressed.m_buttons   = button_attack;
			held_down.m_buttons = button_attack | button_jump;
			jumping.m_buttons   = button_jump | button_duck;
			demos::usercmd_t use{ }, attack2{ };
			use.m_buttons     = button_use | button_attack;
			attack2.m_buttons = button_attack2;
			if( !( fires( pressed, nullptr ) && fires( pressed, &jumping ) && !fires( held_down, &pressed ) &&
			       fires( use, &held_down ) && fires( attack2, &held_down ) && !fires( jumping, nullptr ) &&
			       !fires( jumping, &jumping ) && !fires( { }, nullptr ) ) )
				return false;

			return true;
		}

		// a guest's tick_counts out of the demo's order, and commands that ran late on the run's server.
		bool keeps_guest_clock( ) {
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

			// a guest's commands ran 4 ticks late on the run's server; its moments stay on their ticks.
			auto late_commands = commands;
			auto late_moments  = guest;
			to_run_clock( late_commands, late_moments, 4 );
			if( !( late_commands.size( ) == 4 && late_commands[ 0 ].m_tick == 304 &&
			       late_commands[ 0 ].m_command.m_tick == 300 &&
			       demos::usercmd_at( late_commands, 306 )->m_command.m_angles.m_y == 6.0f &&
			       !demos::usercmd_at( late_commands, 303 ) && late_moments.size( ) == 2 &&
			       late_moments[ 0 ].m_tick == 301 ) )
				return false;

			to_run_clock( commands, guest );
			if( !( commands.size( ) == 4 && commands[ 0 ].m_tick == 300 && commands[ 1 ].m_tick == 301 &&
			       commands[ 1 ].m_command.m_angles.m_y == 4.0f && commands[ 2 ].m_command.m_angles.m_y == 2.0f &&
			       demos::usercmd_at( commands, 302 )->m_command.m_angles.m_y == 6.0f &&
			       !demos::usercmd_at( commands, 299 ) && guest.size( ) == 2 && guest[ 0 ].m_tick == 301 &&
			       guest[ 0 ].m_position.m_x == 8.0f && guest[ 1 ].m_tick == 302 ) )
				return false;

			return true;
		}

		// a recorded command as the player's.
		bool copies_command( ) {
			demos::usercmd_t recorded{ };
			recorded.m_angles  = { 1.0f, 2.0f, 3.0f };
			recorded.m_forward = 175.0f;
			recorded.m_buttons = button_jump;
			recorded.m_weapon  = 9;
			player_command_t command{ };
			command_from( recorded, command );

			if( !( command.m_angles.m_y == 2.0f && command.m_forward == 175.0f && command.m_buttons == button_jump &&
			       robot_slot( robot_t::blue ) == 0 && robot_slot( robot_t::orange ) == 1 ) )
				return false;

			return true;
		}

		// the recorded partner's timeline on the run's server clock, and its path between the moments.
		bool test_partner_logic( ) {
			std::vector< demos::demo_moment_t > moments;
			std::vector< demos::server_tick_t > server_ticks;

			for( std::int32_t tick = 10; tick <= 100; tick += 2 ) {
				moments.push_back( { tick, { static_cast< float >( tick ), 0.0f, 0.0f }, { }, { }, 0, 0, 0 } );
				server_ticks.push_back( { tick, 100 + tick } );
			}

			return counts_run_ticks( server_ticks ) && shares_host_timer( ) && follows_path( moments ) &&
			       crosses_portals( ) && marks_near_trips( ) && places_through_portals( ) && curves_jumps( ) &&
			       stops_at_walls( ) && holds_over_gaps( ) && takes_the_rise( ) && gives_way( ) && steps_beside( ) &&
			       fires_on_presses( ) && keeps_guest_clock( ) && copies_command( );
		}

		// writes count bits of value at the bit position, low bit first.
		void put_bits( std::vector< std::uint8_t >& body, std::size_t& at, std::uint32_t value, std::size_t count ) {
			for( std::size_t bit = 0; bit < count; ++bit, ++at ) {
				const std::uint32_t one = ( value >> bit ) & 1u;
				body[ at / 8 ]          = static_cast< std::uint8_t >( body[ at / 8 ] | one << ( at % 8 ) );
			}
		}

		// a guest's demo of the partner: packets every 2 ticks from 10 to 100 at x = tick, server tick 500 + tick,
		// and a command a tick with that tick as yaw; 561 presses attack. with signals, taunt, point and countdown.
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
				const float                 yaw = static_cast< float >( made ), forward = 175.0f;
				std::uint32_t               yaw_bits{ }, forward_bits{ };
				std::memcpy( &yaw_bits, &yaw, 4 );
				std::memcpy( &forward_bits, &forward, 4 );
				put_bits( body, at, 1, 1 ), put_bits( body, at, static_cast< std::uint32_t >( tick ), 32 );
				put_bits( body, at, 1, 1 ), put_bits( body, at, static_cast< std::uint32_t >( made ), 32 );
				put_bits( body, at, 0, 1 ), put_bits( body, at, 1, 1 ), put_bits( body, at, yaw_bits, 32 ),
				    put_bits( body, at, 0, 1 );
				put_bits( body, at, 1, 1 ), put_bits( body, at, forward_bits, 32 );
				put_bits( body, at, 0, 1 ), put_bits( body, at, 0, 1 ), put_bits( body, at, 1, 1 ),
				    put_bits( body, at, made == 561 || made == 562 ? button_attack : 0u, 32 );
				add_frame( demo, 5, tick );
				add_int( demo, tick );
				add_int( demo, static_cast< std::int32_t >( body.size( ) ) );
				demo.insert( demo.end( ), body.begin( ), body.end( ) );
			}

			add_frame( demo, 7, 101 );
			return std::string( demo.begin( ), demo.end( ) );
		}

		// what the partner dropped, as drops on the run's clock, and which of our entities is the run's.
		struct drop_world_t {
			std::vector< server_entity_t > m_entities;  // by index; a null class is none
		};

		demos::demo_moment_t dropped_at( std::int32_t tick, float x, float z ) {
			return demos::demo_moment_t{ tick, { x, 0.0f, z }, { }, { 0.0f, 90.0f, 0.0f }, 0, 0, tick };
		}

		bool drop_entity( void* context, std::int32_t index, server_entity_t& entity ) {
			const auto& found = *static_cast< drop_world_t* >( context );
			if( index < 0 || static_cast< std::size_t >( index ) >= found.m_entities.size( ) ||
			    !found.m_entities[ static_cast< std::size_t >( index ) ].m_class )
				return false;

			entity = found.m_entities[ static_cast< std::size_t >( index ) ];

			return true;
		}

		// on the path from the drop: between packets, falling (on the curve through them), and still
		// at the end.
		bool falls_and_rests( const std::vector< recorded_partner::partner_drop_t >& drops ) {
			path_t path{ };
			if( !( path_at( drops[ 0 ].m_path, 134, path ) && path.m_position.m_x == 60.0f &&
			       path.m_position.m_z < 27.0f && path.m_position.m_z > 18.0f && path.m_velocity.m_z < 0.0f &&
			       path.m_velocity.m_x == 0.0f && path.m_angles.m_y == 90.0f ) )
				return false;

			if( !( path_at( drops[ 0 ].m_path, 145, path ) && path.m_position.m_z == 18.0f &&
			       path.m_velocity.m_x == 0.0f && path.m_velocity.m_z == 0.0f ) )
				return false;

			if( !( first_drop( drops, 100 ) == 0 && first_drop( drops, 192 ) == 0 && first_drop( drops, 193 ) == 1 &&
			       first_drop( drops, 300 ) == 1 && first_drop( drops, 301 ) == 2 ) )
				return false;

			return true;
		}

		// our entities: the run's index holds a cube near its place; else the nearest cube within
		// reach, never a button or one too far.
		bool matches_entities( ) {
			drop_world_t world;
			world.m_entities.resize( 200 );
			world.m_entities[ 104 ] = { "prop_weighted_cube", { 70.0f, 0.0f, 30.0f }, { }, {} };
			world.m_entities[ 50 ]  = { "prop_weighted_cube", { 400.0f, 0.0f, 0.0f }, { }, {} };
			world.m_entities[ 51 ]  = { "prop_floor_button", { 0.0f, 0.0f, 0.0f }, { }, {} };
			world.m_entities[ 52 ]  = { "prop_physics_override", { 10.0f, 0.0f, 0.0f }, { }, {} };
			if( !( match_entity( 104, { 60.0f, 0.0f, 30.0f }, drop_entity, &world ) == 104 ) )
				return false;

			if( !( match_entity( 7, { 0.0f, 0.0f, 0.0f }, drop_entity, &world ) == 52 &&
			       match_entity( 7, { 390.0f, 0.0f, 0.0f }, drop_entity, &world ) == 50 ) )
				return false;

			if( !( match_entity( 104, { 0.0f, 0.0f, 700.0f }, drop_entity, &world ) == -1 &&
			       match_entity( 104, { }, nullptr, nullptr ) == -1 &&
			       match_entity( 104, { 0.0f, 0.0f, 400.0f }, drop_entity, &world ) == 104 ) )
				return false;
			// its own index farther
			if( !( carriable( "prop_weighted_cube" ) && carriable( "prop_physics" ) &&
			       carriable( "npc_portal_turret_floor" ) && carriable( "prop_monster_box" ) &&
			       !carriable( "prop_floor_button" ) && !carriable( "player" ) && !carriable( nullptr ) ) )
				return false;

			return true;
		}

		bool test_partner_drops( ) {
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
			                 { dropped_at( 100, 0.0f, 0.0f ), dropped_at( 127, 50.0f, 30.0f ),
			                   dropped_at( 130, 60.0f, 30.0f ), dropped_at( 133, 60.0f, 27.0f ),
			                   dropped_at( 136, 60.0f, 18.0f ), dropped_at( 145, 60.0f, 18.0f ) } };
			carried[ 1 ] = {
			    104,
			    "CPropWeightedCube",
			    200,
			    230,
			    233,
			    240,
			    -1,
			    { dropped_at( 200, 60.0f, 18.0f ), dropped_at( 230, 90.0f, 30.0f ), dropped_at( 233, 90.0f, 28.0f ) } };
			carried[ 2 ] = { 67,  "CPropWeightedCube",
			                 300, 400,
			                 -1,  400,
			                 -1,  { dropped_at( 300, 0.0f, 0.0f ), dropped_at( 400, 9.0f, 0.0f ) } };
			std::vector< partner_drop_t > drops;
			drops_from( carried, drops );

			// the first is checked before its next pickup's packet, less the margin.
			if( !( drops.size( ) == 2 && drops[ 0 ].m_entity == 104 && drops[ 0 ].m_from == 131 &&
			       drops[ 0 ].m_to == 145 && drops[ 0 ].m_check == 200 - pickup_margin &&
			       drops[ 0 ].m_path.size( ) == 4 && drops[ 0 ].m_path.front( ).m_tick == 130 &&
			       drops[ 1 ].m_from == 231 && drops[ 1 ].m_to == 240 && drops[ 1 ].m_check == 240 + rest_check_ticks &&
			       drops[ 0 ].m_ours == -2 && !drops[ 0 ].m_checked ) )
				return false;

			return falls_and_rests( drops ) && matches_entities( );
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

			static recorded_partner::demo_state_t find_demo( void* context, const char* map, robot_t robot, char* path,
			                                                 std::size_t size, std::int32_t* ticks ) {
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
			}

			static bool set_source( void* context, std::int32_t player, command_source_fn_t source,
			                        void* source_context ) {
				auto& rig            = *static_cast< partner_rig_t* >( context );
				rig.m_player         = player;
				rig.m_source         = source;
				rig.m_source_context = source_context;

				return true;
			}

			static bool teleport( void* context, std::int32_t, const vector_t* position, const vector_t* angles,
			                      const vector_t* ) {
				auto& rig = *static_cast< partner_rig_t* >( context );

				if( position ) {
					rig.m_teleports.push_back( *position );
					rig.m_angles.push_back( angles ? *angles : vector_t{ } );
				}

				return true;
			}

			static bool place( void* context, std::int32_t, const vector_t& position, const vector_t& velocity ) {
				auto& rig = *static_cast< partner_rig_t* >( context );
				rig.m_placed.push_back( position );
				rig.m_placed_velocity.push_back( velocity );

				return true;
			}

			static bool run( void* context, const char* command ) {
				static_cast< partner_rig_t* >( context )->m_commands.emplace_back( command );
				return true;
			}

			static void toast( void* context, const char* text ) {
				static_cast< partner_rig_t* >( context )->m_toasts.emplace_back( text );
			}

			static bool sweep( void*, const vector_t&, const vector_t&, const vector_t&, const vector_t&,
			                   const std::int32_t*, std::size_t, std::int32_t, sweep_t& out ) {
				out = { };
				return true;
			}

			static bool name( void* context, const char* name ) {
				static_cast< partner_rig_t* >( context )->m_names.emplace_back( name ? name : "" );
				return true;
			}

			static bool start( void* context, const char* map ) {
				auto& rig = *static_cast< partner_rig_t* >( context );
				rig.m_starts.emplace_back( map );

				return rig.m_partner && rig.m_partner->arm( map );
			}

			recorded_partner::sources_t sources( Events& events, Config& config ) {
				recorded_partner::sources_t sources{ };
				sources.m_events     = &events;
				sources.m_config     = &config;
				sources.m_demo       = find_demo;
				sources.m_set_source = set_source;
				sources.m_teleport   = teleport;
				sources.m_place      = place;
				sources.m_run        = run;
				sources.m_toast      = toast;
				sources.m_sweep      = sweep;
				sources.m_name       = name;
				sources.m_start      = start;
				sources.m_context    = this;
				return sources;
			}
		};

		// a frame for every tick from first to last.
		void play_ticks( Events& events, game_state_t& state, std::int32_t first, std::int32_t last ) {
			const frame_event_t frame{ 1, 0.016f, &state };

			for( std::int32_t tick = first; tick <= last; ++tick ) {
				state.m_tick = tick;
				events.dispatch( frame );
			}
		}

		// the forward move the partner's source gives at a tick, -1 when it gives none.
		float forward_at( partner_rig_t& rig, std::int32_t tick ) {
			player_command_t command{ };

			return rig.m_source && rig.m_source( rig.m_source_context, tick, command ) ? command.m_forward : -1.0f;
		}

		// the demo is read on its own thread; frames take it. the other robot's demo is asked for too,
		// for the run's timer.
		bool takes_demo( Events& events, partner_rig_t& rig, game_state_t& state ) {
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

			// the other robot's demo is asked for too, for the run's timer; this one has none.
			if( !( rig.m_player == 1 && rig.m_commands.empty( ) && rig.m_robots.size( ) >= 2 &&
			       rig.m_robots[ 0 ] == robot_t::orange && rig.m_robots[ 1 ] == robot_t::blue ) )
				return false;

			return true;
		}

		// the run starts at the server's 540: our 1005 is the run's 545, the command made for it.
		bool drives_run( partner_rig_t& rig ) {
			player_command_t command{ };
			if( !( rig.m_source( rig.m_source_context, 1005, command ) && command.m_angles.m_y == 545.0f &&
			       command.m_forward == 175.0f && !rig.m_source( rig.m_source_context, 999, command ) &&
			       rig.m_source( rig.m_source_context, 1061, command ) &&
			       !rig.m_source( rig.m_source_context, 1062, command ) ) )
				return false;

			return true;
		}

		// near its run it is placed; far off it is teleported, once per tick.
		bool follows_run( Events& events, partner_rig_t& rig, game_state_t& state ) {
			const frame_event_t frame{ 1, 0.016f, &state };

			state.m_partner.m_known    = true;
			state.m_partner.m_position = { 46.0f, 0.0f, 0.0f };
			state.m_tick               = 1010;
			events.dispatch( frame );
			if( !( rig.m_teleports.empty( ) && rig.m_placed.size( ) == 1 &&
			       std::fabs( rig.m_placed[ 0 ].m_x - 50.0f ) < 0.001f &&
			       std::fabs( rig.m_placed_velocity[ 0 ].m_x - 60.0f ) < 0.001f ) )
				return false;

			state.m_partner.m_position = { 500.0f, 0.0f, 0.0f };
			state.m_tick               = 1011;
			events.dispatch( frame );
			events.dispatch( frame );
			if( !( rig.m_teleports.size( ) == 1 && std::fabs( rig.m_teleports[ 0 ].m_x - 51.0f ) < 0.001f &&
			       rig.m_placed.size( ) == 1 && rig.m_toasts.empty( ) ) )
				return false;

			return true;
		}

		// the command made for 561 presses attack with the run's view.
		bool shoots( partner_rig_t& rig ) {
			player_command_t shot{ };
			rig.m_source( rig.m_source_context, 1021, shot );
			if( !( ( shot.m_buttons & button_attack ) != 0 && shot.m_angles.m_y == 561.0f &&
			       rig.m_teleports.size( ) == 1 ) )
				return false;

			return true;
		}

		// past its last command (made for 601), the run's end is said once.
		bool says_end_once( Events& events, partner_rig_t& rig, game_state_t& state ) {
			const frame_event_t frame{ 1, 0.016f, &state };

			state.m_tick = 1062;
			events.dispatch( frame );
			state.m_tick = 1063;
			events.dispatch( frame );
			if( !( rig.m_toasts.size( ) == 1 && rig.m_toasts[ 0 ].find( "ended" ) != std::string::npos &&
			       rig.m_teleports.size( ) == 1 ) )
				return false;

			return true;
		}

		// run mode gives the controls back; playing blue, the player takes orange; a single-player map
		// ends the session.
		bool hands_back( Events& events, partner_rig_t& rig, recorded_partner::RecordedPartner& partner,
		                 Config& config ) {
			events.dispatch( mode_changed_event_t{ run_mode_t::run, run_mode_t::practice } );
			if( !( !partner.armed( ) && rig.m_source == nullptr ) )
				return false;

			// blue: the player takes orange at the level's start.
			config.set_text( config.find( recorded_partner::robot_setting ), "blue" );
			partner.arm( "mp_coop_doors" );
			events.dispatch( level_start_event_t{ "mp_coop_doors", 2000 } );
			if( !( rig.m_player == 0 && rig.m_commands.size( ) == 1 && rig.m_commands[ 0 ] == "p2sr_switch_robot" ) )
				return false;

			// a single-player map: the session ends.
			events.dispatch( map_loaded_event_t{ "sp_a1_intro1" } );
			if( !( !partner.armed( ) && !partner.session( ) && rig.m_source == nullptr ) )
				return false;

			return true;
		}

		// armed for a map: the partner's demo is read, placed on its run every tick and shoots as recorded;
		// the run's end is said and leaving practice hands the controls back.
		bool test_recorded_partner( ) {
			// // both robots' demos and an installed partner.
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

			// // armed only when on, and only for a coop map.
			if( !( !partner.arm( "mp_coop_doors" ) ) )
				return false;

			partner.set_enabled( true );
			if( !( !partner.arm( "sp_a1_intro1" ) && partner.arm( "mp_coop_doors" ) ) )
				return false;

			// // in the map, then the whole run.
			game_state_t state{ };
			copy_text( state.m_map, sizeof( state.m_map ), "mp_coop_doors" );
			state.m_tick = 990;

			if( !( takes_demo( events, rig, state ) && drives_run( rig ) && follows_run( events, rig, state ) &&
			       shoots( rig ) && says_end_once( events, rig, state ) &&
			       hands_back( events, rig, partner, config ) ) )
				return false;

			partner.remove( );

			return true;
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

		// a savestate from while the partner stood puts the standing clock back, one from after it the
		// clock that goes on.
		bool keeps_standing_clock( Events& events, partner_rig_t& rig, recorded_partner::RecordedPartner& partner,
		                           game_state_t& state ) {
			// // standing where the recording stood.
			play_ticks( events, state, 1001, 1150 );
			if( !( forward_at( rig, 1150 ) == 0.0f && partner.waited( ) > 0 ) )
				return false;

			// // a save while standing, one after, and a load of each.
			partner.savestate_done( false, 1, true );
			play_ticks( events, state, 1151, 1200 );
			if( !( forward_at( rig, 1201 ) == 175.0f ) )
				return false;

			partner.savestate_done( false, 2, true );

			partner.savestate_done( true, 1, true );
			play_ticks( events, state, 1151, 1160 );
			if( !( forward_at( rig, 1160 ) == 0.0f ) )
				return false;

			partner.savestate_done( true, 2, true );
			play_ticks( events, state, 1201, 1202 );
			if( !( forward_at( rig, 1202 ) == 175.0f ) )
				return false;

			return true;
		}

		// Exact from the next level start.
		bool turns_exact( Events& events, partner_rig_t& rig, recorded_partner::RecordedPartner& partner,
		                  Config& config, setting_id_t timing ) {
			char body[ 32 ]{ };
			partner.body_status( body, sizeof( body ) );
			if( !( std::strcmp( body, "exact" ) != 0 ) )
				return false;

			config.set_text( timing, "strict" );
			events.dispatch( level_start_event_t{ "mp_coop_doors", 2000 } );
			partner.body_status( body, sizeof( body ) );
			if( !( std::strcmp( body, "exact" ) == 0 && rig.m_toasts.empty( ) ) )
				return false;

			return true;
		}

		// Adaptive is the default timing: a savestate puts the clock of its moment back, and Exact applies
		// from the next level start.
		bool test_recorded_partner_waits( ) {
			TempFolder    folder{ "recorded_partner_waits" };
			partner_rig_t rig;
			rig.m_path = folder.file( "partner.dem" );
			write_file( rig.m_path, partner_demo( ) );
			Events events;
			Config config;
			write_file( folder.file( settings_file_name ), "version = 3\nrecorded_partner_timing = no_longer\n" );
			if( !( config.load( folder.path( ) ) ) )
				return false;

			recorded_partner::RecordedPartner partner;

			if( !partner.install( rig.sources( events, config ) ) )
				return false;

			partner.set_enabled( true );
			const setting_id_t timing = config.find( recorded_partner::timing_setting );
			if( !( timing != invalid_setting && std::strcmp( config.text( timing ), "adaptive" ) == 0 &&
			       recorded_partner::timing_setting_info( ).m_default_text == std::string( "adaptive" ) ) )
				return false;

			// the run starts at the server's 540: it stands at 586, our 1046, for 150 ticks.
			if( !( partner.arm( "mp_coop_doors" ) && partner_drives( events, rig, "mp_coop_doors", 1000 ) &&
			       partner.test_hold( 46, 150 ) ) )
				return false;

			game_state_t state{ };
			copy_text( state.m_map, sizeof( state.m_map ), "mp_coop_doors" );
			state.m_partner.m_known    = true;
			state.m_partner.m_position = { 42.0f, 0.0f, 0.0f };
			if( !( keeps_standing_clock( events, rig, partner, state ) &&
			       turns_exact( events, rig, partner, config, timing ) ) )
				return false;

			partner.remove( );

			return true;
		}

		// the guest's taunt, ping and countdown play as the second player's commands at the run's ticks, each
		// once; a restart plays them again and a jump ahead skips them.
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
			// the run starts at the server's 540: its 560 is our 1020.
			play_ticks( events, state, 1001, 1019 );
			if( !( rig.m_commands.empty( ) ) )
				return false;

			play_ticks( events, state, 1020, 1045 );
			if( !( rig.m_commands.size( ) == 3 && rig.m_commands[ 0 ] == "cmd2 taunt laugh" &&
			       rig.m_commands[ 1 ].rfind( "cmd1 script ", 0 ) == 0 &&
			       rig.m_commands[ 1 ].find( R"("Command","signify look -1 0 ")" ) != std::string::npos &&
			       rig.m_commands[ 2 ] == "cmd2 signify countdown -1 3.00 -300.00 400.00 20.00 0.000 0.000 1.000" ) )
				return false;

			// a restart: again.
			events.dispatch( level_start_event_t{ "mp_coop_doors", 2000 } );
			play_ticks( events, state, 2001, 2045 );
			if( !( rig.m_commands.size( ) == 6 && rig.m_commands[ 3 ] == rig.m_commands[ 0 ] ) )
				return false;

			// a jump past the taunt and the point skips them.
			events.dispatch( level_start_event_t{ "mp_coop_doors", 4000 } );
			play_ticks( events, state, 4001, 4001 );
			play_ticks( events, state, 4035, 4045 );
			if( !( rig.m_commands.size( ) == 7 && rig.m_commands[ 6 ] == rig.m_commands[ 2 ] ) )
				return false;

			partner.remove( );

			return true;
		}

		// a taunt and a whole ping as cmd<n>.
		bool writes_taunt_and_ping( ) {
			using recorded_partner::signal_command;

			demos::demo_signal_t signal{ };
			signal.m_kind = demos::signal_kind_t::taunt;
			copy_text( signal.m_name, sizeof( signal.m_name ), "robotDance" );
			std::string command;
			if( !( signal_command( signal, 0, { }, command ) && command == "cmd1 taunt robotDance" ) )
				return false;

			signal.m_kind     = demos::signal_kind_t::ping;
			signal.m_delay    = 0.5f;
			signal.m_position = { 1.0f, -2.5f, 64.0f };
			signal.m_normal   = { 1.0f, 0.0f, 0.0f };
			copy_text( signal.m_name, sizeof( signal.m_name ), "box_pickup" );
			if( !( signal_command( signal, 1, { }, command ) &&
			       command == "cmd2 signify box_pickup -1 0.50 1.00 -2.50 64.00 1.000 0.000 0.000" ) )
				return false;

			return true;
		}

		// a ping without a place as three script lines that trace from the partner's eye.
		bool writes_point( ) {
			using recorded_partner::signal_command;
			demos::demo_signal_t signal{ };
			std::string          command;

			signal.m_kind = demos::signal_kind_t::point;
			copy_text( signal.m_name, sizeof( signal.m_name ), "look" );
			if( !( signal_command( signal, 0, { 90.0f, 0.0f, 0.0f }, command ) ) )
				return false;

			std::size_t lines{ }, longest{ }, start{ };
			while( start <= command.size( ) ) {
				const std::size_t end = std::min( command.find( '\n', start ), command.size( ) );
				longest               = std::max( longest, end - start );
				++lines;
				start = end + 1;
			}

			// straight down: the view ray reaches 8192 below the eye.
			if( !( lines == 3 && longest < 512 &&
			       command.find( R"({::p2sr_e<-Entities.FindByClassname(null,"player")})" ) != std::string::npos &&
			       command.find( "{::p2sr_a<-Vector(0.00,0.00,-8192.00)}" ) != std::string::npos &&
			       command.find( R"("Command","signify look -1 0 ")" ) != std::string::npos &&
			       command.find( ';' ) == std::string::npos ) )
				return false;

			return true;
		}

		// names the game wouldn't take and other slots are refused.
		bool refuses_bad_signals( ) {
			using recorded_partner::signal_command;
			demos::demo_signal_t signal{ };
			std::string          command;
			signal.m_kind = demos::signal_kind_t::point;

			copy_text( signal.m_name, sizeof( signal.m_name ), "look;quit" );
			if( !( !signal_command( signal, 0, { }, command ) && command.empty( ) &&
			       ( copy_text( signal.m_name, sizeof( signal.m_name ), "look" ), true ) &&
			       !signal_command( signal, 2, { }, command ) ) )
				return false;

			return true;
		}

		// the next signal from a tick on.
		bool finds_next_signal( ) {
			const std::vector< recorded_partner::partner_signal_t > signals{
			    { 10, "a" }, { 20, "b" }, { 20, "c" }, { 30, "d" } };

			if( !( recorded_partner::first_signal( signals, 5 ) == 0 &&
			       recorded_partner::first_signal( signals, 20 ) == 1 &&
			       recorded_partner::first_signal( signals, 21 ) == 3 &&
			       recorded_partner::first_signal( signals, 31 ) == 4 ) )
				return false;

			return true;
		}

		// the console lines of a taunt and a ping; names the game wouldn't take and other slots are refused.
		bool test_partner_signal_commands( ) {
			using recorded_partner::signal_command;
			return writes_taunt_and_ping( ) && writes_point( ) && refuses_bad_signals( ) && finds_next_signal( );
		}

		// Doors, then Buttons: each map's demo, and the partner plays it.
		bool follows_maps( Events& events, partner_rig_t& rig, recorded_partner::RecordedPartner& partner ) {
			if( !( partner.arm( "mp_coop_doors" ) && partner.session( ) &&
			       partner_drives( events, rig, "mp_coop_doors", 1000 ) ) )
				return false;

			events.dispatch( map_loaded_event_t{ "mp_coop_doors" } );
			if( !( partner.armed( ) && rig.m_maps.back( ) == "mp_coop_doors" && rig.m_source != nullptr ) )
				return false;

			events.dispatch( map_loaded_event_t{ "mp_coop_race_2" } );
			if( !( partner.armed( ) && partner.session( ) && rig.m_maps.back( ) == "mp_coop_race_2" &&
			       rig.m_source == nullptr && partner_drives( events, rig, "mp_coop_race_2", 3000 ) ) )
				return false;

			return true;
		}

		// a map without a demo of the partner: none, and it says so; the next map has one again.
		bool goes_on_without_demo( Events& events, partner_rig_t& rig, recorded_partner::RecordedPartner& partner ) {
			rig.m_no_demo = "mp_coop_laser_2";
			events.dispatch( map_loaded_event_t{ "mp_coop_laser_2" } );
			events.dispatch( level_start_event_t{ "mp_coop_laser_2", 4000 } );
			player_command_t probe{ };
			if( !( partner.session( ) && !rig.m_toasts.empty( ) &&
			       rig.m_toasts.back( ).find( "no demo" ) != std::string::npos &&
			       !( rig.m_source && rig.m_source( rig.m_source_context, 4005, probe ) ) ) )
				return false;

			events.dispatch( map_loaded_event_t{ "mp_coop_rat_maze" } );
			if( !( partner_drives( events, rig, "mp_coop_rat_maze", 5000 ) ) )
				return false;

			return true;
		}

		// the menu ends the session, and Next chamber may carry it on until a map loads.
		bool ends_at_menu_until_map( Events& events, partner_rig_t& rig, recorded_partner::RecordedPartner& partner ) {
			game_state_t menu{ };
			events.dispatch( frame_event_t{ 1, 0.016f, &menu } );
			if( !( !partner.session( ) && !partner.armed( ) && rig.m_source == nullptr && partner.left_to_menu( ) ) )
				return false;

			events.dispatch( map_loaded_event_t{ "mp_coop_rat_maze" } );
			if( !( !partner.left_to_menu( ) && !partner.armed( ) ) )
				return false;

			return true;
		}

		// started from a map, the menu before its load doesn't end it.
		bool survives_menu_before_load( Events& events, recorded_partner::RecordedPartner& partner ) {
			game_state_t menu{ };

			if( !( partner.arm( "mp_coop_doors" ) ) )
				return false;

			events.dispatch( frame_event_t{ 1, 0.016f, &menu } );
			if( !( partner.session( ) && partner.armed( ) && !partner.left_to_menu( ) ) )
				return false;

			return true;
		}

		// a single-player map, run mode and the feature off end it too, without carrying it on.
		bool ends_without_carrying( Events& events, recorded_partner::RecordedPartner& partner ) {
			events.dispatch( map_loaded_event_t{ "sp_a1_intro1" } );
			if( !( !partner.session( ) && !partner.armed( ) && !partner.left_to_menu( ) ) )
				return false;

			partner.arm( "mp_coop_doors" );
			events.dispatch( mode_changed_event_t{ run_mode_t::run, run_mode_t::practice } );
			if( !( !partner.session( ) && !partner.left_to_menu( ) ) )
				return false;

			partner.arm( "mp_coop_doors" );
			partner.set_enabled( false );
			if( !( !partner.session( ) && !partner.armed( ) ) )
				return false;

			events.dispatch( map_loaded_event_t{ "mp_coop_race_2" } );
			if( !( !partner.armed( ) ) )
				return false;

			return true;
		}

		// the partner belongs to the session: each coop map arms it; a single-player map, the menu, run mode
		// or the feature off ends it, and only the menu leaves it for Next chamber.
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

			if( !( follows_maps( events, rig, partner ) && goes_on_without_demo( events, rig, partner ) &&
			       ends_at_menu_until_map( events, rig, partner ) && survives_menu_before_load( events, partner ) &&
			       ends_without_carrying( events, partner ) ) )
				return false;

			partner.remove( );

			return true;
		}

		// the row reads as You play while it stores the partner's robot, so a saved config keeps the partner;
		// an orange partner takes its runner's name on the scoreboard, a blue one doesn't.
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
			if( !( info && std::strcmp( info->m_label, "You play" ) == 0 && info->m_choice_count == 2 &&
			       std::strcmp( info->m_choices[ 0 ].m_id, "orange" ) == 0 &&
			       std::strcmp( info->m_choices[ 0 ].m_label, "Blue (Atlas)" ) == 0 &&
			       std::strcmp( info->m_choices[ 1 ].m_id, "blue" ) == 0 &&
			       std::strcmp( info->m_choices[ 1 ].m_label, "Orange (P-body)" ) == 0 ) )
				return false;

			// the saved "blue": the partner plays blue, the player takes orange, no name.
			if( !( std::strcmp( config.text( setting ), "blue" ) == 0 && partner.arm( "mp_coop_doors" ) &&
			       partner_drives( events, rig, "mp_coop_doors", 1000 ) && rig.m_player == 0 &&
			       rig.m_commands.size( ) == 1 && rig.m_commands[ 0 ] == "p2sr_switch_robot" && rig.m_names.empty( ) ) )
				return false;

			// You play Blue: an orange partner, named after its runner until the session ends.
			config.set_text( setting, "orange" );
			if( !( partner.arm( "mp_coop_doors" ) && partner_drives( events, rig, "mp_coop_doors", 2000 ) &&
			       rig.m_player == 1 && rig.m_commands.size( ) == 1 && !rig.m_names.empty( ) &&
			       rig.m_names.back( ) == "player" ) )
				return false;

			events.dispatch( level_start_event_t{ "mp_coop_doors", 3000 } );
			if( !( rig.m_names.back( ) == "player" ) )
				return false;

			partner.stop( );
			if( !( rig.m_names.back( ).empty( ) ) )
				return false;

			const std::size_t names = rig.m_names.size( );
			partner.stop( );
			if( !( rig.m_names.size( ) == names ) )
				return false;

			partner.remove( );

			return true;
		}

		// a change starts the chamber again on the next frame, once; not without a session, when changed
		// back or while loading.
		bool switches_on_next_frame( Events& events, partner_rig_t& rig, recorded_partner::RecordedPartner& partner,
		                             game_state_t& state ) {
			// // without a session nothing starts.
			partner.set_player_robot( robot_t::orange );
			events.dispatch( frame_event_t{ 1, 0.016f, &state } );
			if( !( rig.m_starts.empty( ) ) )
				return false;

			// // changed and changed back.
			partner.set_player_robot( robot_t::blue );

			if( !( partner.arm( "mp_coop_doors" ) && partner_drives( events, rig, "mp_coop_doors", 1000 ) &&
			       partner.slot( ) == 1 && rig.m_commands.empty( ) ) )
				return false;

			partner.set_player_robot( robot_t::orange );
			partner.set_player_robot( robot_t::blue );
			events.dispatch( frame_event_t{ 1, 0.016f, &state } );
			if( !( rig.m_starts.empty( ) && partner.slot( ) == 1 ) )
				return false;

			partner.set_player_robot( robot_t::orange );
			state.m_loading = true;
			events.dispatch( frame_event_t{ 1, 0.016f, &state } );
			if( !( rig.m_starts.empty( ) ) )
				return false;

			state.m_loading = false;
			events.dispatch( frame_event_t{ 1, 0.016f, &state } );
			events.dispatch( frame_event_t{ 1, 0.016f, &state } );
			if( !( rig.m_starts.size( ) == 1 && rig.m_starts[ 0 ] == "mp_coop_doors" && partner.session( ) &&
			       partner.slot( ) == 0 ) )
				return false;

			if( !( partner_drives( events, rig, "mp_coop_doors", 2000 ) && rig.m_player == 0 &&
			       rig.m_commands.size( ) == 1 && rig.m_commands[ 0 ] == "p2sr_switch_robot" ) )
				return false;

			return true;
		}

		// the next chamber keeps the new role without another start.
		bool keeps_new_role( Events& events, partner_rig_t& rig ) {
			events.dispatch( map_loaded_event_t{ "mp_coop_race_2" } );
			if( !( partner_drives( events, rig, "mp_coop_race_2", 3000 ) && rig.m_player == 0 &&
			       rig.m_starts.size( ) == 1 ) )
				return false;

			return true;
		}

		// a run without the other robot's demo says so and starts no second time; the way back starts it
		// again.
		bool starts_again_on_way_back( Events& events, partner_rig_t& rig, recorded_partner::RecordedPartner& partner,
		                               game_state_t& state ) {
			rig.m_no_demo = "mp_coop_race_2";
			copy_text( state.m_map, sizeof( state.m_map ), "mp_coop_race_2" );
			partner.set_player_robot( robot_t::blue );
			events.dispatch( frame_event_t{ 1, 0.016f, &state } );
			events.dispatch( frame_event_t{ 1, 0.016f, &state } );
			if( !( rig.m_starts.size( ) == 2 && !rig.m_toasts.empty( ) &&
			       rig.m_toasts.back( ).find( "no demo" ) != std::string::npos && partner.session( ) ) )
				return false;

			rig.m_no_demo.clear( );
			partner.set_player_robot( robot_t::orange );
			events.dispatch( frame_event_t{ 1, 0.016f, &state } );
			if( !( rig.m_starts.size( ) == 3 && partner_drives( events, rig, "mp_coop_race_2", 4000 ) &&
			       rig.m_player == 0 ) )
				return false;

			return true;
		}

		// You play changed while a session's chamber runs starts it again, once,
		// with the partner on the other robot; not when it is changed back
		// before a frame, while loading, on another map or without a session.
		bool test_recorded_partner_role_switch( ) {
			// // an installed partner, in a coop map.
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
			state.m_tick = 1010;

			// // switched, kept, and switched back.
			if( !( switches_on_next_frame( events, rig, partner, state ) && keeps_new_role( events, rig ) &&
			       starts_again_on_way_back( events, rig, partner, state ) ) )
				return false;

			partner.remove( );

			return true;
		}

		// the Practice screen's view: You play reads and writes the partner robot, and the demo is asked for
		// the partner's side, except while the partner in play waits for another map's.
		bool test_recorded_partner_practice_view( ) {
			partner_rig_t rig;
			rig.m_state = recorded_partner::demo_state_t::downloading;
			Events                            events;
			Config                            config;
			recorded_partner::RecordedPartner partner;
			if( !( partner.demo( "mp_coop_doors" ) == recorded_partner::demo_state_t::unknown &&
			       partner.player_robot( ) == robot_t::blue ) )
				return false;

			if( !partner.install( rig.sources( events, config ) ) )
				return false;

			partner.set_enabled( true );

			const setting_id_t setting = config.find( recorded_partner::robot_setting );
			if( !( partner.player_robot( ) == robot_t::blue && std::strcmp( config.text( setting ), "orange" ) == 0 ) )
				return false;

			partner.set_player_robot( robot_t::orange );
			if( !( partner.player_robot( ) == robot_t::orange && std::strcmp( config.text( setting ), "blue" ) == 0 ) )
				return false;

			partner.set_player_robot( robot_t::none );
			if( !( partner.player_robot( ) == robot_t::orange ) )
				return false;

			if( !( partner.demo( "mp_coop_doors" ) == recorded_partner::demo_state_t::downloading &&
			       rig.m_maps.size( ) == 1 && rig.m_maps[ 0 ] == "mp_coop_doors" ) )
				return false;

			// the partner in play waits for Doors: Lasers isn't asked for.
			if( !( partner.arm( "mp_coop_doors" ) ) )
				return false;

			rig.m_maps.clear( );
			if( !( partner.demo( "mp_coop_lasers" ) == recorded_partner::demo_state_t::unknown && rig.m_maps.empty( ) &&
			       partner.demo( "mp_coop_doors" ) == recorded_partner::demo_state_t::downloading &&
			       rig.m_maps.size( ) == 1 ) )
				return false;

			partner.remove( );

			return true;
		}

		// the engine a replay drives: its sources, and what it was told.
		struct replay_rig_t {
			command_source_fn_t         m_source[ 2 ]{ };
			void*                       m_context[ 2 ]{ };
			std::vector< std::int32_t > m_moved;  // the players teleported
			std::vector< vector_t >     m_teleported;
			std::vector< vector_t >     m_placed;
			std::vector< vector_t >     m_views;
			std::vector< std::string >  m_problems;
			bool                        m_refuse{ };

			static bool set_source( void* context, std::int32_t player, command_source_fn_t source,
			                        void* source_context ) {
				auto& rig = *static_cast< replay_rig_t* >( context );

				if( player < 0 || player > 1 )
					return false;

				rig.m_source[ player ]  = source;
				rig.m_context[ player ] = source_context;

				return true;
			}

			static bool teleport( void* context, std::int32_t player, const vector_t* position, const vector_t*,
			                      const vector_t* ) {
				auto& rig = *static_cast< replay_rig_t* >( context );
				rig.m_moved.push_back( player );

				if( position )
					rig.m_teleported.push_back( *position );

				return true;
			}

			static bool place( void* context, std::int32_t, const vector_t& position, const vector_t& ) {
				auto& rig = *static_cast< replay_rig_t* >( context );
				rig.m_placed.push_back( position );

				return !rig.m_refuse;
			}

			static bool run( void*, const char* ) {
				return true;
			}

			static void on_problem( void* context, const char* why ) {
				static_cast< replay_rig_t* >( context )->m_problems.emplace_back( why );
			}

			static bool set_view( void* context, std::int32_t, const vector_t& angles ) {
				static_cast< replay_rig_t* >( context )->m_views.push_back( angles );

				return true;
			}

			recorded_partner::replay_sources_t sources( ) {
				recorded_partner::replay_sources_t sources{ };
				sources.m_set_source = set_source;
				sources.m_teleport   = teleport;
				sources.m_place      = place;
				sources.m_run        = run;
				sources.m_context    = this;

				return sources;
			}
		};

		// a run going +x a unit a tick from 600 to 699, its view turning a degree a tick.
		recorded_partner::replay_demo_t straight_run( ) {
			recorded_partner::replay_demo_t demo{ };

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

			return demo;
		}

		// our 1005 is the first run's 545, our 2005 the second's 575.
		bool drives_own_commands( replay_rig_t& rig ) {
			player_command_t one{ }, other{ };
			if( !( rig.m_source[ 0 ]( rig.m_context[ 0 ], 1005, one ) && one.m_angles.m_y == 545.0f &&
			       rig.m_source[ 1 ]( rig.m_context[ 1 ], 2005, other ) && other.m_angles.m_y == 575.0f ) )
				return false;

			return true;
		}

		// our timer's start stands for the run's; each tick the run is where its timer counted as many
		// ticks as ours, and a demo without its timer keeps its start.
		bool follows_timers( replay_rig_t& rig, recorded_partner::Replay& first, recorded_partner::Replay& second ) {
			player_command_t one{ };

			first.timer_started( 1003 );
			if( !( first.start_tick( ) == 1003 && rig.m_source[ 0 ]( rig.m_context[ 0 ], 1008, one ) &&
			       one.m_angles.m_y == 545.0f && second.start_tick( ) == 2000 ) )
				return false;

			// each tick, the run is where its timer counted as many ticks as
			// ours: a tick our timer missed holds the run back; a demo
			// without its timer keeps its start.
			first.timer_ticks( 1010, 7 );
			second.timer_ticks( 2010, 7 );
			if( !( first.start_tick( ) == 1003 && second.start_tick( ) == 2000 ) )
				return false;

			first.timer_ticks( 1010, -1 );
			if( !( first.start_tick( ) == 1003 ) )
				return false;

			first.timer_started( 1000 );

			return true;
		}

		// a player far off is moved alone; letting one go keeps the other's.
		bool moves_and_releases( replay_rig_t& rig, recorded_partner::Replay& first,
		                         recorded_partner::Replay& second ) {
			// // a player far from both runs.
			player_state_t strayed{ };
			strayed.m_known    = true;
			strayed.m_position = { 500.0f, 0.0f, 0.0f };
			if( !( first.follow( 1010, strayed ) == follow_t::none && rig.m_moved.size( ) == 1 &&
			       rig.m_moved[ 0 ] == 0 && second.follow( 2010, strayed ) == follow_t::none &&
			       rig.m_moved.size( ) == 2 && rig.m_moved[ 1 ] == 1 && first.jumps( ) == 1 && second.jumps( ) == 1 ) )
				return false;

			// // letting one go keeps the other.
			first.release( );
			if( !( !rig.m_source[ 0 ] && rig.m_source[ 1 ] && !first.started( ) && second.started( ) &&
			       first.ready( ) ) )
				return false;

			second.clear( );

			if( !( !rig.m_source[ 1 ] && !second.ready( ) && second.slot( ) == -1 ) )
				return false;

			return true;
		}

		// two replays drive two players at once, each from its own demo, clock and command source; moving or
		// letting go of one keeps the other's.
		bool test_replay_two_slots( ) {
			replay_rig_t           rig;
			const replay_sources_t sources = rig.sources( );

			// one demo, two runs, to its end: 60 ticks from the server's 540, 30
			// from 570.
			const std::string demo  = partner_demo( );
			const auto*       bytes = reinterpret_cast< const std::uint8_t* >( demo.data( ) );
			replay_demo_t     blue, orange;
			if( !( read_replay( bytes, demo.size( ), 0, 60 - demo_tail, blue ) &&
			       read_replay( bytes, demo.size( ), 1, 30 - demo_tail, orange ) && blue.m_run_start == 540 &&
			       orange.m_run_start == 570 && std::strcmp( blue.m_map, "mp_coop_doors" ) == 0 ) )
				return false;

			Replay first, second;
			first.set_sources( sources, "test" );
			second.set_sources( sources, "test" );
			blue.m_timer_start = blue.m_run_start;  // as if its timer was read
			first.use( blue, 0 );
			second.use( orange, 1 );
			if( !( first.start( 1000 ) && second.start( 2000 ) && rig.m_context[ 0 ] == &first &&
			       rig.m_context[ 1 ] == &second ) )
				return false;

			return drives_own_commands( rig ) && follows_timers( rig, first, second ) &&
			       moves_and_releases( rig, first, second );
		}

		// the run's own timer and crouch from its demo's packets.
		bool reads_runner_state( ) {
			// // packet states of a single-player and a coop run.
			const std::vector< demos::runner_state_t > single{ { 100, 4.0f / 60.0f, false, true },
			                                                   { 102, 6.0f / 60.0f, false, true },
			                                                   { 668, 572.0f / 60.0f, false, false } };
			const std::vector< demos::runner_state_t > coop{ { 112, 15.0f / 60.0f, false, true },
			                                                 { 300, 203.0f / 60.0f, false, true },
			                                                 { 322, 1.0f / 60.0f, true, true },
			                                                 { 323, -1.0f, true, false },
			                                                 { 1433, 1112.0f / 60.0f, false, false } };
			const float                                interval = 1.0f / 60.0f;

			// // the timer's first and last tick.
			if( !( demos::timer_start_tick( single, interval ) == 96 &&
			       demos::timer_start_tick( coop, interval ) == 321 && demos::timer_start_tick( { }, interval ) == -1 &&
			       demos::timer_start_tick( { { 10, -1.0f, false, false } }, interval ) == -1 &&
			       demos::timer_last_tick( coop ) == 1433 &&
			       demos::timer_last_tick( { { 10, 0.0f, false, false }, { 13, -1.0f, false, false } } ) == 10 &&
			       demos::timer_last_tick( { } ) == -1 ) )
				return false;

			// // the state at a tick, and the crouch window.
			if( !( demos::runner_at( coop, 111 ) == nullptr && demos::runner_at( coop, 322 )->m_ducked &&
			       demos::runner_at( coop, 400 )->m_tick == 323 && demos::runner_at( coop, 5000 )->m_tick == 1433 ) )
				return false;

			if( !( crouched_near( coop, 319 ) && crouched_near( coop, 900 ) && !crouched_near( coop, 318 ) &&
			       !crouched_near( coop, 1436 ) && !crouched_near( { }, 5 ) ) )
				return false;

			return true;
		}

		// the view: the packet's after the command, which has a portal's turn; between a guest's packets,
		// the command's own.
		bool reads_view( ) {
			// // commands turning 10 degrees a tick and one packet view.
			std::vector< demos::demo_usercmd_t > commands( 3 );

			for( std::int32_t index = 0; index < 3; ++index ) {
				commands[ static_cast< std::size_t >( index ) ].m_tick                 = 600 + index;
				commands[ static_cast< std::size_t >( index ) ].m_command.m_angles.m_y = 10.0f *
				                                                                         static_cast< float >( index );
			}

			std::vector< demos::demo_moment_t > moments( 1 );
			moments[ 0 ].m_tick   = 597;
			moments[ 0 ].m_angles = { -10.0f, 170.0f, 0.0f };
			vector_t view{ };

			// // the packet's view, else the command's.
			if( !( view_at( commands, moments, 4, 601, view ) && view.m_x == -10.0f && view.m_y == 170.0f ) )
				return false;

			if( !( view_at( commands, moments, 0, 602, view ) && view.m_y == 20.0f &&
			       view_at( commands, moments, 0, 900, view ) && view.m_y == 20.0f &&
			       !view_at( commands, moments, 0, 599, view ) ) )
				return false;

			// // how far two views are apart.
			if( !( view_apart( { 0.0f, 179.0f, 0.0f }, { 0.5f, -179.0f, 0.0f } ) == 2.0f &&
			       view_apart( { 3.0f, 10.0f, 0.0f }, { 0.0f, 10.0f, 0.0f } ) == 3.0f ) )
				return false;

			return true;
		}

		// the run's own timer and crouch from its demo's packets, and what its player saw at a tick.
		bool test_drive_run_state( ) {
			return reads_runner_state( ) && reads_view( );
		}

		// near its run it is placed; far off it is teleported; it is put beside the other player.
		bool places_near_and_far( recorded_partner::Replay& replay, replay_rig_t& rig ) {
			player_state_t player{ };
			player.m_known = true;

			player.m_position = { 9.5f, 0.0f, 0.0f };
			replay.follow( 1010, player );
			if( !( rig.m_placed.size( ) == 1 && rig.m_placed[ 0 ].m_x == 9.0f && rig.m_teleported.empty( ) ) )
				return false;

			// far off: a teleport, counted as a jump.
			player.m_position  = { 500.0f, 0.0f, 0.0f };
			const follow_t far = replay.follow( 1011, player );
			if( !( far == follow_t::none && rig.m_teleported.size( ) == 1 && rig.m_teleported[ 0 ].m_x == 9.0f &&
			       replay.jumps( ) == 1 ) )
				return false;

			// the other player where its run is: it is put beside them.
			player_state_t other{ };
			other.m_known    = true;
			other.m_position = { 10.0f, 4.0f, 0.0f };
			replay.watch( other );
			player.m_position = { 10.0f, 0.0f, 0.0f };
			replay.follow( 1012, player );
			if( !( rig.m_placed.size( ) == 2 && std::fabs( rig.m_placed[ 1 ].m_y + 28.05f ) < 0.001f &&
			       rig.m_placed[ 1 ].m_x == 9.0f ) )
				return false;

			replay.watch( player_state_t{ } );

			return true;
		}

		// our timer's start begins the timeline again; past the run's end it ends once.
		bool restarts_and_ends( recorded_partner::Replay& replay, replay_rig_t& rig ) {
			player_state_t player{ };
			player.m_known = true;

			replay.timer_started( 1005 );
			if( !( replay.start_tick( ) == 1005 && replay.player_tick( 1012 ) == 607 ) )
				return false;

			// past the run's last command it ends, once, and isn't placed.
			player.m_position = { 99.0f, 0.0f, 0.0f };
			if( !( replay.follow( 1105, player ) == follow_t::ended && rig.m_placed.size( ) == 2 ) )
				return false;

			if( !( replay.follow( 1106, player ) == follow_t::none && rig.m_placed.size( ) == 2 ) )
				return false;

			replay.release( );

			return true;
		}

		// a placement the game refuses stops it, and the problem is said once.
		bool stops_on_refusal( recorded_partner::Replay& replay, replay_rig_t& rig ) {
			player_state_t player{ };
			player.m_known = true;

			rig.m_refuse = true;
			replay.start( 2000 );
			player.m_position = { 10.0f, 0.0f, 0.0f };

			if( !( replay.follow( 2010, player ) == follow_t::failed && !replay.started( ) &&
			       rig.m_problems.size( ) == 1 && replay.follow( 2011, player ) == follow_t::none ) )
				return false;

			return true;
		}

		// placed playback: the partner is put where its run is each tick and clear of the other player; our
		// timer restarts the timeline, and a refused placement stops it, said once.
		bool test_partner_placed( ) {
			replay_demo_t    demo = straight_run( );
			replay_rig_t     rig;
			replay_sources_t sources = rig.sources( );
			sources.m_problem        = replay_rig_t::on_problem;

			Replay           unplaced;
			replay_sources_t without = sources;
			without.m_place          = nullptr;
			unplaced.set_sources( without, "test" );
			unplaced.set_exact( true );
			replay_demo_t copy = demo;
			unplaced.use( copy, 0 );
			if( !( !unplaced.start( 1000 ) && !unplaced.started( ) ) )
				return false;

			// Exact: a body (Adaptive) stops at the other player instead.
			Replay replay;
			replay.set_sources( sources, "test" );
			replay.set_exact( true );
			replay.use( demo, 0 );
			player_command_t command{ };
			if( !( replay.start( 1000 ) && rig.m_source[ 0 ] &&
			       rig.m_source[ 0 ]( rig.m_context[ 0 ], 1009, command ) ) )
				return false;

			return places_near_and_far( replay, rig ) && restarts_and_ends( replay, rig ) &&
			       stops_on_refusal( replay, rig );
		}

		// it is placed where the player's newest command left the run, and each frame the view is where
		// the client draws.
		bool places_and_draws( recorded_partner::Replay& replay, replay_rig_t& rig ) {
			player_command_t command{ };

			player_state_t player{ };
			player.m_known    = true;
			player.m_position = { 9.0f, 0.0f, -4.0f };
			replay.follow( 1010, player );
			player.m_position = { 11.0f, 0.0f, -2.0f };
			if( !( rig.m_source[ 0 ]( rig.m_context[ 0 ], 1011, command ) ) )
				return false;

			replay.follow( 1012, player );
			if( !( rig.m_placed.size( ) == 2 && std::fabs( rig.m_placed[ 0 ].m_x - 9.0f ) < 1e-4f &&
			       rig.m_placed[ 0 ].m_z == 0.0f && std::fabs( rig.m_placed[ 1 ].m_x - 11.0f ) < 1e-4f &&
			       replay.player_tick( 1012 ) == 611 ) )
				return false;

			// each frame the view where the client draws: a step behind the
			// player's newest command, plus the time since it came.
			const double first = replay.view( 1012, 0.5f / 60.0f );
			rig.m_source[ 0 ]( rig.m_context[ 0 ], 1013, command );
			const double second = replay.view( 1014, 0.5f / 60.0f );
			if( !( std::fabs( first - 610.5 ) < 1e-4 && std::fabs( second - 611.5 ) < 1e-4 &&
			       rig.m_views.size( ) == 2 && std::fabs( rig.m_views[ 0 ].m_y - 10.5f ) < 1e-3f &&
			       std::fabs( rig.m_views[ 1 ].m_y - 11.5f ) < 1e-3f ) )
				return false;

			return true;
		}

		// the drawn eye bobs once where the run went level; a step across a portal isn't counted.
		bool measures_motion( ) {
			std::vector< frame_sample_t > frames;

			for( int index = 0; index < 5; ++index ) {
				const float    x = static_cast< float >( index );
				frame_sample_t frame{
				    0.017f * x,        0,   0,     0.0,       { x, 0.0f, index == 1 ? 67.0f : 64.0f }, { }, { },
				    { x, 0.0f, 0.0f }, { }, false, index == 4 };
				frames.push_back( frame );
			}

			const motion_t motion = compare_motion( frames.data( ), frames.size( ) );

			if( !( motion.m_steps == 3 && motion.m_up_most == 3.0f &&
			       std::fabs( motion.m_up - std::sqrt( 6.0f ) ) < 1e-4f && motion.m_across == 0.0f &&
			       motion.m_turn == 0.0f && motion.m_hitches == 2 ) )
				return false;

			return true;
		}

		// what keeps a driven view steady: it is placed against the newest command, the view goes between the
		// run's ticks, and the drawn motion is measured against the run's.
		bool test_drive_motion( ) {
			// // between two ticks, and the tick the client draws.
			const vector_t half = view_between( { 0.0f, 170.0f, 0.0f }, { 10.0f, -170.0f, 0.0f }, 0.5f );
			if( !( half.m_x == 5.0f && half.m_y == 180.0f ) )
				return false;

			if( !( drawn_tick( 100, 2, 0.0f ) == 98.0 &&
			       std::fabs( drawn_tick( 100, 2, 0.5f / 60.0f ) - 98.5 ) < 1e-4 &&
			       drawn_tick( 100, 2, 1.0f ) == 100.0 ) )
				return false;

			// // a straight run, between its ticks.
			replay_demo_t demo = straight_run( );
			vector_t      view{ };
			path_t        path{ };
			if( !( view_at( demo.m_commands, demo.m_moments, 0, 610.25, view ) && view.m_y == 10.25f &&
			       path_at( demo.m_moments, 610.25, path ) && path.m_position.m_x == 10.25f ) )
				return false;

			// // started on a replay.
			replay_rig_t     rig;
			replay_sources_t sources = rig.sources( );
			sources.m_set_view       = replay_rig_t::set_view;

			Replay replay;
			replay.set_sources( sources, "test" );
			replay.use( demo, 0 );
			player_command_t command{ };
			if( !( replay.start( 1000 ) && rig.m_source[ 0 ] &&
			       rig.m_source[ 0 ]( rig.m_context[ 0 ], 1009, command ) ) )
				return false;

			return places_and_draws( replay, rig ) && measures_motion( );
		}

		// the run's yaw at a tick, -1 before it starts.
		float yaw_at( const recorded_partner::replay_demo_t& demo, double tick ) {
			vector_t view{ };

			return recorded_partner::view_at( demo.m_commands, demo.m_moments, 0, tick, view ) ? view.m_y : -1.0f;
		}

		// packets two ticks apart to 610, through a portal at 606, then one at 620; a command holds its packet's view.
		recorded_partner::replay_demo_t stepped_run( ) {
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

			return demo;
		}

		// a drawn view standing still while the run turns on is a hold; standing still at the end, or
		// while the run's view does too, isn't.
		bool counts_holds( ) {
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

			if( !( motion.m_holds == 1 && std::fabs( motion.m_held - 0.03f ) < 1e-4f &&
			       compare_motion( punched.data( ), punched.size( ) ).m_holds == 0 ) )
				return false;

			return true;
		}

		// packets two ticks apart with the older view held between them: the drawn view goes evenly from one
		// to the next, and a view standing still in a turn counts.
		bool test_drive_view_steps( ) {
			const replay_demo_t demo = stepped_run( );

			if( !( yaw_at( demo, 600.5 ) == 0.5f && yaw_at( demo, 601.0 ) == 1.0f && yaw_at( demo, 601.5 ) == 1.5f &&
			       yaw_at( demo, 602.0 ) == 2.0f ) )
				return false;

			if( !( yaw_at( demo, 604.0 ) == 4.0f && yaw_at( demo, 605.0 ) == 90.0f && yaw_at( demo, 606.0 ) == 90.0f &&
			       yaw_at( demo, 607.0 ) == 91.0f ) )
				return false;

			if( !( yaw_at( demo, 615.5 ) == 15.0f && yaw_at( demo, 616.5 ) == 16.0f ) )
				return false;

			if( !( yaw_at( demo, 599.0 ) == -1.0f ) )
				return false;

			return counts_holds( );
		}

		// a view checked against the run's shows how far apart in ticks and degrees they are.
		bool test_partner_view_check( ) {
			// // a run turning a degree a tick.
			replay_demo_t demo{ };

			for( std::int32_t tick = 600; tick < 700; ++tick ) {
				demos::usercmd_t command{ };
				command.m_angles = { 0.0f, static_cast< float >( tick - 600 ), 0.0f };
				demo.m_commands.push_back( { tick, 0, command } );
				demo.m_moments.push_back( { tick, { }, { }, command.m_angles, 0, 0, tick } );
			}

			demo.m_lag = 0;

			// // one view ahead of it and one standing still.
			view_check_t ahead{ }, still{ };

			for( std::int32_t tick = 610; tick < 690; ++tick ) {
				check_view( ahead, demo, { 1.0f, static_cast< float >( tick + 2 - 600 ), 0.0f },
				            static_cast< double >( tick ) );
				check_view( still, demo, { 0.0f, 0.0f, 0.0f }, static_cast< double >( tick ) );
			}

			// // how far apart each came out.
			const double samples = static_cast< double >( ahead.m_samples );
			if( !( ahead.m_samples == 80 && std::fabs( ahead.m_pitch / samples - 1.0 ) < 1e-6 &&
			       std::fabs( ahead.m_yaw / samples - 2.0 ) < 1e-6 &&
			       ahead.m_apart[ view_check_lags + 2 ] / samples == 1.0 && ahead.m_most == 2.0f ) )
				return false;

			if( !( still.m_samples == 80 && still.m_most == 89.0f && still.m_apart[ view_check_lags ] / 80.0 == 49.5 ) )
				return false;

			return true;
		}

		player_state_t nobody( void*, std::int32_t ) {
			return player_state_t{ };
		}

		std::int32_t partner_slot( void* context ) {
			return static_cast< partner_rig_t* >( context )->m_partner_slot;
		}

		// the drive starts on its map's level start, never on the recorded partner's player; off gives
		// the controls back.
		bool drives_on_level_start( Events& events, recorded_partner::TestDrive& drive, partner_rig_t& rig ) {
			// // another map's level start does nothing.
			game_state_t state{ };
			events.dispatch( frame_event_t{ 1, 0.016f, &state } );
			events.dispatch( level_start_event_t{ "mp_coop_laser_2", 500 } );
			if( !( drive.replay( 0 ).ready( ) && !drive.replay( 0 ).started( ) && rig.m_player < 0 ) )
				return false;

			// // its own starts the drive.
			events.dispatch( level_start_event_t{ "mp_coop_doors", 1000 } );
			player_command_t command{ };
			if( !( drive.replay( 0 ).started( ) && rig.m_player == 0 &&
			       rig.m_source( rig.m_source_context, 1005, command ) && command.m_angles.m_y == 545.0f ) )
				return false;

			// // never on the partner's player; off lets go.
			rig.m_partner_slot = 0;
			events.dispatch( level_start_event_t{ "mp_coop_doors", 2000 } );
			if( !( !drive.replay( 0 ).started( ) && rig.m_source == nullptr ) )
				return false;

			rig.m_partner_slot = 1;
			events.dispatch( level_start_event_t{ "mp_coop_doors", 3000 } );
			drive.stop( );
			if( !( rig.m_source == nullptr && !drive.replay( 0 ).ready( ) && same_run( 600, 640 ) &&
			       !same_run( 600, 700 ) ) )
				return false;

			return true;
		}

		// the test drive: a wrong player or file is refused, a demo starts on its map's level start and never
		// on the recorded partner's player, and off gives the controls back.
		bool test_test_drive( ) {
			// // an installed drive with a demo to read.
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
			sources.m_player       = nobody;
			sources.m_partner_slot = partner_slot;

			TestDrive drive;

			if( !drive.install( sources ) )
				return false;

			// // a wrong player or file, then a good one.
			if( !( !drive.drive( 2, rig.m_path, 0 ) && !drive.drive( 0, folder.file( "none.dem" ), 0 ) ) )
				return false;

			if( !( drive.drive( 0, rig.m_path, 60 - recorded_partner::demo_tail ) ) )
				return false;

			for( int wait = 0; wait < 200 && !drive.replay( 0 ).done( ); ++wait )
				std::this_thread::sleep_for( std::chrono::milliseconds( 10 ) );

			if( !drives_on_level_start( events, drive, rig ) )
				return false;

			drive.remove( );

			return true;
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
