#include "config.h"
#include "coop/coop_link.h"
#include "coop_test_support.h"
#include "fullgame/fullgame.h"
#include "practice/practice.h"
#include "practice/practice_logic.h"
#include "practice/practice_rows.h"
#include "practice_support.h"
#include "run/timer.h"
#include "server/entities.h"
#include "settings/settings_layout.h"
#include "settings/settings_model.h"
#include "tests.h"
#include "text.h"

#include <cstring>
#include <string>
#include <vector>

namespace p2sr::tests {
	namespace {
		using namespace practice;

		using commands_t = std::vector< std::string >;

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
			practice_rig_t rig;
			if( !rig.start( "sp_a1_intro3" ) )
				return false;

			rig.m_state.m_player = player_at( 5, 6, 7 );

			// run mode: neither save nor load moves the player.
			rig.bookmark( "save", "2" );
			rig.bookmark( "load", "2" );
			if( rig.moved_to( ) != 0 )
				return false;

			// practice mode: the load goes back to the saved spot.
			rig.set_mode( run_mode_t::practice );
			rig.bookmark( "save", "2" );
			rig.m_state.m_player = player_at( 50, 60, 70 );
			rig.bookmark( "load", "2" );
			if( rig.moved_to( ) != 5 || !rig.said( "bookmark 2 loaded" ) )
				return false;

			// refused for a coop guest without a host, and with the row off.
			rig.m_state.m_coop_role = coop_role_t::guest;
			rig.bookmark( "load", "2" );
			if( rig.moved_to( ) != 0 || !rig.said( "coop guest" ) )
				return false;

			rig.m_state.m_coop_role = coop_role_t::none;
			rig.m_client.client( ).set_feature( Teleports::which( ), 0 );
			rig.bookmark( "load", "2" );

			return rig.moved_to( ) == 0 && rig.said( "Can't use bookmarks. The tool is switched off" );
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

		void bind_serial( void* context, std::int32_t ) {
			act( context, "slot_serial" );
		}

		// noclip: the row runs the bind's commands and shows it on; the bind switches it off and
		// the row follows.
		bool shows_noclip( practice_rig_t& rig, settings::SettingsModel& model ) {
			const Config&      config     = rig.m_client.config( );
			const setting_id_t noclip_row = config.find( practice::noclip_row_setting );

			// off at first.
			const settings::row_t* row = tool_row( model, practice::noclip_row_setting, config );
			if( !( row && row->m_tool && !row->m_on && row->m_actions == 0 ) )
				return false;

			// the row switches it on.
			if( !model.toggle( noclip_row ) || rig.new_commands( ) != commands_t{ "noclip 1" } ||
			    !rig.m_practice.noclipping( ) )
				return false;

			row = tool_row( model, practice::noclip_row_setting, config );
			if( !( row && row->m_on && !row->m_changed && !model.tools_changed( ) ) )
				return false;

			// the bind switches it off.
			if( !rig.m_practice.action( "noclip" ) || rig.m_practice.noclipping( ) || !model.tools_changed( ) )
				return false;

			model.rebuild( );
			row = tool_row( model, practice::noclip_row_setting, config );

			return row && !row->m_on && config.saved( noclip_row ) == 0.0;
		}

		// timescale: the row switches to the practice timescale and back, and shows the game's
		// speed whoever set it.
		bool shows_timescale( practice_rig_t& rig, settings::SettingsModel& model ) {
			const Config&      config        = rig.m_client.config( );
			const setting_id_t timescale_row = config.find( practice::timescale_row_setting );
			std::string&       speed         = rig.m_game.m_variables[ "host_timescale" ];

			// the row switches to the practice speed.
			rig.new_commands( );
			if( !model.toggle( timescale_row ) || rig.new_commands( ) != commands_t{ "host_timescale 0.500" } )
				return false;

			speed = "0.5";
			if( !model.tools_changed( ) )
				return false;

			model.rebuild( );
			const settings::row_t* row = tool_row( model, practice::timescale_row_setting, config );
			if( !( row && row->m_on && model.on( timescale_row ) ) )
				return false;

			// the bind switches back.
			if( !rig.m_practice.action( "timescale" ) || rig.new_commands( ) != commands_t{ "host_timescale 1.000" } )
				return false;

			speed = "1";
			return model.tools_changed( );
		}

