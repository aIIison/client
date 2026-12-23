#include "config.h"
#include "config_file.h"
#include "events.h"
#include "practice/practice.h"
#include "practice/practice_logic.h"
#include "practice_support.h"
#include "recorded_partner/recorded_partner.h"
#include "recorded_partner/test_drive.h"
#include "recorded_partner/view_check.h"
#include "settings/settings_layout.h"
#include "settings/settings_model.h"
#include "test_support.h"
#include "tests.h"
#include "text.h"

#include <cmath>
#include <cstring>
#include <string>
#include <vector>

namespace p2sr::tests {
	namespace {
		using namespace practice;
		using namespace recorded_partner;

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

		// the game's own noclip: the row shows it, and leaving practice ends it.
		bool test_practice_game_noclip( ) {
			fake_engine_t engine;
			Events        events;
			Config        config;
			copy_text( engine.m_state.m_map, sizeof( engine.m_state.m_map ), "sp_a1_intro3" );
			engine.m_mode = run_mode_t::practice;

			practice_sources_t sources = fake_sources( engine, events, config );
			sources.m_noclips          = &fake_engine_t::noclips;

			Practice practice;
			if( !practice.install( sources ) || practice.noclipping( ) )
				return false;

			// the player's bind runs the game's command, which the tools don't hear of.
			engine.m_noclips = true;
			if( !practice.noclipping( ) )
				return false;

			events.dispatch( mode_changed_event_t{ run_mode_t::run, run_mode_t::practice } );
			const bool ended = engine.m_commands == std::vector< std::string >{ "noclip 0" };

			practice.remove( );
			return ended;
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

		// a slot in the command goes before the one in Settings.
		bool uses_given_slot( Practice& practice, fake_engine_t& engine ) {
			practice.action( "save_bookmark", "7" );
			practice.action( "load_bookmark", "7" );
			if( engine.m_toasts.back( ) != "bookmark 7 loaded" )
				return false;

			practice.action( "load_bookmark", "10" );
			return engine.m_toasts.back( ) == "the slot is a number from 1 to 9";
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

		// every tool by its action, as its key runs it, with the player told in a toast.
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

			if( !( uses_picked_slot( practice, engine, config ) && uses_given_slot( practice, engine ) &&
			       toggles_tools( practice, engine ) && loops_bookmarks( practice, engine, config ) &&
			       refuses_keys( practice, engine ) ) )
				return false;

			practice.remove( );
			return true;
		}

		constexpr test_t tests[]{
		    { "practice bookmarks", test_bookmarks },
		    { "practice segment loop", test_segment_loop },
		    { "practice restore", test_restore },
		    { "practice tools bookmarks", test_practice_bookmarks },
		    { "practice guest bookmarks", test_practice_guest_bookmarks },
		    { "practice mode cheats", test_practice_mode_cheats },
		    { "practice tools cheats", test_practice_cheats },
		    { "practice tool rows", test_practice_tool_rows },
		    { "practice game noclip", test_practice_game_noclip },
		    { "practice guest noclip", test_practice_guest_noclip },
		    { "practice host holds cheats", test_practice_host_holds_cheats },
		    { "practice keys", test_practice_keys },
		};
	}

	// practice tests go here, in this file only.
	test_table_t practice_tests( ) noexcept {
		return make_table( tests );
	}
}