		// bookmarks: Save and Load beside the slot row, as the binds; the row's value still steps.
		bool saves_bookmarks( practice_rig_t& rig, settings::SettingsModel& model ) {
			const Config&      config   = rig.m_client.config( );
			const setting_id_t slot_row = config.find( practice::bookmark_slot_setting );

			const settings::row_t* row = tool_row( model, practice::bookmark_slot_setting, config );
			if( !( row && row->m_actions == 2 &&
			       std::strcmp( row->m_action_icon0, "/p2sr/theme/icons/save.tga" ) == 0 &&
			       std::strcmp( row->m_action_tip1, "Load bookmark" ) == 0 ) )
				return false;

			if( !model.act( slot_row, 0 ) )
				return false;

			rig.m_state.m_player = player_at( 50, 60, 70 );
			if( !model.act( slot_row, 1 ) || rig.moved_to( ) != 5 )
				return false;

			// a slot row's own value still steps, and it keeps its Reset.
			return model.step( slot_row, 1.0 ) && config.integer( slot_row ) == 2 &&
			       model.changed_from_default( slot_row ) && !model.act( slot_row, 2 );
		}

		// savestates save and load the slot, EHM sets the serial.
		bool works_other_rows( practice_rig_t& rig, settings::SettingsModel& model ) {
			const Config& config = rig.m_client.config( );

			if( !model.act( config.find( practice::savestate_slot_setting ), 0 ) )
				return false;

			const auto& asked = rig.m_game.m_savestate;
			if( !asked || asked->m_op != savestate_op_t::save || asked->m_slot != 0 )
				return false;

			// custom EHM: Set beside the serial, the bind's command.
			const setting_id_t serial_row = config.find( practice::ehm_serial_setting );

			return model.act( serial_row, 0 ) && rig.new_commands( ) == commands_t{ "p2sr_slot_serial 0 16384" } &&
			       !model.act( serial_row, 1 );
		}

		// Run mode refuses the rows as it does the binds.
		bool refuses_in_run_mode( practice_rig_t& rig, settings::SettingsModel& model ) {
			const Config& config = rig.m_client.config( );

			rig.set_mode( run_mode_t::run );
			rig.new_commands( );
			rig.moved_to( );

			// every one of them.
			model.toggle( config.find( practice::noclip_row_setting ) );
			model.toggle( config.find( practice::timescale_row_setting ) );
			model.act( config.find( practice::bookmark_slot_setting ), 1 );
			model.act( config.find( practice::savestate_slot_setting ), 0 );
			model.act( config.find( practice::ehm_serial_setting ), 0 );

			return rig.new_commands( ).empty( ) && !rig.m_practice.noclipping( ) && rig.moved_to( ) == 0 &&
			       rig.asked_savestate( ) == "";
		}

		// the Session settings rows of the tools do what the binds do, through the same Practice actions,
		// and show what a bind did.
		bool test_practice_tool_rows( ) {
			practice_rig_t rig;
			if( !rig.start( "sp_a1_intro3" ) )
				return false;

			rig.m_state.m_player = player_at( 5, 6, 7 );

			// a game with instant savestates and custom EHM, in Practice mode.
			rig.set_savestates( true );

			const feature_t custom_ehm                                                      = row_named( "custom_ehm" );
			rig.m_client.client( ).available( )[ static_cast< std::size_t >( custom_ehm ) ] = true;
			rig.m_client.client( ).set_feature( custom_ehm, 1 );

			rig.set_cheats( true );
			rig.set_mode( run_mode_t::practice );

			// the rows as the client hands them to Settings.
			settings::SettingsModel model( rig.m_client.config( ), true );
			settings::row_tool_t    noclip{ practice::noclip_row_setting };
			noclip.m_state = row_noclip;
			noclip.m_act   = bind_noclip;

			settings::row_tool_t timescale{ practice::timescale_row_setting };
			timescale.m_state = row_timescale;
			timescale.m_act   = bind_timescale;

			settings::row_tool_t bookmarks{
			    practice::bookmark_slot_setting, nullptr, nullptr, nullptr, { "save", "export" }, { "Save bookmark", "Load bookmark" } };
			bookmarks.m_act = bind_bookmarks;

			settings::row_tool_t savestates{
			    practice::savestate_slot_setting, nullptr, nullptr, nullptr, { "save", "export" }, { "Save savestate", "Load savestate" } };
			savestates.m_act = bind_savestates;

			settings::row_tool_t serial{ practice::ehm_serial_setting, nullptr, nullptr, nullptr, { "check" }, { "Set slot serial" } };
			serial.m_act = bind_serial;

			for( settings::row_tool_t* tool : { &noclip, &timescale, &bookmarks, &savestates, &serial } ) {
				tool->m_context = &rig.m_practice;
				if( !model.set_row_tool( *tool ) )
					return false;
			}

			// each row, then run mode.
			return shows_noclip( rig, model ) && shows_timescale( rig, model ) && saves_bookmarks( rig, model ) &&
			       works_other_rows( rig, model ) && refuses_in_run_mode( rig, model );
		}

		// where the guest last asked its host to take it.
		vector_t asked_spot( const practice_rig_t& rig ) {
			const std::vector< std::string > words     = split_words( rig.m_game.m_coop_lines.back( ) );
			const std::vector< const char* > arguments = as_arguments( words );

			char                     id[ 32 ];
			coop::teleport_request_t request{ };
			coop::parse_teleport_request( static_cast< std::int32_t >( arguments.size( ) ) - 1, arguments.data( ) + 1, id,
			                              sizeof( id ), request );

			return request.m_position;
		}

		// a host that can't take them: unavailable, with its reason.
		bool refuses_without_host( practice_rig_t& rig ) {
			rig.m_game.m_partner = coop_partner_t::stock;
			rig.bookmark( "save", "1" );

			return rig.said( "unavailable on a coop guest: your host doesn't run P2SR" ) &&
			       rig.m_game.m_coop_lines.empty( );
		}

		// a P2SR host: the guest saves here, its load goes to the host and the answer is shown once.
		bool loads_through_host( practice_rig_t& rig ) {
			const std::vector< std::string >& asks = rig.m_game.m_coop_lines;

			rig.m_game.m_partner          = coop_partner_t::p2sr;
			rig.m_game.m_partner_protocol = coop_protocol;

			rig.bookmark( "save", "1" );
			rig.m_state.m_player = player_at( 50, 60, 70 );
			rig.bookmark( "load", "1" );
			if( !rig.said( "bookmark 1 saved" ) || asks.size( ) != 1 || asked_spot( rig ).m_x != 5 || rig.moved_to( ) != 0 )
				return false;

			// the answer is shown once.
			rig.m_practice.host_answered( coop_teleport_answer_t::done );
			rig.m_practice.host_answered( coop_teleport_answer_t::done );
			if( rig.m_client.toasts( ) != "bookmark 1 loaded\n" )
				return false;

			rig.bookmark( "load", "1" );
			rig.m_practice.host_answered( coop_teleport_answer_t::refused );
			if( rig.m_client.toasts( ).find( "refuses guest bookmarks" ) == std::string::npos )
				return false;

			// run mode on the guest: nothing is sent.
			rig.set_mode( run_mode_t::run );
			rig.bookmark( "load", "1" );

			return asks.size( ) == 2;
		}

		// the host moves the guest only in Practice mode, with its bookmarks and the row on, in a map.
		bool host_checks_loads( practice_rig_t& rig ) {
			const auto answers = [ & ]( coop_teleport_answer_t answer ) {
				return rig.m_practice.guest_load( { 1.0f, 2.0f, 3.0f }, { }, { } ) == answer;
			};

			// run mode refuses, practice mode moves the guest.
			rig.m_state.m_coop_role = coop_role_t::host;
			if( !answers( coop_teleport_answer_t::run_mode ) )
				return false;

			rig.set_mode( run_mode_t::practice );
			if( !answers( coop_teleport_answer_t::done ) || rig.moved_to( 1 ) != 1 )
				return false;

			// then the row off, a load running and the feature off.
			Config&            config = rig.m_client.config( );
			const setting_id_t row    = config.find( guest_bookmarks_setting );
			if( !config.set_toggle( row, false ) || !answers( coop_teleport_answer_t::refused ) )
				return false;

			config.set_toggle( row, true );
			rig.m_state.m_loading = true;
			if( !answers( coop_teleport_answer_t::busy ) )
				return false;

			rig.m_state.m_loading = false;
			rig.m_client.client( ).set_feature( Teleports::which( ), 0 );
			if( !answers( coop_teleport_answer_t::off ) || rig.moved_to( 1 ) != 0 )
				return false;

			rig.m_client.client( ).set_feature( Teleports::which( ), 1 );
			return answers( coop_teleport_answer_t::done ) && rig.moved_to( 1 ) == 1;
		}

		// a coop guest's bookmarks go through its P2SR host: the guest keeps its own spots and sends a load,
		// and the host moves its player only when it may.
		bool test_practice_guest_bookmarks( ) {
			practice_rig_t rig;
			if( !rig.start( "mp_coop_doors" ) || !rig.m_client.start< timer::Timer, coop::Link >( ) )
				return false;

			rig.m_state.m_coop_role = coop_role_t::guest;
			rig.m_state.m_player    = player_at( 5, 6, 7 );
			rig.set_mode( run_mode_t::practice );

			// the guest's side, then the host's.
			return refuses_without_host( rig ) && loads_through_host( rig ) && host_checks_loads( rig );
		}

		// entering practice mode puts sv_cheats on by itself; run mode puts
		// the value from before back.
		bool test_practice_mode_cheats( ) {
			practice_rig_t rig;
			if( !rig.start( "sp_a1_intro3" ) )
				return false;

			rig.set_mode( run_mode_t::practice );
			if( rig.new_commands( ) != commands_t{ "sv_cheats 1" } )
				return false;

			rig.set_mode( run_mode_t::run );
			if( rig.new_commands( ) != commands_t{ "host_timescale 1.000", "sv_cheats 0" } )
				return false;

			// cheats that were on before stay on.
			rig.set_cheats( true );
			rig.set_mode( run_mode_t::practice );
			rig.set_mode( run_mode_t::run );
			if( rig.new_commands( ) != commands_t{ "host_timescale 1.000", "sv_cheats 1" } )
				return false;

			// a coop guest can't change the host's game, and the status says so.
			rig.set_cheats( false );
			rig.m_state.m_coop_role = coop_role_t::guest;
			rig.set_mode( run_mode_t::practice );

			return rig.new_commands( ).empty( ) && rig.m_practice.cheats_problem( );
		}

		// Solo Co-op runs with cheats, so leaving practice leaves them on.
		bool test_practice_solo_coop_cheats( ) {
			practice_rig_t rig;
			if( !rig.start( "mp_coop_doors" ) || !rig.m_client.start< timer::Timer, fullgame::Timer >( ) )
				return false;

			Config& config = rig.m_client.config( );
			config.set_text( config.find( fullgame::category_setting ), "solo" );

			rig.m_game.m_partner = coop_partner_t::splitscreen;
			rig.set_mode( run_mode_t::practice );
			rig.set_mode( run_mode_t::run );

			return !rig.m_practice.cheats_problem( ) &&
			       rig.new_commands( ) == commands_t{ "sv_cheats 1", "host_timescale 1.000" };
		}

		// noclip and timescale turn sv_cheats on only in practice mode, and
		// switching to run mode puts everything back as it was.
		bool test_practice_cheats( ) {
			practice_rig_t rig;
			if( !rig.start( "sp_a1_intro3" ) )
				return false;

			rig.noclip( );
			rig.timescale( "0.5" );
			if( !rig.new_commands( ).empty( ) )
				return false;

			rig.set_mode( run_mode_t::practice );
			rig.new_commands( );

			rig.noclip( );
			rig.set_cheats( true );  // the game has it on now
			rig.timescale( "0.5" );
			if( rig.new_commands( ) != commands_t{ "sv_cheats 1", "noclip 1", "host_timescale 0.500" } )
				return false;

			rig.set_mode( run_mode_t::run );
			if( rig.new_commands( ) != commands_t{ "noclip 0", "host_timescale 1.000", "sv_cheats 0" } )
				return false;

			// nothing left to put back the second time.
			rig.m_client.events( ).dispatch( mode_changed_event_t{ run_mode_t::run, run_mode_t::practice } );
			return rig.new_commands( ).empty( );
		}

		// the game's own noclip: the row shows it, and leaving practice ends it.
		bool test_practice_game_noclip( ) {
			practice_rig_t rig;
			if( !rig.start( "sp_a1_intro3" ) )
				return false;

			std::int64_t& move_type = rig.m_game.m_fields[ { 1, "m_MoveType" } ];
			rig.set_mode( run_mode_t::practice );
			if( rig.m_practice.noclipping( ) )
				return false;

			// the player's bind runs the game's command, which the tools don't hear of.
			move_type = sdk::MOVETYPE_NOCLIP;
			if( !rig.m_practice.noclipping( ) )
				return false;

			rig.new_commands( );
			rig.set_mode( run_mode_t::run );

			return rig.new_commands( ) == commands_t{ "noclip 0", "host_timescale 1.000", "sv_cheats 0" };
		}

		// a coop guest's noclip goes to the host's server while the host has sv_cheats on; the guest never
		// sets sv_cheats and timescale stays the host's.
		bool test_practice_guest_noclip( ) {
			practice_rig_t rig;
			if( !rig.start( "mp_coop_doors" ) )
				return false;

			rig.m_state.m_coop_role = coop_role_t::guest;
			rig.set_mode( run_mode_t::practice );

			rig.noclip( );
			if( !rig.new_commands( ).empty( ) || !rig.said( "host's game" ) )
				return false;

			rig.set_cheats( true );  // the host's practice mode turned it on
			rig.noclip( );
			rig.timescale( "0.5" );
			if( rig.new_commands( ) != commands_t{ "noclip 1" } || !rig.said( "coop guest" ) )
				return false;

			// back to run mode, as the host's line says: noclip goes off, and
			// sv_cheats is left to the host.
			rig.set_mode( run_mode_t::run );
			return rig.new_commands( ) == commands_t{ "noclip 0" };
		}

		// a coop host whose guest follows its mode holds sv_cheats on for a moment after leaving practice,
		// so the guest's noclip 0 still arrives; going back to practice lets it go.
		bool test_practice_host_holds_cheats( ) {
			practice_rig_t rig;
			if( !rig.start( "mp_coop_doors" ) || !rig.m_client.start< timer::Timer, coop::Link >( ) )
				return false;

			rig.m_state.m_coop_role       = coop_role_t::host;
			rig.m_game.m_partner          = coop_partner_t::p2sr;
			rig.m_game.m_partner_protocol = coop_protocol;

			const auto wait = [ & ]( float seconds ) {
				rig.m_client.events( ).dispatch( frame_event_t{ 1, seconds, &rig.m_state } );
			};

			rig.set_mode( run_mode_t::practice );
			rig.new_commands( );
			rig.set_mode( run_mode_t::run );
			if( rig.new_commands( ) != commands_t{ "host_timescale 1.000" } )
				return false;

			wait( 1.0f );
			if( !rig.new_commands( ).empty( ) )
				return false;

			wait( 1.5f );
			wait( 1.0f );
			if( rig.new_commands( ) != commands_t{ "sv_cheats 0" } )
				return false;

			// practice again while it is held: it goes out first, and the next
			// run mode puts that value back.
			rig.set_mode( run_mode_t::practice );
			rig.set_mode( run_mode_t::run );
			rig.set_mode( run_mode_t::practice );
			if( rig.new_commands( ) != commands_t{ "sv_cheats 1", "host_timescale 1.000", "sv_cheats 0", "sv_cheats 1" } )
				return false;

			// removing the tools lets a held one go too.
			rig.set_mode( run_mode_t::run );
			rig.m_client.stop( );

			return rig.new_commands( ) == commands_t{ "host_timescale 1.000", "sv_cheats 0" };
		}

		// the slot setting picks the bookmark the keys use.
		bool uses_picked_slot( practice_rig_t& rig ) {
			Config& config = rig.m_client.config( );
			if( !config.set_integer( config.find( bookmark_slot_setting ), 3 ) )
				return false;

			rig.m_state.m_player = player_at( 5, 6, 7 );
			rig.m_practice.action( "save_bookmark" );
			rig.m_state.m_player = player_at( 50, 0, 0 );
			rig.m_practice.action( "load_bookmark" );

			return rig.moved_to( ) == 5 && ends_with( rig.m_client.toasts( ), "bookmark 3 loaded\n" );
		}

		// a slot in the command goes before the one in Settings.
		bool uses_given_slot( practice_rig_t& rig ) {
			rig.m_practice.action( "save_bookmark", "7" );
			rig.m_practice.action( "load_bookmark", "7" );
			if( !ends_with( rig.m_client.toasts( ), "bookmark 7 loaded\n" ) )
				return false;

			rig.m_practice.action( "load_bookmark", "10" );
			return ends_with( rig.m_client.toasts( ), "the slot is a number from 1 to 9\n" );
		}

		// noclip; then the timescale key switches to the practice speed and back.
		bool toggles_tools( practice_rig_t& rig ) {
			rig.new_commands( );
			rig.m_practice.action( "noclip" );
			rig.set_cheats( true );
			rig.m_practice.action( "timescale" );
			rig.m_game.m_variables[ "host_timescale" ] = "0.5";
			rig.m_practice.action( "timescale" );

			return rig.new_commands( ) ==
			       commands_t{ "sv_cheats 1", "noclip 1", "host_timescale 0.500", "host_timescale 1.000" };
		}

		// run mode: the keys refuse, as the commands do.
		bool refuses_keys( practice_rig_t& rig ) {
			rig.set_mode( run_mode_t::run );
			rig.moved_to( );
			rig.m_practice.action( "load_bookmark" );

			return rig.moved_to( ) == 0;
		}

		// every tool by its action, as its key runs it, with the player told in a toast.
		bool test_practice_keys( ) {
			practice_rig_t rig;
			if( !rig.start( "sp_a1_intro3" ) || rig.m_practice.action( "fly" ) || rig.m_practice.action( nullptr ) )
				return false;

			rig.set_mode( run_mode_t::practice );
			return uses_picked_slot( rig ) && uses_given_slot( rig ) && toggles_tools( rig ) && refuses_keys( rig );
		}

		constexpr test_t tests[]{
		    { "practice bookmarks", test_bookmarks },
		    { "practice restore", test_restore },
		    { "practice tools bookmarks", test_practice_bookmarks },
		    { "practice guest bookmarks", test_practice_guest_bookmarks },
		    { "practice mode cheats", test_practice_mode_cheats },
		    { "practice solo coop cheats", test_practice_solo_coop_cheats },
		    { "practice tools cheats", test_practice_cheats },
		    { "practice tool rows", test_practice_tool_rows },
		    { "practice game noclip", test_practice_game_noclip },
		    { "practice guest noclip", test_practice_guest_noclip },
		    { "practice host holds cheats", test_practice_host_holds_cheats },
		    { "practice keys", test_practice_keys },
		};
	}

	const add_tests_t add{ tests };
}
