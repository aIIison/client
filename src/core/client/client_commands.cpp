#include "client.h"

#include "console.h"
#include "screen_input.h"
#include "shell.h"
#include "demos/stamp_summary.h"
#include "settings/setting_binds.h"
#include "settings/settings_model.h"
#include "text.h"
#include "ui_backend.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

namespace p2sr {

	namespace {
		// p2sr_feature lives in the engine bridge's registry, for the core's
		// one client.
		void P2SR_CDECL FeatureCommand( const sdk::CCommand& command ) {
			g_client.feature_command( command.ArgC( ), command.Arg( 1 ), command.Arg( 2 ), &console_print_line,
			                          nullptr );
		}

		// a command's first count arguments, its name first and "" past its
		// end, the way the features' command handlers take them.
		template < std::size_t count >
		std::array< const char*, count > arguments_of( const sdk::CCommand& command ) {
			std::array< const char*, count > arguments{ };
			for( std::size_t index = 0; index < count; ++index )
				arguments[ index ] = command.Arg( static_cast< int >( index ) );
			return arguments;
		}
	}

	void Client::connect_console( void* context, const frame_event_t& ) {
		auto& client = *static_cast< Client* >( context );
		client.m_events.remove_listener< frame_event_t >( &connect_console, context );
		client.install_save_redirect( );
		// the server plugins kept out while the engine started: told
		// once, now the console and the UI are there.
		const blocked_plugins_t& blocked = client.m_plugin_block.blocked( );
		const std::size_t        plugins = blocked.m_count.load( std::memory_order_acquire );
		for( std::size_t index = 0; index < plugins; ++index )
			console_print( "[p2sr] server plugin %s wasn't loaded: the client keeps server plugins out\n",
			               blocked.m_files[ index ] );
		if( plugins ) {
			char name[ 64 ];
			char toast[ 160 ];
			plugin_name( blocked.m_files[ 0 ], name, sizeof( name ) );
			if( plugins + blocked.m_dropped == 1 )
				std::snprintf( toast, sizeof( toast ),
				               "Blocked the server plugin %s: P2SR Client doesn't load other plugins", name );
			else
				std::snprintf( toast, sizeof( toast ),
				               "Blocked %u server plugins: P2SR Client doesn't load other plugins",
				               static_cast< unsigned >( plugins + blocked.m_dropped ) );
			client.m_ui.toast( toast, toast_t::warning );
		}
		// the modpacks' file system and material system slots.
		if( client.feature_available( feature_t::modpacks ) && !client.m_engine.asset_mounts_supported( ) )
			client.feature_failed( feature_t::modpacks, "the file system's slots for them aren't known on this OS" );
		if( !client.m_events.available( event_t::map_loaded ) )
			client.feature_failed( feature_t::load_delay,
			                       "the engine bridge hears no map loads (LevelInitPostEntity isn't hooked)" );
		// without the console the bridge already lists that p2sr_status and
		// its other commands are missing; these go with them.
		client.m_engine.add_command( "p2sr_feature", "List features, or read or set one: p2sr_feature [name] [value].",
		                             &FeatureCommand );
		// Settings > Audio's menu sound rows set these, as the game's
		// rows run their cvars; without a value they print it.
		constexpr auto menu_sounds = []( const sdk::CCommand& command ) {
			float value{ };
			if( command.ArgC( ) >= 2 && !g_client.m_menu_sounds.set( command.Arg( 0 ), command.Arg( 1 ) ) )
				console_print( "[p2sr] usage: %s <0..1>\n", command.Arg( 0 ) );
			else if( g_client.m_menu_sounds.value( command.Arg( 0 ), value ) )
				console_print( "[p2sr] %s = %g\n", command.Arg( 0 ), value );
		};
		client.m_engine.add_command( settings::MenuSounds::enabled_command,
		                             "Menu sounds on or off: p2sr_menu_sounds [0|1].", menu_sounds );
		client.m_engine.add_command( settings::MenuSounds::volume_command,
		                             "The menu sounds' volume: p2sr_menu_sounds_volume [0..1].", menu_sounds );
		// p2sr_test_teleport <x> <y> <z> [player]: moves a player without
		// sv_cheats, so a game test reaches a chamber's end the way a run
		// does (tests/game/cm_finish.cfg); player 1 is a coop host's partner
		// (tests/game/coop_cm_flags.cfg). only under -p2sr_test, which never
		// reaches the boards.
		if( client.m_test_mode )
			client.m_engine.add_command(
			    "p2sr_test_teleport", "Move a player (test mode only): p2sr_test_teleport <x> <y> <z> [player].",
			    []( const sdk::CCommand& command ) {
				    const vector_t     position{ std::strtof( command.Arg( 1 ), nullptr ),
                                             std::strtof( command.Arg( 2 ), nullptr ),
                                             std::strtof( command.Arg( 3 ), nullptr ) };
				    const std::int32_t player = std::strcmp( command.Arg( 4 ), "1" ) == 0 ? 1 : 0;
				    console_print( g_client.m_engine.teleport( player, &position, nullptr, nullptr )
				                       ? "[p2sr] test teleport: moved\n"
				                       : "[p2sr] test teleport: the player couldn't be moved\n" );
			    } );
		// p2sr_test_restart <runs|instant> [script]: the badge's restart,
		// with the script the next start runs in place of this
		// one's (tests/game/game_restart.ps1). only under -p2sr_test.
		if( client.m_test_mode )
			client.m_engine.add_command( "p2sr_test_restart",
			                             "Restart the game for runs or with instant savestates (test mode only): "
			                             "p2sr_test_restart <runs|instant> [next script].",
			                             []( const sdk::CCommand& command ) {
				                             const bool instant = std::strcmp( command.Arg( 1 ), "instant" ) == 0;
				                             if( !instant && std::strcmp( command.Arg( 1 ), "runs" ) != 0 ) {
					                             console_print(
					                                 "[p2sr] usage: p2sr_test_restart <runs|instant> [next script]\n" );
					                             return;
				                             }
				                             g_client.m_restart_script = command.ArgC( ) >= 3 ? command.Arg( 2 ) : "";
				                             g_client.restart_game( instant );
			                             } );
		// p2sr_test_crosshair_lock 0: the Crosshair section stays free in
		// maps, for the crosshair's game tests that change it there.
		if( client.m_test_mode )
			client.m_engine.add_command( "p2sr_test_crosshair_lock",
			                             "Lock the Crosshair section while a map is loaded, or not (test mode only): "
			                             "p2sr_test_crosshair_lock <0|1>.",
			                             []( const sdk::CCommand& command ) {
				                             g_client.m_crosshair_lock = std::strcmp( command.Arg( 1 ), "0" ) != 0;
				                             if( !g_client.m_crosshair_lock )
					                             g_client.follow_crosshair_lock( );
				                             console_print(
				                                 "[p2sr] test: the Crosshair section %s while a map is loaded\n",
				                                 g_client.m_crosshair_lock ? "locks" : "stays free" );
			                             } );
		// p2sr_partner_gates: the recorded partner's run's gates, as
		// read from both of its demos, for development and the game tests.
		if( client.m_test_mode )
			client.m_engine.add_command(
			    "p2sr_partner_gates", "Print the recorded partner's run's gates (test mode only).",
			    []( const sdk::CCommand& ) {
				    const recorded_partner::replay_demo_t& demo = g_client.m_recorded_partner.replay_demo( );
				    console_print( "[p2sr] partner gates: %zu on %s, the run from server tick %d\n",
				                   demo.m_gates.size( ), demo.m_map, demo.m_run_start );
				    for( const demos::gate_t& gate : demo.m_gates ) {
					    const std::int32_t open = gate.m_open - demo.m_run_start;
					    console_print( "[p2sr] partner gate: %s %s open %d (%d into the run, %.2f s) close %d at %.0f "
					                   "%.0f %.0f owner %d seen %s%s\n",
					                   demos::gate_kind_name( gate.m_kind ), gate.m_name, gate.m_open, open,
					                   static_cast< double >( open ) / 60.0, gate.m_close,
					                   static_cast< double >( gate.m_position.m_x ),
					                   static_cast< double >( gate.m_position.m_y ),
					                   static_cast< double >( gate.m_position.m_z ), gate.m_owner,
					                   ( gate.m_seen & demos::seen_by_blue ) ? "blue " : "",
					                   ( gate.m_seen & demos::seen_by_orange ) ? "orange" : "" );
				    }
			    } );
		// p2sr_test_drive <player> <demo> [run ticks] [other demo] | off: a player driven
		// from a demo's inputs from the next level start of its map, as the
		// recorded partner is, for the showcase video and the game
		// tests (tests/game/test_drive_coop.cfg), reading the other robot's demo
		// of the run too when given. a path that isn't absolute is in the user
		// data folder.
		if( client.m_test_mode )
			client.m_engine.add_command(
			    "p2sr_test_drive",
			    "Drive a player from a demo's inputs from the next level start (test mode only): p2sr_test_drive <0|1> "
			    "<demo file> [run ticks] [the other robot's demo file] | off.",
			    []( const sdk::CCommand& command ) {
				    std::int32_t slot{ };
				    std::int32_t ticks{ };
				    if( std::strcmp( command.Arg( 1 ), "off" ) == 0 ) {
					    g_client.m_test_drive.stop( );
					    return;
				    }
				    if( command.ArgC( ) < 3 || command.ArgC( ) > 5 || !parse_whole( command.Arg( 1 ), slot ) ||
				        ( command.ArgC( ) >= 4 && ( !parse_whole( command.Arg( 3 ), ticks ) || ticks < 0 ) ) ) {
					    console_print( "[p2sr] usage: p2sr_test_drive <0|1> <demo file> [run ticks] [the other robot's "
					                   "demo file] | off\n" );
					    return;
				    }
				    // an absolute path stays as it is under /.
				    const auto in_data = []( const char* given ) {
					    return ( std::filesystem::u8path( g_client.m_user_data ) / std::filesystem::u8path( given ) )
					        .u8string( );
				    };
				    g_client.m_test_drive.drive( slot, in_data( command.Arg( 2 ) ), ticks,
				                                 command.ArgC( ) == 5 ? in_data( command.Arg( 4 ) ) : std::string{ } );
			    } );
		// p2sr_test_drive_hold <player> <ticks into the run> <ticks>: a driven
		// player waits that long there, slower than its run, for the recorded
		// partner to wait for.
		if( client.m_test_mode )
			client.m_engine.add_command(
			    "p2sr_test_drive_hold",
			    "Make a driven player wait (test mode only): p2sr_test_drive_hold <0|1> <ticks into the run> <ticks>.",
			    []( const sdk::CCommand& command ) {
				    std::int32_t slot{ }, into{ }, ticks{ };
				    if( command.ArgC( ) != 4 || !parse_whole( command.Arg( 1 ), slot ) ||
				        !parse_whole( command.Arg( 2 ), into ) || !parse_whole( command.Arg( 3 ), ticks ) ) {
					    console_print( "[p2sr] usage: p2sr_test_drive_hold <0|1> <ticks into the run> <ticks>\n" );
					    return;
				    }
				    g_client.m_test_drive.hold( slot, into, ticks );
			    } );
		// p2sr_test_drive_swap_portals <0|1>: the driven players shoot each
		// portal with the other button, so the recorded partner sees the
		// other colour (tests/game/partner_links_flings.cfg).
		if( client.m_test_mode )
			client.m_engine.add_command(
			    "p2sr_test_drive_swap_portals",
			    "Exchange the driven players' portal buttons (test mode only): p2sr_test_drive_swap_portals <0|1>.",
			    []( const sdk::CCommand& command ) {
				    g_client.m_test_drive.swap_portals( std::strcmp( command.Arg( 1 ), "0" ) != 0 );
			    } );
		// p2sr_test_drive_adaptive <0|1>: the driven players play like a
		// runner, waiting on their run's links (tests/game/partner_full_runs.ps1).
		if( client.m_test_mode )
			client.m_engine.add_command(
			    "p2sr_test_drive_adaptive",
			    "Drive the players on the adaptive clock (test mode only): p2sr_test_drive_adaptive <0|1>.",
			    []( const sdk::CCommand& command ) {
				    g_client.m_test_drive.adapt( std::strcmp( command.Arg( 1 ), "0" ) != 0 );
			    } );
		// p2sr_test_partner_hold <ticks into the run> <ticks>: the recorded
		// partner stands that long there, so the player gets ahead of it
		// (tests/game/partner_links_flings_standing.cfg).
		if( client.m_test_mode )
			client.m_engine.add_command(
			    "p2sr_test_partner_hold",
			    "Make the recorded partner wait (test mode only): p2sr_test_partner_hold <ticks into the run> <ticks>.",
			    []( const sdk::CCommand& command ) {
				    std::int32_t into{ }, ticks{ };
				    if( command.ArgC( ) != 3 || !parse_whole( command.Arg( 1 ), into ) ||
				        !parse_whole( command.Arg( 2 ), ticks ) ) {
					    console_print( "[p2sr] usage: p2sr_test_partner_hold <ticks into the run> <ticks>\n" );
					    return;
				    }
				    g_client.m_recorded_partner.test_hold( into, ticks );
			    } );
		// p2sr_test_you <board row> [map]: the runner of that row of the loaded
		// chamber's board, or the map's, is "you" until the next level start, so
		// a game test has a board run of its own (tests/game/pb_board.cfg).
		if( client.m_test_mode )
			client.m_engine.add_command(
			    "p2sr_test_you",
			    "Be the runner of a board row of this chamber (test mode only): p2sr_test_you <row> [map].",
			    []( const sdk::CCommand& command ) {
				    std::int32_t row{ };
				    const char*  map = command.Arg( 2 )[ 0 ] ? command.Arg( 2 ) : g_client.m_timer.map( );
				    const bool   ok  = parse_whole( command.Arg( 1 ), row ) && g_client.m_boards.be_row( map, row );
				    console_print( ok ? "[p2sr] test you: %s on the board of %s\n"
				                      : "[p2sr] test you: no row %s on the board of %s yet\n",
				                   command.Arg( 1 ), map[ 0 ] ? map : "no map" );
			    } );
		// p2sr_test_board_pictures [map]: with a map, opens the challenge mode
		// browser on that chamber's Board tab; either way says how many rows
		// of the board show now and how many show a Steam picture
		// (tests/game/board_avatars.cfg).
		if( client.m_test_mode )
			client.m_engine.add_command(
			    "p2sr_test_board_pictures",
			    "Open the browser's Board tab on a chamber and count its rows' pictures (test mode only): "
			    "p2sr_test_board_pictures [map].",
			    []( const sdk::CCommand& command ) {
				    if( command.ArgC( ) > 1 ) {
					    const std::int32_t index = cm::map_index( command.Arg( 1 ) );
					    if( index < 0 || !g_client.m_cm.open( ) ) {
						    console_print( "[p2sr] board pictures: couldn't open the browser on %s\n",
						                   command.Arg( 1 ) );
						    return;
					    }
					    g_client.m_cm.select_chamber( index );
					    g_client.m_cm.panel( ).show_board( true );
				    }

				    const boards::board_panel_t& board = g_client.m_cm.panel( ).board_panel( );
				    unsigned                     known{ };
				    unsigned                     friends{ };
				    unsigned                     friend_pictures{ };
				    unsigned                     stranger_pictures{ };
				    for( std::size_t row = 0; row < board.m_count; ++row ) {
					    for( std::size_t runner = 0; runner < 2; ++runner ) {
						    if( board.m_rows[ row ].m_ids[ runner ] == 0 )
							    continue;

						    const bool is_friend = board.m_rows[ row ].m_friends[ runner ];
						    const bool picture   = board.m_rows[ row ].m_avatars[ runner ][ 0 ] != '\0';
						    ++known;
						    friends += is_friend ? 1u : 0u;
						    friend_pictures += is_friend && picture ? 1u : 0u;
						    stranger_pictures += !is_friend && picture ? 1u : 0u;
					    }
				    }
				    console_print( "[p2sr] board pictures: %u rows, %u runners with a Steam id, %u friends (%u with a "
				                   "picture), %u others (%u with a picture)\n",
				                   static_cast< unsigned >( board.m_count ), known, friends, friend_pictures,
				                   known - friends, stranger_pictures );
			    } );
		// p2sr_test_capture <name>: the next frame as the player sees it, the
		// client's drawing included, into <user data>/logs/<name>.bmp, so a
		// game test can show a look without a screenshot of anyone's screen
		// (tests/game/ghost_wr.cfg). letters, digits, - and _ only.
		if( client.m_test_mode )
			client.m_engine.add_command(
			    "p2sr_test_capture",
			    "Save the next frame to logs/<name>.bmp (test mode only): p2sr_test_capture <name>.",
			    []( const sdk::CCommand& command ) {
				    const char* name = command.Arg( 1 );
				    // a demo whose start is still being aligned hasn't
				    // started yet: its frames aren't the run's.
				    if( g_client.m_demo_start.starting( ) ) {
					    console_print( "[p2sr] test capture: %s not saved, the demo's start is still being aligned\n",
					                   name );
					    return;
				    }
				    bool ok = name[ 0 ] != '\0' && std::strlen( name ) < 64;
				    for( const char* at = name; ok && *at; ++at )
					    ok = std::isalnum( static_cast< unsigned char >( *at ) ) || *at == '-' || *at == '_';
				    if( ok )
					    UiBackend::instance( ).request_capture(
					        ( g_client.m_user_data + "/logs/" + name + ".bmp" ).c_str( ), 0 );
				    console_print( ok ? "[p2sr] test capture: logs/%s.bmp\n"
				                      : "[p2sr] test capture: %s isn't a name of letters, digits, - and _\n",
				                   name );
			    } );
		// p2sr_test_pointer <step>: the UI's own scripted pointer (test_pointer.h),
		// so a hidden game run drags in a screen without anyone's mouse;
		// `glide handle <name> <dx> <dy> [ms]` aims at the trigger editor's
		// handle of the selected zone, as it is on the screen now.
		if( client.m_test_mode )
			client.m_engine.add_command(
			    "p2sr_test_pointer",
			    "Move the UI's scripted pointer (test mode only): p2sr_test_pointer glide <x> <y> [ms]|glide @<screen> "
			    "<action>[#n] [ms]|glide handle <name> <dx> <dy> [ms]|press|release|click|wait <ms>|key <name>|type "
			    "<text>|hide.",
			    []( const sdk::CCommand& command ) {
				    std::vector< std::string > words;
				    for( int index = 1; index < command.ArgC( ); ++index )
					    words.emplace_back( command.Arg( index ) );
				    if( words.size( ) >= 5 && words[ 0 ] == "glide" && words[ 1 ] == "handle" ) {
					    float x{ };
					    float y{ };
					    if( !g_client.m_trigger_tools.handle_on_screen( words[ 2 ].c_str( ), x, y ) ) {
						    console_print( "[p2sr] test pointer: no handle %s of a selected zone on the screen\n",
						                   words[ 2 ].c_str( ) );
						    return;
					    }
					    char position[ 2 ][ 32 ];
					    std::snprintf( position[ 0 ], sizeof( position[ 0 ] ), "%.1f",
					                   x + std::strtof( words[ 3 ].c_str( ), nullptr ) );
					    std::snprintf( position[ 1 ], sizeof( position[ 1 ] ), "%.1f",
					                   y + std::strtof( words[ 4 ].c_str( ), nullptr ) );
					    words.erase( words.begin( ) + 1, words.begin( ) + 5 );
					    words.insert( words.begin( ) + 1, { position[ 0 ], position[ 1 ] } );
				    }
				    std::vector< test_pointer_step_t > steps;
				    std::string                        error;
				    if( !parse_test_pointer( words, steps, error ) ) {
					    console_print( "[p2sr] test pointer: %s\n", error.c_str( ) );
					    return;
				    }
				    if( steps.front( ).m_kind == test_pointer_step_t::kind_t::glide &&
				        steps.front( ).m_screen.empty( ) )
					    console_print( "[p2sr] test pointer: glide to %.0f %.0f\n", steps.front( ).m_x,
					                   steps.front( ).m_y );
				    UiBackend::instance( ).queue_test_pointer( std::move( steps ) );
			    } );
		// p2sr_test_record <name> [fps] [seconds] | stop: a recording that
		// doesn't slow the game down (frame_recorder.h), into
		// <user data>/logs/<name>_<n>.qoi (QOI images) and <name>.txt.
		if( client.m_test_mode )
			client.m_engine.add_command(
			    "p2sr_test_record",
			    "Record the game without slowing it (test mode only): p2sr_test_record <name> [fps 60] [seconds, 0 "
			    "until stop] | stop.",
			    []( const sdk::CCommand& command ) {
				    const char*    name     = command.Arg( 1 );
				    FrameRecorder& recorder = UiBackend::instance( ).recorder( );
				    if( std::strcmp( name, "stop" ) == 0 ) {
					    recorder.stop( );
					    console_print( "[p2sr] test record: stopping\n" );
					    return;
				    }
				    bool ok = name[ 0 ] != '\0' && std::strlen( name ) < 64;
				    for( const char* at = name; ok && *at; ++at )
					    ok = std::isalnum( static_cast< unsigned char >( *at ) ) || *at == '-' || *at == '_';
				    const double fps     = command.ArgC( ) > 2 ? std::strtod( command.Arg( 2 ), nullptr ) : 60.0;
				    const double seconds = command.ArgC( ) > 3 ? std::strtod( command.Arg( 3 ), nullptr ) : 0.0;
				    if( !ok ) {
					    console_print( "[p2sr] test record: %s isn't a name of letters, digits, - and _\n", name );
					    return;
				    }
				    const bool started = recorder.start( g_client.m_user_data + "/logs/" + name, fps, seconds );
				    console_print( started ? "[p2sr] test record: logs/%s at %.0f fps\n"
				                           : "[p2sr] test record: %s not started (a recording is still being written, "
				                             "or the fps or seconds are wrong)\n",
				                   name, fps );
			    } );
		// p2sr_test_key <letter> [down|up]: a press and release of a letter
		// key posted to the game's window, so a game test shows a game bind
		// running (tests/game/binds.cfg) without anyone's keyboard or
		// focus; down or up sends only that half: a key held, and its
		// repeats (tests/game/held_keys_restart.cfg).
		if( client.m_test_mode )
			client.m_engine.add_command(
			    "p2sr_test_key",
			    "Press and let go of a letter key in the game's window (test mode only): p2sr_test_key <a-z> "
			    "[down|up].",
			    []( const sdk::CCommand& command ) {
				    const char*          key  = command.Arg( 1 );
				    const char*          half = command.Arg( 2 );
				    const os::key_post_t post = std::strcmp( half, "down" ) == 0 ? os::key_post_t::press
				                                : std::strcmp( half, "up" ) == 0 ? os::key_post_t::release
				                                                                 : os::key_post_t::tap;
				    const bool           ok = key[ 0 ] && !key[ 1 ] && ( !half[ 0 ] || post != os::key_post_t::tap ) &&
				                    os::post_letter_key( UiBackend::instance( ).window( ), key[ 0 ], post );
				    console_print(
				        ok ? "[p2sr] test key: %s %s\n"
				           : "[p2sr] test key: %s %s couldn't be sent (one letter, a to z; down, up or nothing)\n",
				        key, half[ 0 ] ? half : "pressed" );
			    } );
		// p2sr_test_remap <hold|toggle|press> <key> <+action>: a custom action
		// with one "Key does..." step, for the game tests (tests/game/key_remap.cfg); it prints the action's number for +p2sr_action.
		if( client.m_test_mode )
			client.m_engine.add_command(
			    "p2sr_test_remap",
			    "Make a custom action of one Key does step (test mode only): p2sr_test_remap <press|toggle|hold> <key> "
			    "<+action>.",
			    []( const sdk::CCommand& command ) {
				    custom_actions::CustomActions& actions = g_client.m_custom_actions;
				    const std::uint32_t            id      = actions.add( actions.free_name( "Test remap" ).c_str( ) );
				    const std::string              mode    = command.Arg( 1 );
				    const bool                     ok      = id &&
				                    actions.set_mode( id, mode == "hold"     ? custom_actions::mode_t::hold
				                                          : mode == "toggle" ? custom_actions::mode_t::toggle
				                                                             : custom_actions::mode_t::press ) &&
				                    actions.add_step( id, { custom_actions::step_kind_t::key_remap, command.Arg( 2 ),
				                                            command.Arg( 3 ) } );
				    console_print( ok ? "[p2sr] test remap: action %u\n"
				                      : "[p2sr] test remap: couldn't make the action (%u)\n",
				                   id );
			    } );
		// p2sr_cm_play <map>: the browser's Play for one chamber, for the
		// game tests (tests/game/cm_browser.cfg).
		client.m_engine.add_command(
		    "p2sr_cm_play", "Play a chamber through the challenge mode browser: p2sr_cm_play <map>.",
		    []( const sdk::CCommand& command ) {
			    const char* map = command.Arg( 1 );
			    console_print( g_client.m_cm.play_map( map ) ? "[p2sr] cm browser: playing %s\n"
			                                                 : "[p2sr] cm browser: %s couldn't start\n",
			                   map );
		    } );
		// p2sr_fullgame_new and p2sr_practice_start <map>: the Fullgame
		// screen's Play and the Practice screen's Start, for the game tests
		// (tests/game/fullgame_menu.cfg, fullgame_categories.cfg).
		client.m_engine.add_command(
		    "p2sr_fullgame_new", "Play the selected category through the Fullgame screen.", []( const sdk::CCommand& ) {
			    console_print( g_client.m_fullgame_menu.play( ) ? "[p2sr] fullgame screen: playing\n"
			                                                    : "[p2sr] fullgame screen: the run couldn't start\n" );
		    } );
		client.m_engine.add_command(
		    "p2sr_practice_start",
		    "Start a map in practice through the Practice screen: p2sr_practice_start <map> [cm|nocm].",
		    []( const sdk::CCommand& command ) {
			    const char* map = command.Arg( 1 );
			    // cm or nocm sets the screen's Challenge mode switch first.
			    if( std::strcmp( command.Arg( 2 ), "cm" ) == 0 || std::strcmp( command.Arg( 2 ), "nocm" ) == 0 )
				    g_client.m_practice.set_challenge( std::strcmp( command.Arg( 2 ), "cm" ) == 0 );
			    console_print( g_client.m_practice.start_map( map ) ? "[p2sr] practice screen: starting %s\n"
			                                                        : "[p2sr] practice screen: %s couldn't start\n",
			                   map );
		    } );
		client.m_engine.add_command(
		    "p2sr_practice_partner",
		    "Start a coop map in practice with a recorded partner through the Practice screen: p2sr_practice_partner "
		    "<map>.",
		    []( const sdk::CCommand& command ) {
			    const char* map = command.Arg( 1 );
			    console_print( g_client.m_practice.start_map( map, true )
			                       ? "[p2sr] practice screen: starting %s with a recorded partner\n"
			                       : "[p2sr] practice screen: %s couldn't start with a recorded partner\n",
			                   map );
		    } );
		// p2sr_demos_play <file>: the Demos screen's Play for one demo of the
		// index, for the game tests.
		client.m_engine.add_command(
		    "p2sr_demos_play", "Play a recorded demo through the Demos screen: p2sr_demos_play <file>.",
		    []( const sdk::CCommand& command ) {
			    const char* file = command.Arg( 1 );
			    console_print( g_client.m_demos_screen.play_file( file ) ? "[p2sr] demos screen: playing %s\n"
			                                                             : "[p2sr] demos screen: %s couldn't play\n",
			                   file );
		    } );
		// p2sr_demo_verify [file]: a demo's verification data, for
		// development and the game tests; players see the summary on the
		// Demos screen. a path that isn't absolute is in the demos folder;
		// without one, the newest recorded demo.
		client.m_engine.add_command(
		    "p2sr_demo_verify",
		    "Check a demo's signature and demo data format and print its verification data: p2sr_demo_verify [file], "
		    "the newest demo without one.",
		    []( const sdk::CCommand& command ) {
			    const char* file = command.Arg( 1 );
			    demo_t      newest{ };
			    if( !file[ 0 ] ) {
				    if( g_client.m_store.demos( nullptr, &newest, 1 ) != 1 ) {
					    console_print( "[p2sr] demo verify: no recorded demo\n" );
					    return;
				    }
				    file = newest.m_file;
			    }

			    const std::filesystem::path given = std::filesystem::u8path( file );
			    const std::string           path =
                    given.is_absolute( ) ? given.u8string( )
			                                       : ( std::filesystem::u8path( g_client.m_demo_folder ) / given ).u8string( );
			    demos::stamp::report_t report;
			    if( !demos::stamp::read_file( path, report ) ) {
				    console_print( "[p2sr] demo verify: %s couldn't be read as a demo\n", path.c_str( ) );
				    return;
			    }
			    console_print( "[p2sr] demo verify: %s\n", path.c_str( ) );
			    demos::print_report(
			        report, []( void*, const char* line ) { console_print( "[p2sr]   %s\n", line ); }, nullptr );
		    } );
		// p2sr_demo_settings: the client settings outside the console a demo
		// starting now records, with each picture's BLAKE3, for
		// verifiers and the game tests; the Settings page shows them to players.
		client.m_engine.add_command(
		    "p2sr_demo_settings",
		    "Print the crosshair and portal indicator settings a demo records, with each picture's file and BLAKE3.",
		    []( const sdk::CCommand& ) {
			    g_client.m_demo_stamps.print_settings(
			        []( void*, const char* line ) { console_print( "[p2sr] demo setting: %s\n", line ); }, nullptr );
		    } );
		// p2sr_playback <control> [value] and p2sr_cm_watch_latest: the
		// playback controls and the CM browser's watch flow, for the game
		// tests (tests/game/demo_menu.cfg, cm_finish_watch.cfg); "state"
		// prints what the controls show, with the game's tick.
		client.m_engine.add_command(
		    "p2sr_playback",
		    "Use the demo playback controls: p2sr_playback pause|seek <ticks>|seek_to <tick>|step|restart|speed "
		    "<0-4>|side|hide|bar|previous|next|demo <index>|maps|stop|esc|enter|state.",
		    []( const sdk::CCommand& command ) {
			    const boards::PlaybackControls& playback = g_client.m_playback;
			    if( std::strcmp( command.Arg( 1 ), "state" ) == 0 ) {
				    console_print( "[p2sr] playback: %s, position %d of %d ticks, seek bar %s, UI %s, bar %s, HUD lift "
				                   "%.2f; game tick %d, demo %s, loading %s; %s, leave question %s\n",
				                   playback.showing( ) ? "showing" : "hidden",
				                   static_cast< int >( playback.position( ) ), static_cast< int >( playback.length( ) ),
				                   playback.has_length( ) ? "shown" : "hidden", playback.clean( ) ? "hidden" : "shown",
				                   playback.bar_hidden( ) ? "hidden" : "shown",
				                   static_cast< double >( g_client.m_hud.registry( ).lift( ) ),
				                   static_cast< int >( g_client.m_game_state.m_tick ),
				                   g_client.m_game_state.m_demo_playback ? "plays" : "stopped",
				                   g_client.m_game_state.m_loading ? "yes" : "no",
				                   playback.paused( ) ? "paused" : "playing", playback.asking( ) ? "open" : "closed" );
				    return;
			    }
			    // the position a control went to (a seek lands on an aligned tick).
			    const bool done = g_client.m_playback.command( command.Arg( 1 ), command.Arg( 2 ) );
			    if( done )
				    console_print( "[p2sr] playback: %s %s, at %d\n", command.Arg( 1 ), command.Arg( 2 ),
				                   static_cast< int >( playback.position( ) ) );
			    else
				    console_print( "[p2sr] playback: %s %s didn't run\n", command.Arg( 1 ), command.Arg( 2 ) );
		    } );
		// p2sr_ui_probe <screen> [action]: what clicks on the screen's
		// elements reach, and a click on the element with that action
		// ("play()"), for the game tests (tests/game/demo_menu.cfg); the
		// report comes with the next p2sr_ui_probe, after a frame ran it.
		client.m_engine.add_command( "p2sr_ui_probe",
		                             "Check what clicks on an open screen reach: p2sr_ui_probe <screen> [action to "
		                             "click]; without a screen, print the last report.",
		                             []( const sdk::CCommand& command ) {
			                             std::string report;
			                             if( UiBackend::instance( ).probe_report( report ) ) {
				                             for( std::size_t start = 0, end; start < report.size( );
				                                  start             = end + 1 ) {
					                             end = report.find( '\n', start );
					                             console_print( "%s\n", report.substr( start, end - start ).c_str( ) );
					                             if( end == std::string::npos )
						                             break;
				                             }
			                             }
			                             if( command.ArgC( ) > 1 )
				                             UiBackend::instance( ).request_probe( command.Arg( 1 ), command.Arg( 2 ) );
		                             } );
		client.m_engine.add_command(
		    "p2sr_cm_watch_latest", "Watch the newest recorded demo through the challenge mode browser's watch flow.",
		    []( const sdk::CCommand& ) {
			    demo_t            newest{ };
			    const std::size_t count  = g_client.m_store.demos( nullptr, &newest, 1 );
			    const bool        played = count == 1 &&
			                        g_client.m_cm_watch.play( ( g_client.m_demo_folder + "/" + newest.m_file ).c_str( ),
			                                                  newest.m_file );
			    if( played )
				    console_print( "[p2sr] cm browser: watching %s\n", newest.m_file );
			    else
				    console_print( "[p2sr] cm browser: no demo to watch\n" );
		    } );
		// p2sr_demo_watch <file>: any demo file through the client's own
		// playback, as the Demos screen plays one (its run on the timer),
		// for the game tests (tests/game/demo_entity_splits.cfg).
		client.m_engine.add_command(
		    "p2sr_demo_watch",
		    "Watch a demo file through the client's playback: p2sr_demo_watch <file>, a path that isn't absolute in "
		    "the user data folder.",
		    []( const sdk::CCommand& command ) {
			    const std::filesystem::path file = std::filesystem::u8path( command.Arg( 1 ) );
			    const std::string           path = file.is_absolute( )
			                                           ? file.u8string( )
			                                           : ( std::filesystem::u8path( g_client.m_user_data ) / file ).u8string( );
			    console_print( command.Arg( 1 )[ 0 ] && g_client.m_cm_watch.play( path.c_str( ), command.Arg( 1 ) )
			                       ? "[p2sr] demo watch: playing %s\n"
			                       : "[p2sr] demo watch: %s couldn't play\n",
			                   command.Arg( 1 ) );
		    } );
		// a demo list command's files: <file> <file>... (paths that aren't
		// absolute in the user data folder) or newest <count>, the index's
		// newest demos, oldest first.
		static constexpr auto watch_list_paths = []( const sdk::CCommand& command ) {
			std::vector< std::string > paths;
			if( std::strcmp( command.Arg( 1 ), "newest" ) == 0 ) {
				std::vector< demo_t > newest(
				    static_cast< std::size_t >( std::clamp( std::atoi( command.Arg( 2 ) ), 1, 32 ) ) );
				newest.resize( g_client.m_store.demos( nullptr, newest.data( ), newest.size( ) ) );
				for( auto demo = newest.rbegin( ); demo != newest.rend( ); ++demo )
					paths.push_back( g_client.m_demo_folder + "/" + demo->m_file );
				return paths;
			}
			for( int index = 1; index < command.ArgC( ); ++index ) {
				const std::filesystem::path file = std::filesystem::u8path( command.Arg( index ) );
				paths.push_back( file.is_absolute( )
				                     ? file.u8string( )
				                     : ( std::filesystem::u8path( g_client.m_user_data ) / file ).u8string( ) );
			}
			return paths;
		};
		// p2sr_demo_watch_list <file> <file>... or newest <count>: demos
		// played one after another as one watch, for
		// tests/game/watch_demo_list.cfg.
		client.m_engine.add_command( "p2sr_demo_watch_list",
		                             "Watch demos one after another: p2sr_demo_watch_list <file> <file>... (paths that "
		                             "aren't absolute in the user data folder) or newest <count>.",
		                             []( const sdk::CCommand& command ) {
			                             const std::vector< std::string > paths = watch_list_paths( command );
			                             console_print( g_client.m_cm_watch.play_list( paths, "Demo list" )
			                                                ? "[p2sr] demo watch list: playing %zu demos\n"
			                                                : "[p2sr] demo watch list: none of %zu played\n",
			                                            paths.size( ) );
		                             } );
		// p2sr_fullgame_watch_list, the same files: a run's demos as the Full
		// game board plays them, on the fullgame timer, for
		// tests/game/fullgame_watch.cfg.
		client.m_engine.add_command(
		    "p2sr_fullgame_watch_list",
		    "Watch demos as a fullgame run's, on the fullgame timer: p2sr_fullgame_watch_list <file> <file>... or "
		    "newest <count>.",
		    []( const sdk::CCommand& command ) {
			    // the bounds read the demos here, on the game thread: a test command's.
			    const std::vector< std::string > paths = watch_list_paths( command );
			    const fullgame::watch_bounds_t bounds  = fullgame::watch_bounds( g_client.m_fullgame.category( ), paths,
			                                                                     Client::game_root( ) );
			    console_print( "[p2sr] fullgame watch list: starts at %d ticks, ends on demo %d tick %d\n",
			                   static_cast< int >( bounds.m_start_ticks ), static_cast< int >( bounds.m_end_demo ),
			                   static_cast< int >( bounds.m_end_tick ) );
			    console_print( g_client.m_fullgame_menu.watch_list( paths, "Run", bounds )
			                       ? "[p2sr] fullgame watch list: playing %zu demos\n"
			                       : "[p2sr] fullgame watch list: none of %zu played\n",
			                   paths.size( ) );
		    } );
		// p2sr_demo_watch_state: where a list watch is, the CM browser's and
		// the Full game board's, for the same tests.
		client.m_engine.add_command(
		    "p2sr_demo_watch_state", "Print the demo watches' state.", []( const sdk::CCommand& ) {
			    for( const boards::DemoWatch* watch : { &g_client.m_cm_watch, &g_client.m_fullgame_menu.watch( ) } )
				    console_print( "[p2sr] %s watch: waiting %d, demo %zu of %zu\n",
				                   watch == &g_client.m_cm_watch ? "demo" : "fullgame", watch->waiting( ) ? 1 : 0,
				                   watch->list_index( ) + ( watch->list_size( ) ? 1 : 0 ), watch->list_size( ) );
		    } );
		// p2sr_options: the game options pages' reads and edits, for the
		// game test (tests/game/options.cfg).
		client.m_engine.add_command(
		    "p2sr_options", "Check or change the game options pages: p2sr_options refresh|check|set|bind|clear|keys.",
		    []( const sdk::CCommand& command ) {
			    g_client.m_game_options.command( command.ArgC( ), arguments_of< 4 >( command ).data( ),
			                                     &console_print_line, nullptr );
		    } );
		// comparisons: the Video page's NVIDIA Reflex and AMD
		// Anti-Lag 2 rows without the settings screen. client is both Off.
		client.m_engine.add_command(
		    "p2sr_latency_mode",
		    "Development: read or set NVIDIA Reflex and AMD Anti-Lag 2: p2sr_latency_mode "
		    "[client|reflex|boost|anti_lag].",
		    []( const sdk::CCommand& command ) {
			    Config&            config   = g_client.m_config;
			    const setting_id_t reflex   = config.find( LatencyRows::reflex_setting );
			    const setting_id_t anti_lag = config.find( LatencyRows::anti_lag_setting );
			    if( command.ArgC( ) == 2 ) {
				    // a row that isn't offered reads Off and takes nothing else.
				    const auto put = []( setting_id_t row, const char* id ) {
					    Config& rows = g_client.m_config;
					    return std::strcmp( rows.text( row ), id ) == 0 || rows.set_text( row, id );
				    };
				    const std::string mode = command.Arg( 1 );
				    const bool known = mode == "client" || mode == "reflex" || mode == "boost" || mode == "anti_lag";
				    const bool set   = known &&
				                     put( reflex, mode == "reflex"  ? "on"
				                                  : mode == "boost" ? "boost"
				                                                    : "off" ) &&
				                     put( anti_lag, mode == "anti_lag" ? "on" : "off" );
				    if( !set )
					    console_print( "[p2sr] p2sr_latency_mode: %s isn't offered here\n", command.Arg( 1 ) );
			    }
			    // whether each row is on the Video page (its GPU has the path).
			    const auto shown = []( setting_id_t row ) {
				    const setting_info_t* info = g_client.m_config.info( row );
				    return info && settings::SettingsModel::listed( *info ) ? "shown" : "hidden";
			    };
			    console_print( "[p2sr] video_reflex %s (%s), video_anti_lag %s (%s)\n", config.text( reflex ),
			                   shown( reflex ), config.text( anti_lag ), shown( anti_lag ) );
		    } );
		// a Settings row's binds: what the binds its menu adds run.
		client.m_engine.add_command(
		    settings::toggle_command,
		    "Switch a Settings row on or off, as clicking it does: p2sr_setting_toggle <setting>.",
		    []( const sdk::CCommand& command ) {
			    const char* lock =
			        g_client.m_feature_settings.section_lock( g_client.m_config.find( command.Arg( 1 ) ) );
			    if( lock )
				    console_print( "[p2sr] %s: %s: %s\n", settings::toggle_command, command.Arg( 1 ), lock );
			    else if( !g_client.m_settings.toggle( command.Arg( 1 ) ) )
				    console_print( "[p2sr] %s: %s isn't an on/off row that can change now\n", settings::toggle_command,
				                   command.Arg( 1 ) );
		    } );
		// a number's two values: a Settings row, or a game option.
		// the key toggles between them, or holds one while it is down;
		// the engine runs the '-' command with the same words, and the key's
		// code after them, when the key goes up.
		constexpr auto press_value = []( const sdk::CCommand& command ) {
			const char* const name    = command.Arg( 0 );
			const bool        pressed = name[ 0 ] != '-';
			const bool        second  = std::strcmp( name + ( name[ 0 ] == '+' || name[ 0 ] == '-' ? 1 : 0 ),
			                                         settings::hold_second_command + 1 ) == 0;
			const auto        kind    = name[ 0 ] != '+' && name[ 0 ] != '-' ? settings::bind_kind_t::values
			                            : second                             ? settings::bind_kind_t::hold_second
			                                                                 : settings::bind_kind_t::hold_first;
			// a locked row: one line at the press, nothing at the release.
			if( const char* lock =
			        g_client.m_feature_settings.section_lock( g_client.m_config.find( command.Arg( 1 ) ) ) ) {
				if( pressed )
					console_print( "[p2sr] %s: %s: %s\n", name, command.Arg( 1 ), lock );
				return;
			}
			settings::value_pair_t pair;
			if( !settings::parse_value_pair(
			        std::string{ command.Arg( 1 ) } + " " + command.Arg( 2 ) + " " + command.Arg( 3 ), pair ) ||
			    ( !g_client.m_settings.press_value( kind, pair, pressed ) &&
			      !g_client.m_game_options.press_value( kind, pair, pressed ) ) )
				console_print( "[p2sr] %s: %s isn't a number that can change now\n", name, command.Arg( 1 ) );
		};
		client.m_engine.add_command( settings::switch_command,
		                             "Switch a number between two values: p2sr_setting_switch <setting> <a> <b>.",
		                             press_value );
		client.m_engine.add_command(
		    settings::hold_second_command,
		    "Hold a number at its second value while the key is down: +p2sr_setting_second <setting> <a> <b>.",
		    press_value );
		client.m_engine.add_command( settings::hold_second_release,
		                             "Let go of +p2sr_setting_second: the number goes back to its first value.",
		                             press_value );
		client.m_engine.add_command(
		    settings::hold_first_command,
		    "Hold a number at its first value while the key is down: +p2sr_setting_first <setting> <a> <b>.",
		    press_value );
		client.m_engine.add_command( settings::hold_first_release,
		                             "Let go of +p2sr_setting_first: the number goes back to its second value.",
		                             press_value );
		// +p2sr_setting_on/off holds a row while its key is down; the engine
		// runs the '-' command with the same setting when the key goes up. a
		// release that names no row lets go of every hold, so a release typed
		// in the console still ends one.
		constexpr auto hold_setting = []( const sdk::CCommand& command ) {
			const char*        name    = command.Arg( 0 );
			const bool         pressed = name[ 0 ] == '+';
			const auto         kind = std::strcmp( name + 1, settings::hold_on_command + 1 ) == 0 ? settings::hold_t::on
			                                                                                      : settings::hold_t::off;
			const setting_id_t setting = g_client.m_config.find( command.Arg( 1 ) );
			if( !pressed && setting == invalid_setting ) {
				g_client.m_feature_settings.release_holds( );
				console_print( "[p2sr] %s: every held row let go\n", name );
			} else if( const char* lock = g_client.m_feature_settings.section_lock( setting ) ) {
				// a locked row: one line at the press; a hold from
				// before the map keeps until the level ends.
				if( pressed )
					console_print( "[p2sr] %s: %s: %s\n", name, command.Arg( 1 ), lock );
			} else if( !g_client.m_feature_settings.hold( setting, pressed ? kind : settings::hold_t::none ) )
				console_print( "[p2sr] %s: %s isn't an on/off row that can be held\n", name, command.Arg( 1 ) );
			else
				console_print( "[p2sr] %s: %s %s\n", name, command.Arg( 1 ),
				               pressed ? ( kind == settings::hold_t::on ? "held on" : "held off" ) : "let go" );
		};
		client.m_engine.add_command( settings::hold_on_command,
		                             "Hold a Settings row on while the key is down: +p2sr_setting_on <setting>.",
		                             hold_setting );
		client.m_engine.add_command( settings::hold_on_release, "Let go of +p2sr_setting_on.", hold_setting );
		client.m_engine.add_command( settings::hold_off_command,
		                             "Hold a Settings row off while the key is down: +p2sr_setting_off <setting>.",
		                             hold_setting );
		client.m_engine.add_command( settings::hold_off_release, "Let go of +p2sr_setting_off.", hold_setting );
		// a custom action's key; the engine runs the '-' command with
		// the same id, and the key's code after it, when the key goes up.
		constexpr auto custom_action = []( const sdk::CCommand& command ) {
			const char* const name    = command.Arg( 0 );
			const bool        pressed = name[ 0 ] == '+';
			std::uint32_t     id{ };
			const std::string bind = std::string{ custom_actions::press_command } + " " + command.Arg( 1 );
			if( !custom_actions::parse_action_bind( bind.c_str( ), id ) ) {
				console_print( "[p2sr] %s: give an action's number: %s <id>\n", name, custom_actions::press_command );
				return;
			}
			switch( g_client.m_custom_actions.press( id, pressed ) ) {
			case custom_actions::pressed_t::applied:
				console_detail( "[p2sr] custom action %u: set\n", id );
				break;
			case custom_actions::pressed_t::restored:
				console_detail( "[p2sr] custom action %u: put back\n", id );
				break;
			case custom_actions::pressed_t::released:
				console_detail( "[p2sr] custom action %u: let go\n", id );
				break;
			case custom_actions::pressed_t::elsewhere:
				console_detail( "[p2sr] custom action %u: not here (only in...)\n", id );
				break;
			case custom_actions::pressed_t::unknown:
				console_print( "[p2sr] custom action %u: there is no such action\n", id );
				break;
			case custom_actions::pressed_t::nothing:
				break;
			}
		};
		client.m_engine.add_command( custom_actions::press_command,
		                             "Run a custom action, as its key on Controls does: +p2sr_action <id>.",
		                             custom_action );
		client.m_engine.add_command( custom_actions::release_command,
		                             "Let go of +p2sr_action: a held action puts its values back.", custom_action );
		// p2sr_by_place: a row's values by place, as its place editor sets
		// them, for game tests (tests/game/by_place.ps1,
		// setting_conditions.cfg); players use the row's menu.
		client.m_engine.add_command(
		    "p2sr_by_place",
		    "Read or change a Settings row's values by place: p2sr_by_place <setting> [clear | add <place> <value>]; a "
		    "place is cm, coop+orange, @sp_a1_intro3 or cm@map1,map2.",
		    []( const sdk::CCommand& command ) {
			    settings::FeatureSettings&           rows       = g_client.m_feature_settings;
			    const setting_id_t                   setting    = g_client.m_config.find( command.Arg( 1 ) );
			    std::vector< settings::exception_t > exceptions = rows.places( setting );
			    if( std::strcmp( command.Arg( 2 ), "clear" ) == 0 )
				    exceptions.clear( );
			    else if( std::strcmp( command.Arg( 2 ), "add" ) == 0 && command.ArgC( ) >= 5 ) {
				    const std::string entry = std::string{ command.Arg( 1 ) } + "=" + command.Arg( 3 ) + ":" +
				                              command.Arg( 4 );
				    const std::vector< settings::row_places_t > added = settings::parse_places( entry.c_str( ) );
				    if( !added.empty( ) )
					    exceptions.push_back( added.front( ).m_exceptions.front( ) );
			    }
			    if( !rows.placeable( setting ) ||
			        ( command.ArgC( ) >= 3 && !rows.set_places( setting, exceptions ) ) ) {
				    console_print( "[p2sr] by place: %s can't change by place like that\n", command.Arg( 1 ) );
				    return;
			    }
			    const setting_info_t& info = *g_client.m_config.info( setting );
			    std::string           list;
			    char                  item[ 96 ];
			    for( std::size_t index = 0;
			         settings::place_item( rows.places( setting ), info, index, item, sizeof( item ) ); ++index )
				    list += std::string{ index ? " | " : "" } + item;
			    const settings::exception_t* here = rows.holding_here( setting );
			    console_print( "[p2sr] by place: %s is %s, %s; here: %s\n", command.Arg( 1 ),
			                   settings::SettingsModel::value_text( info, g_client.m_config.saved( setting ) ).c_str( ),
			                   list.empty( ) ? "no places" : list.c_str( ),
			                   here ? ( settings::place_label( here->m_place ) + ": " +
			                            settings::SettingsModel::value_text( info, here->m_value ) )
			                              .c_str( )
			                        : "its own value" );
		    } );
		// the practice tools' commands (3.6); each says why when it can't act.
		client.m_engine.add_command(
		    "p2sr_bookmark", "Practice: save or load a bookmark: p2sr_bookmark save|load [1-9].",
		    []( const sdk::CCommand& command ) {
			    g_client.m_practice_tools.bookmark( command.ArgC( ), arguments_of< 3 >( command ).data( ),
			                                        &console_print_line, nullptr );
		    } );
		client.m_engine.add_command(
		    "p2sr_savestate", "Practice: save or load a savestate: p2sr_savestate save|load [1-9].",
		    []( const sdk::CCommand& command ) {
			    g_client.m_practice_tools.savestate( command.ArgC( ), arguments_of< 3 >( command ).data( ),
			                                         &console_print_line, nullptr );
		    } );
		client.m_engine.add_command(
		    "p2sr_noclip", "Practice: noclip on or off: p2sr_noclip [0|1].", []( const sdk::CCommand& command ) {
			    g_client.m_practice_tools.noclip( command.ArgC( ), arguments_of< 2 >( command ).data( ),
			                                      &console_print_line, nullptr );
		    } );
		client.m_engine.add_command( "p2sr_timescale", "Practice: the game's speed: p2sr_timescale <0.1 to 10>.",
		                             []( const sdk::CCommand& command ) {
			                             g_client.m_practice_tools.timescale( command.ArgC( ),
			                                                                  arguments_of< 2 >( command ).data( ),
			                                                                  &console_print_line, nullptr );
		                             } );
		client.m_engine.add_command(
		    "p2sr_segment",
		    "Practice: loop a segment: p2sr_segment bookmarks <a> <b> | splits <name> <name> | again | stop.",
		    []( const sdk::CCommand& command ) {
			    g_client.m_practice_tools.segment( command.ArgC( ), arguments_of< 4 >( command ).data( ),
			                                       &console_print_line, nullptr );
		    } );
		// p2sr_preflight: the pre-run check's lines, for development
		// and the game test (tests/game/preflight.cfg); players open it from
		// the run badge.
		client.m_engine.add_command(
		    "p2sr_preflight",
		    "Print the pre-run check: what keeps an attempt from counting or from showing as verified.",
		    []( const sdk::CCommand& ) { g_client.m_preflight.print( &console_print_line, nullptr ); } );
		// the SAR setup import, for development and the game test.
		client.m_engine.add_command(
		    "p2sr_import_sar",
		    "Import the SAR setup from the cfg folder or another: p2sr_import_sar [plan|apply|undo] [folder].",
		    []( const sdk::CCommand& command ) { g_client.import_command( command.Arg( 1 ), command.Arg( 2 ) ); } );
		// the modpacks' commands, for development and game tests
		// (tests/game/modpacks.cfg); the Modpacks page in Settings does the same.
		client.m_engine.add_command(
		    "p2sr_modpacks", "List the modpacks, their state and what is mounted.",
		    []( const sdk::CCommand& ) { g_client.m_modpacks.print( &console_print_line, nullptr ); } );
		client.m_engine.add_command( "p2sr_modpacks_reload", "Read the modpack folders again and reload what changed.",
		                             []( const sdk::CCommand& ) {
			                             console_print( g_client.m_modpacks.reload( )
			                                                ? "[p2sr] modpacks: reloading\n"
			                                                : "[p2sr] modpacks: off; the list is read again only\n" );
		                             } );
		client.m_engine.add_command(
		    "p2sr_modpacks_enable", "Switch a modpack on or off: p2sr_modpacks_enable <name> <0|1>.",
		    []( const sdk::CCommand& command ) {
			    const bool on = std::strcmp( command.Arg( 2 ), "0" ) != 0;
			    if( g_client.m_modpacks.set_pack_enabled( command.Arg( 1 ), on ) )
				    console_print( "[p2sr] modpacks: %s %s\n", command.Arg( 1 ), on ? "on" : "off" );
			    else
				    console_print( "[p2sr] modpacks: no modpack %s in the list yet (p2sr_modpacks lists them)\n",
				                   command.Arg( 1 ) );
		    } );
		client.m_engine.add_command( "p2sr_modpacks_watch", "Apply changes on their own: p2sr_modpacks_watch <0|1>.",
		                             []( const sdk::CCommand& command ) {
			                             g_client.m_modpacks.set_watch_enabled( std::strcmp( command.Arg( 1 ), "0" ) !=
			                                                                    0 );
			                             console_print( "[p2sr] modpacks: apply changes on their own %s\n",
			                                            g_client.m_modpacks.watch_enabled( ) ? "on" : "off" );
		                             } );
		client.m_engine.add_command(
		    "p2sr_modpacks_move",
		    "Move a modpack up (negative) or down the load order: p2sr_modpacks_move <name> <places>.",
		    []( const sdk::CCommand& command ) {
			    std::int32_t places{ };
			    if( parse_whole( command.Arg( 2 ), places ) &&
			        g_client.m_modpacks.move_pack( command.Arg( 1 ), places ) )
				    console_print( "[p2sr] modpacks: moved %s\n", command.Arg( 1 ) );
			    else
				    console_print( "[p2sr] modpacks: no modpack %s in the list, or no number of places\n",
				                   command.Arg( 1 ) );
		    } );
		// a mounted modpack's manifest as an entry of the approved list,
		// for the maintainers adding one the moderators approved.
		client.m_engine.add_command(
		    "p2sr_modpacks_manifest",
		    "Print a mounted modpack's files and hashes as an approved list entry: p2sr_modpacks_manifest <name>.",
		    []( const sdk::CCommand& command ) {
			    if( !g_client.m_modpacks.print_manifest( command.Arg( 1 ), &console_print_line, nullptr ) )
				    console_print(
				        "[p2sr] modpacks: %s isn't a mounted modpack (switch it on in Practice mode first)\n",
				        command.Arg( 1 ) );
		    } );
		// the Modpacks page over whatever shows, for the game test that clicks
		// its switch through p2sr_ui_probe.
		client.m_engine.add_command( "p2sr_modpacks_page", "Open the Modpacks page.", []( const sdk::CCommand& ) {
			if( !g_client.m_ui.open( modpacks::ModpacksPage::screen_id ) )
				console_print( "[p2sr] modpacks: the Modpacks page isn't there\n" );
		} );
		// p2sr_switch_robot: what the Switch robot bind runs.
		// the view follows the controls: the layout runs again after
		// in_forceuser, both queued in that order.
		client.m_engine.add_command(
		    coop::switch_command, "Solo Co-op: hand the controls to the other robot of a splitscreen coop game.",
		    []( const sdk::CCommand& ) {
			    if( g_client.m_robot_switch.request( ) && g_client.feature_active( feature_t::ss_fullscreen_active ) )
				    g_client.run_command( SplitscreenFullscreen::relayout_command );
		    } );
		// p2sr_restart: what the Restart bind runs, answered by the restart feature.
		client.m_engine.add_command( "p2sr_restart",
		                             "Restart the challenge mode chamber the way the game's own Restart does.",
		                             []( const sdk::CCommand& ) { g_client.request_restart( ); } );
		// p2sr_practice: the practice actions the Controls page binds to keys,
		// each with its slot from Settings and a toast.
		client.m_engine.add_command( "p2sr_practice",
		                             "Practice: a bindable action: p2sr_practice "
		                             "save_bookmark|load_bookmark|save_savestate|load_savestate|noclip|timescale|"
		                             "restart_segment|loop_bookmarks|loop_splits|slot_serial.",
		                             []( const sdk::CCommand& command ) {
			                             if( !g_client.m_practice_tools.action( command.Arg( 1 ) ) )
				                             console_print( "[p2sr] p2sr_practice: no action %s\n", command.Arg( 1 ) );
		                             } );
		// p2sr_viewsnap: the viewsnap binds (next, prev, reset, record, edit), and for the
		// game test status, arm <step> and divide <raw x> <raw y> [...].
		client.m_engine.add_command(
		    "p2sr_viewsnap",
		    "Viewsnaps: a bindable action: p2sr_viewsnap next|prev|reset|record|edit; for tests: status, arm <step>, "
		    "divide <raw x> <raw y> [<raw x> <raw y> ...].",
		    []( const sdk::CCommand& command ) {
			    if( std::strcmp( command.Arg( 1 ), "edit" ) == 0 )
				    g_client.open_viewsnap_editor( );
			    else if( !g_client.m_viewsnaps.action( command.Arg( 1 ) ) )
				    g_client.m_viewsnaps.command(
				        std::min( command.ArgC( ), 2 + 2 * static_cast< int >( viewsnaps::most_divide_reads ) ),
				        arguments_of< 2 + 2 * viewsnaps::most_divide_reads >( command ).data( ), &console_print_line,
				        nullptr );
		    } );
		// p2sr_compare: what the timer's splits compare against
		// (timer_compare); run <row> picks that row of the loaded chamber's
		// Board tab, as its Compare button does.
		client.m_engine.add_command(
		    "p2sr_compare",
		    "Show or pick what the timer's splits compare against: p2sr_compare [pb|best|wr|run [board row]].",
		    []( const sdk::CCommand& command ) {
			    char        line[ 1024 ];
			    const char* map = g_client.m_timer.map( );
			    if( command.ArgC( ) > 2 && std::strcmp( command.Arg( 1 ), "run" ) == 0 ) {
				    std::int32_t row{ };
				    if( !parse_whole( command.Arg( 2 ), row ) || !g_client.m_boards.compare( map, row ) ) {
					    console_print( "[p2sr] compare: no row %s on the board of %s yet (a board not loaded yet is "
					                   "asked for now)\n",
					                   command.Arg( 2 ), map[ 0 ] ? map : "no map" );
					    return;
				    }
			    }
			    if( command.ArgC( ) > 1 &&
			        !timer::compare_command( g_client.m_timer, command.Arg( 1 ), line, sizeof( line ) ) ) {
				    console_print( "%s\n", line );
				    return;
			    }
			    timer::format_comparison( g_client.m_timer, line, sizeof( line ) );
			    console_print( "%s\n", line );
			    if( timer::format_attempt_splits( g_client.m_timer, line, sizeof( line ) ) > 0 )
				    console_print( "%s\n", line );
			    if( timer::format_player_rows( g_client.m_timer, line, sizeof( line ) ) > 0 )
				    console_print( "%s\n", line );
			    if( g_client.m_boards.board_run_status( map, g_client.m_timer.comparison( ), line, sizeof( line ) ) )
				    console_print( "[p2sr] compare: board run %s\n", line );
			    // what the HUD shows of it: the label and target, the time and the delta.
			    console_print( "[p2sr] compare: hud \"%s\" time %s delta %s\n", g_client.m_hud.comparison_text( ),
			                   g_client.m_hud.time_text( ),
			                   g_client.m_hud.delta_text( )[ 0 ] ? g_client.m_hud.delta_text( ) : "none" );
		    } );
		// p2sr_trigger: the trigger editor from the console, and the game test (tests/game/trigger_editor.cfg).
		client.m_engine.add_command( "p2sr_trigger",
		                             "Edit this map's split triggers: p2sr_trigger edit|zone [name]|inputs|pick "
		                             "<n>|rename <name>|action <a>|rotate <deg>|list|save|done|view 0|1.",
		                             []( const sdk::CCommand& command ) {
			                             g_client.m_trigger_tools.command( command.ArgC( ),
			                                                               arguments_of< 3 >( command ).data( ),
			                                                               &console_print_line, nullptr );
		                             } );
		// p2sr_hud_edit [done|cancel|drag x y to_x to_y [free]]: open the HUD
		// layout editor, close the open one keeping or dropping its changes,
		// or drag in it the way the mouse does (screen pixels; free is Alt),
		// or edit another layout (cm, fullgame, practice), switch Edit all
		// layouts or Copy to all layouts, for the game tests
		// (tests/game/hud_editor.cfg, hud_all_layouts.cfg). then its state and
		// every element it measured.
		client.m_engine.add_command(
		    "p2sr_hud_edit",
		    "Open the HUD layout editor, close it, drag in it or edit another layout: p2sr_hud_edit [done|cancel|drag "
		    "<x> <y> <to x> <to y> [free]|layout <cm|fullgame|practice>|all <on|off>|copy].",
		    []( const sdk::CCommand& command ) {
			    hud::HudEditor&  editor = g_client.m_hud_editor;
			    const char*      action = command.ArgC( ) > 1 ? command.Arg( 1 ) : "";
			    std::int32_t     point[ 4 ]{ };
			    hud::layout_id_t picked{ };
			    if( std::strcmp( action, "done" ) == 0 )
				    editor.done( );
			    else if( std::strcmp( action, "cancel" ) == 0 )
				    editor.cancel( );
			    else if( std::strcmp( action, "drag" ) == 0 ) {
				    const bool free  = command.ArgC( ) == 7 && std::strcmp( command.Arg( 6 ), "free" ) == 0;
				    bool       valid = editor.showing( ) && ( command.ArgC( ) == 6 || free );
				    for( int index = 0; index < 4; ++index )
					    valid = valid && parse_whole( command.Arg( 2 + index ), point[ index ] ) && point[ index ] >= 0;
				    if( !valid ) {
					    console_print(
					        "[p2sr] usage: p2sr_hud_edit drag <x> <y> <to x> <to y> [free], with the editor open\n" );
					    return;
				    }
				    editor.press( static_cast< float >( point[ 0 ] ), static_cast< float >( point[ 1 ] ) );
				    editor.move( static_cast< float >( point[ 2 ] ), static_cast< float >( point[ 3 ] ), free );
				    editor.release( static_cast< float >( point[ 2 ] ), static_cast< float >( point[ 3 ] ), free );
			    } else if( std::strcmp( action, "layout" ) == 0 && command.ArgC( ) == 3 &&
			               hud::layout_named( command.Arg( 2 ), picked ) )
				    editor.pick_layout( picked );
			    else if( std::strcmp( action, "all" ) == 0 && command.ArgC( ) == 3 &&
			             ( std::strcmp( command.Arg( 2 ), "on" ) == 0 || std::strcmp( command.Arg( 2 ), "off" ) == 0 ) )
				    editor.set_all_layouts( std::strcmp( command.Arg( 2 ), "on" ) == 0 );
			    else if( std::strcmp( action, "copy" ) == 0 )
				    editor.copy_to_all( );
			    else if( action[ 0 ] ) {
				    console_print( "[p2sr] usage: p2sr_hud_edit [done|cancel|drag <x> <y> <to x> <to y> [free]|layout "
				                   "<cm|fullgame|practice>|all <on|off>|copy]\n" );
				    return;
			    } else if( !g_client.open_hud_editor( ) )
				    console_print( "[p2sr] the HUD layout editor isn't available: see p2sr_status\n" );

			    console_print( "[p2sr] hud editor: %s, %u elements, screen %.0fx%.0f, editing %s%s, in use %s\n",
			                   editor.showing( ) ? "open" : "closed",
			                   static_cast< unsigned >( g_client.m_hud.registry( ).count( ) ), editor.screen_width( ),
			                   editor.screen_height( ), hud::layout_name( editor.layout( ) ),
			                   editor.all_layouts( ) ? " (all layouts)" : "",
			                   hud::layout_name( g_client.m_hud.layout( ) ) );
			    for( std::size_t at = 0; editor.showing( ) && at < editor.item_count( ); ++at ) {
				    const hud::editor_item_t& item   = editor.items( )[ at ];
				    const auto                index  = static_cast< std::size_t >( item.m_index );
				    const hud::layout_t       layout = g_client.m_hud.registry( ).layout( index );
				    console_print( "[p2sr]   %s: %s at %.0f,%.0f %.0fx%.0f, %s %+.4f %+.4f%s\n",
				                   g_client.m_hud.registry( ).element( index )->m_id.c_str( ),
				                   item.m_measured ? "measured" : "not measured", item.m_left, item.m_top, item.m_width,
				                   item.m_height, hud::anchor_name( layout.m_anchor ), layout.m_x, layout.m_y,
				                   item.m_shown ? "" : ", hidden" );
			    }
		    } );
		// p2sr_hud_layout: the HUD layout the mode uses, the one shown, and
		// whether each element shows in it, for the game test
		// (tests/game/hud_layouts.cfg).
		client.m_engine.add_command(
		    "p2sr_hud_layout", "Print the HUD layout in use and which elements it shows.", []( const sdk::CCommand& ) {
			    const hud::HudRegistry& registry = g_client.m_hud.registry( );
			    std::string             elements;
			    for( std::size_t index = 0; index < registry.count( ); ++index )
				    elements += ( index ? ", " : "" ) + registry.element( index )->m_id +
				                ( registry.visible( index ) ? " shown" : " hidden" );
			    console_print( "[p2sr] hud layout: %s (showing %s%s): %s\n",
			                   hud::layout_name( g_client.m_hud.layout( ) ), hud::layout_name( registry.selected( ) ),
			                   registry.switching( ) ? ", switching" : "",
			                   elements.empty( ) ? "no elements" : elements.c_str( ) );
		    } );
		// p2sr_hud_splits: the HUD's splits panel in a line, for the game
		// tests (tests/game/trigger_view.cfg).
		client.m_engine.add_command( "p2sr_hud_splits",
		                             "Print the HUD's splits panel: each split, x when reached, * on the next.",
		                             []( const sdk::CCommand& ) {
			                             char line[ 512 ];
			                             g_client.m_hud.format_splits( line, sizeof( line ) );
			                             console_print( "[p2sr] hud splits: %s\n", line[ 0 ] ? line : "none" );
		                             } );
		// p2sr_hud_values: the HUD's timer, speed and lit keys in a line, then
		// the performance overlay's frame rate and latencies and the
		// position element's axes, for the game tests
		// (tests/game/coop_guest_hud.cfg, #428; hud_latency.cfg; position_eye.cfg).
		client.m_engine.add_command(
		    "p2sr_hud_values",
		    "Print what the HUD shows: shown, time, delta, comparison, speed, the lit keys, the performance overlay's "
		    "numbers and the position.",
		    []( const sdk::CCommand& ) {
			    const hud::Hud&         hud         = g_client.m_hud;
			    const hud::Performance& performance = hud.performance( );
			    char                    keys[ hud::Hud::key_count + 1 ]{ };
			    for( std::size_t index = 0; index < hud::Hud::key_count; ++index )
				    keys[ index ] = hud.key( index ) ? "FLBRJDPS"[ index ] : '-';
			    console_print(
			        "[p2sr] hud values: shown %d, time %s, delta %s, %s, speed %d, keys %s; performance fps %s, input "
			        "to %s %s ms, 1%% high %s ms, render %s ms; position %s %s %s\n",
			        hud.visible( ) ? 1 : 0, hud.time_text( ), hud.delta_text( )[ 0 ] ? hud.delta_text( ) : "none",
			        hud.comparison_text( )[ 0 ] ? hud.comparison_text( ) : "no comparison", hud.speed( ), keys,
			        performance.text( hud::perf_value_t::fps ), performance.row( ).m_to_screen ? "screen" : "present",
			        performance.text( hud::perf_value_t::delay ), performance.text( hud::perf_value_t::delay_high ),
			        performance.row( ).m_render_known ? performance.text( hud::perf_value_t::render ) : "none",
			        hud.readout_text( 0, 0 ), hud.readout_text( 0, 1 ), hud.readout_text( 0, 2 ) );
		    } );
		// p2sr_menu: what the main menu's Continue card and Recent PBs show,
		// for the game tests (tests/game/menu_board_pb.cfg).
		client.m_engine.add_command(
		    "p2sr_menu", "Print the main menu's Continue card and recent PBs.", []( const sdk::CCommand& ) {
			    const menu::menu_view_t& view = g_client.m_menu.view( );
			    std::string              recent;
			    for( std::size_t index = 0; index < view.m_recent_count; ++index )
				    recent += std::string{ index ? ", " : "" } + view.m_recent[ index ].m_name + " " +
				              view.m_recent[ index ].m_time;
			    console_print( "[p2sr] main menu: %s, continue %s, PB %s, WR %s, gap %s; recent PBs: %s\n",
			                   g_client.m_menu.showing( ) ? "open" : "closed",
			                   view.m_has_continue ? view.m_continue_map : "none", view.m_pb, view.m_world_record,
			                   view.m_gap, recent.empty( ) ? "none" : recent.c_str( ) );
		    } );
		// p2sr_pause [entry]: whether the pause menu is open and the game
		// paused; with an entry (resume, restart, settings, exit, quit, hud_layout) the
		// open menu's entry is chosen first, mode flips its Run/Practice
		// switch as Tab does, and chamber <map> takes Select chamber, picks
		// the map in its list and loads it, as a click on each would, for
		// the game tests (tests/game/pause.cfg, hud_layouts.cfg,
		// pause_select_chamber.cfg). gameui_activate opens the menu the way Esc does.
		client.m_engine.add_command(
		    "p2sr_pause",
		    "Show the pause menu's state, or choose an entry of the open one: p2sr_pause "
		    "[resume|restart|settings|exit|quit|hud_layout|mode|chamber <map>].",
		    []( const sdk::CCommand& command ) {
			    const char* const   names[]{ "resume", "restart", "settings", "exit", "quit", "hud_layout" };
			    const char*         name   = command.ArgC( ) > 1 ? command.Arg( 1 ) : "";
			    pause::PauseScreen& screen = g_client.m_pause;
			    if( std::strcmp( name, "mode" ) == 0 && screen.showing( ) )
				    screen.key( ui_key::tab );
			    if( std::strcmp( name, "chamber" ) == 0 && command.ArgC( ) > 2 && screen.showing( ) ) {
				    const char* map = command.Arg( 2 );
				    screen.activate( pause::entry_t::select_chamber );
				    const bool listed = screen.show_chapter( static_cast< std::int32_t >( cm::chapter_of( map ) ) ) &&
				                        screen.pick_chamber( cm::map_index( map ) );
				    console_print( "[p2sr] pause menu: select chamber %s, list %s, %u chambers\n", map,
				                   listed ? "picked it" : "doesn't hold it",
				                   static_cast< unsigned >( screen.chamber_count( ) ) );
				    if( listed )
					    screen.load_chamber( );
				    else
					    screen.key( ui_key::escape );
			    }
			    for( std::size_t entry = 0; name[ 0 ] && entry < sizeof( names ) / sizeof( names[ 0 ] ); ++entry ) {
				    if( std::strcmp( name, names[ entry ] ) == 0 && g_client.m_pause.showing( ) )
					    g_client.m_pause.activate( static_cast< pause::entry_t >( entry ) );
			    }
			    console_print( "[p2sr] pause menu: %s, game %s, game ui %s, takeover %s\n",
			                   g_client.m_pause.showing( ) ? "open" : "closed",
			                   g_client.m_game_state.m_paused ? "paused" : "running",
			                   g_client.m_pause_takeover.game_ui_visible( ) ? "up" : "down",
			                   g_client.m_pause_takeover.hooked( ) ? "hooked" : "not hooked" );
		    } );
		// p2sr_console [open|close|type <text>|submit|filter <text>|select <row> <offset> <row> <offset>|select_input <from> <to>|up|down|select_all|copy|cut|paste <text>]: the
		// client's console's state after the action, for the game test
		// (tests/game/console.cfg). type and submit go through the screen's
		// own input, as typing and Enter do; showconsole opens it the way the
		// console key's bind does.
		client.m_engine.add_command(
		    "p2sr_console",
		    "Show the client's console's state, or act on it: p2sr_console [open|close|type <text>|submit|filter "
		    "<text>|select <row> <offset> <row> <offset>|select_input <from> "
		    "<to>|up|down|tab|shift_tab|select_all|copy|cut|paste <text>].",
		    []( const sdk::CCommand& command ) {
			    console::Console& console = g_client.m_console;
			    const char*       action  = command.ArgC( ) > 1 ? command.Arg( 1 ) : "";
			    std::string       text;
			    for( int index = 2; index < command.ArgC( ); ++index )
				    text += ( index > 2 ? " " : "" ) + std::string{ command.Arg( index ) };
			    if( std::strcmp( action, "open" ) == 0 ) {
				    if( g_client.feature_active( feature_t::console ) )
					    console.open( );
			    } else if( std::strcmp( action, "close" ) == 0 )
				    console.close( );
			    else if( std::strcmp( action, "type" ) == 0 )
				    console.set_input( text.c_str( ) );
			    else if( std::strcmp( action, "submit" ) == 0 )
				    console.submit( );
			    // up, down: the arrow keys in the input line.
			    else if( std::strcmp( action, "up" ) == 0 || std::strcmp( action, "down" ) == 0 )
				    console.key( action[ 0 ] == 'u' ? ui_key::up : ui_key::down, false, false );
			    // tab, shift_tab: Tab and Shift+Tab, the completions in turn.
			    else if( std::strcmp( action, "tab" ) == 0 || std::strcmp( action, "shift_tab" ) == 0 )
				    console.key( ui_key::tab, false, action[ 0 ] == 's' );
			    else if( std::strcmp( action, "filter" ) == 0 )
				    console.set_filter( text.c_str( ) );
			    // select <row> <offset> <row> <offset>: output, as a drag selects it.
			    else if( std::strcmp( action, "select" ) == 0 && command.ArgC( ) == 6 )
				    console.select_output(
				        std::strtoul( command.Arg( 2 ), nullptr, 10 ), std::strtoul( command.Arg( 3 ), nullptr, 10 ),
				        std::strtoul( command.Arg( 4 ), nullptr, 10 ), std::strtoul( command.Arg( 5 ), nullptr, 10 ) );
			    // select_input <from> <to>: part of the input line.
			    else if( std::strcmp( action, "select_input" ) == 0 && command.ArgC( ) == 4 )
				    console.select_input( std::strtoul( command.Arg( 2 ), nullptr, 10 ),
				                          std::strtoul( command.Arg( 3 ), nullptr, 10 ) );
			    // select_all, copy, cut, paste: Ctrl+A, Ctrl+C, Ctrl+X and Ctrl+V.
			    // what copy and cut put on the clipboard is printed, and paste
			    // pastes text; the clipboard gets back the text it held before, so
			    // a test run doesn't leave its own text on the player's clipboard.
			    else if( std::strcmp( action, "select_all" ) == 0 )
				    console.key( ui_key::a, true, false );
			    else if( std::strcmp( action, "copy" ) == 0 || std::strcmp( action, "cut" ) == 0 ||
			             std::strcmp( action, "paste" ) == 0 ) {
				    std::string kept;
				    const bool  had_text = os::paste_text( kept );
				    const bool  paste    = std::strcmp( action, "paste" ) == 0;
				    if( paste )
					    os::copy_text( text.c_str( ) );
				    console.key( paste ? ui_key::v : action[ 1 ] == 'o' ? ui_key::c : ui_key::x, true, false );
				    console.frame( );
				    std::string clipboard;
				    os::paste_text( clipboard );
				    if( !paste ) {
					    for( char& character : clipboard )
						    character = character == '\n' ? '|' : character;
					    console_print( "[p2sr] console clipboard: %s\n", clipboard.c_str( ) );
				    }
				    // a clipboard without text before (empty, or a picture it
				    // can't hold on to) is left empty rather than with the test's text.
				    os::copy_text( had_text ? kept.c_str( ) : "" );
			    }
			    // the state as of the next frame's work, which runs a submitted line.
			    console.frame( );

			    const ConsoleLog* log = g_client.m_engine.console_log( );
			    console_print(
			        "[p2sr] console: %s, game console %s, takeover %s, capture %s (%zu lines), %zu shown, %zu "
			        "suggestions%s%s, %zu history\n",
			        console.showing( ) ? "open" : "closed", g_client.m_engine.console_visible( ) ? "visible" : "hidden",
			        g_client.m_console_takeover.hooked( ) ? "hooked" : "not hooked", log ? "on" : "off",
			        log ? log->count( ) : 0, console.row_count( ), console.suggestion_count( ),
			        console.suggestion_count( ) ? ", first " : "",
			        console.suggestion_count( ) ? console.suggestions( )[ 0 ].m_name : "", console.history_size( ) );
			    // the three newest shown lines, oldest first; the state line above isn't among them yet.
			    for( std::size_t index = console.row_count( ) < 3 ? console.row_count( ) : 3; index > 0; --index )
				    console_print( "[p2sr] console line: %s\n", console.rows( )[ index - 1 ].m_text );
			    // the input line with its selection in brackets.
			    std::size_t       start{ };
			    std::size_t       end{ };
			    const std::string input    = console.input( );
			    const bool        selected = console.input_selection( start, end );
			    console_print( "[p2sr] console input: %s%s%s%s%s\n", input.substr( 0, start ).c_str( ),
			                   selected ? "[" : "", input.substr( start, end - start ).c_str( ), selected ? "]" : "",
			                   input.substr( end ).c_str( ) );
		    } );
		// p2sr_chat [open|open_team|close|type <text>|key <text>|submit|select <row> <offset> <row> <offset>|select_input <from> <to>|select_all|copy|cut|paste <text>]:
		// the client's chat's state after the action, for the game test
		// (tests/game/chat.cfg). type puts the line's text, key types text at
		// the caret as typing does, submit is Enter; open and open_team open
		// the box as the say and say_team binds do. copy, cut and paste work
		// as in p2sr_console: what reached the clipboard is printed and the
		// clipboard gets back what it held.
		client.m_engine.add_command(
		    "p2sr_chat",
		    "Show the client's chat's state, or act on it: p2sr_chat [open|open_team|close|type <text>|key "
		    "<text>|submit|select <row> <offset> <row> <offset>|select_input <from> <to>|select_all|copy|cut|paste "
		    "<text>].",
		    []( const sdk::CCommand& command ) {
			    chat::Chat& chat   = g_client.m_chat;
			    const char* action = command.ArgC( ) > 1 ? command.Arg( 1 ) : "";
			    std::string text;
			    for( int index = 2; index < command.ArgC( ); ++index )
				    text += ( index > 2 ? " " : "" ) + std::string{ command.Arg( index ) };
			    if( std::strcmp( action, "open" ) == 0 || std::strcmp( action, "open_team" ) == 0 ) {
				    chat.open( action[ 4 ] == '_' );
			    } else if( std::strcmp( action, "close" ) == 0 )
				    chat.close( );
			    else if( std::strcmp( action, "type" ) == 0 )
				    chat.set_input( text.c_str( ) );
			    else if( std::strcmp( action, "key" ) == 0 ) {
				    chat.key( 0, false, false );
				    chat.text( text.c_str( ) );
			    } else if( std::strcmp( action, "submit" ) == 0 )
				    chat.submit( );
			    else if( std::strcmp( action, "select" ) == 0 && command.ArgC( ) == 6 )
				    chat.select_history(
				        std::strtoul( command.Arg( 2 ), nullptr, 10 ), std::strtoul( command.Arg( 3 ), nullptr, 10 ),
				        std::strtoul( command.Arg( 4 ), nullptr, 10 ), std::strtoul( command.Arg( 5 ), nullptr, 10 ) );
			    else if( std::strcmp( action, "select_input" ) == 0 && command.ArgC( ) == 4 )
				    chat.select_input( std::strtoul( command.Arg( 2 ), nullptr, 10 ),
				                       std::strtoul( command.Arg( 3 ), nullptr, 10 ) );
			    else if( std::strcmp( action, "select_all" ) == 0 )
				    chat.key( ui_key::a, true, false );
			    else if( std::strcmp( action, "copy" ) == 0 || std::strcmp( action, "cut" ) == 0 ||
			             std::strcmp( action, "paste" ) == 0 ) {
				    std::string kept;
				    const bool  had_text = os::paste_text( kept );
				    const bool  paste    = std::strcmp( action, "paste" ) == 0;
				    if( paste )
					    os::copy_text( text.c_str( ) );
				    chat.key( paste ? ui_key::v : action[ 1 ] == 'o' ? ui_key::c : ui_key::x, true, false );
				    chat.frame( );
				    std::string clipboard;
				    os::paste_text( clipboard );
				    if( !paste ) {
					    for( char& character : clipboard )
						    character = character == '\n' ? '|' : character;
					    console_print( "[p2sr] chat clipboard: %s\n", clipboard.c_str( ) );
				    }
				    os::copy_text( had_text ? kept.c_str( ) : "" );
			    }
			    chat.frame( );

			    console_print( "[p2sr] chat: box %s%s, takeover %s, %zu kept, %zu in the feed, %llu shown, %llu by the "
			                   "game's filters, %llu client renames, %llu SAR sync, %llu to the game's feed\n",
			                   chat.showing( ) ? "open" : "closed", chat.showing( ) && chat.team( ) ? " (team)" : "",
			                   g_client.m_chat_takeover.hooked( ) ? "hooked" : "not hooked", chat.history( ).size( ),
			                   chat.feed_count( ),
			                   static_cast< unsigned long long >( chat.judged( chat::verdict_t::shown ) ),
			                   static_cast< unsigned long long >( chat.judged( chat::verdict_t::game_filter ) ),
			                   static_cast< unsigned long long >( chat.judged( chat::verdict_t::client_rename ) ),
			                   static_cast< unsigned long long >( chat.judged( chat::verdict_t::sar_sync ) ),
			                   static_cast< unsigned long long >( g_client.m_chat_takeover.stock_lines( ) ) );
			    // the three newest kept lines, oldest first, with who sent them.
			    const chat::History& history = chat.history( );
			    for( std::size_t index = history.size( ) > 3 ? history.size( ) - 3 : 0; index < history.size( );
			         ++index )
				    console_print( "[p2sr] chat line: player %d: %s\n", history.at( index ).m_player,
				                   history.at( index ).m_text );
			    // the newest line each reason kept out.
			    for( const chat::verdict_t verdict :
			         { chat::verdict_t::game_filter, chat::verdict_t::client_rename, chat::verdict_t::sar_sync } ) {
				    if( chat.last_kept_out( verdict )[ 0 ] )
					    console_print( "[p2sr] chat kept out (%s): %s\n", chat::verdict_name( verdict ),
					                   chat.last_kept_out( verdict ) );
			    }
			    for( const std::string& line : chat.sent( ) )
				    console_print( "[p2sr] chat sent: %s\n", line.c_str( ) );
			    std::size_t       start{ };
			    std::size_t       end{ };
			    const std::string input    = chat.input( );
			    const bool        selected = chat.input_selection( start, end );
			    console_print( "[p2sr] chat input: %s%s%s%s%s\n", input.substr( 0, start ).c_str( ),
			                   selected ? "[" : "", input.substr( start, end - start ).c_str( ), selected ? "]" : "",
			                   input.substr( end ).c_str( ) );
		    } );
		// p2sr_coop_lobby [open [map]|close|leave|start]: the coop lobby's
		// state; with an action, the lobby screen's own first (open hosts the
		// chamber; close keeps the session), for the game tests
		// (tests/game/coop_lobby.cfg, coop_partner_left.cfg).
		client.m_engine.add_command(
		    "p2sr_coop_lobby",
		    "Show the coop lobby's state, or act on it: p2sr_coop_lobby [open [map]|close|leave|start].",
		    []( const sdk::CCommand& command ) {
			    const char* action = command.ArgC( ) > 1 ? command.Arg( 1 ) : "";
			    if( std::strcmp( action, "open" ) == 0 ) {
				    const bool opened = g_client.feature_active( feature_t::coop_lobby ) &&
				                        g_client.m_coop_lobby.open( command.ArgC( ) > 2 ? command.Arg( 2 ) : nullptr );
				    console_print( opened ? "[p2sr] coop lobby: open\n" : "[p2sr] coop lobby: couldn't open\n" );
			    } else if( std::strcmp( action, "close" ) == 0 ) {
				    g_client.m_coop_lobby.close( );
			    } else if( std::strcmp( action, "leave" ) == 0 ) {
				    g_client.m_coop_lobby.leave( );
			    } else if( std::strcmp( action, "start" ) == 0 ) {
				    console_print( g_client.m_coop_lobby.primary( ) ? "[p2sr] coop lobby: started\n"
				                                                    : "[p2sr] coop lobby: couldn't start\n" );
			    }
			    g_client.m_match_lobby.print_status(
			        []( void*, const char* line ) { console_print( "[p2sr] %s\n", line ); }, nullptr );
			    // the invite list: how many friends it lists and how many show their picture.
			    const coop_lobby::CoopLobbyScreen& lobby = g_client.m_coop_lobby;
			    unsigned                           pictures{ };
			    for( std::size_t row = 0; row < lobby.friend_count( ); ++row )
				    pictures += lobby.friend_avatar( row )[ 0 ] ? 1u : 0u;
			    console_print( "[p2sr] coop lobby invite list: %u friends, %u with a picture\n",
			                   static_cast< unsigned >( lobby.friend_count( ) ), pictures );
			    console_print( "[p2sr] coop lobby screen: %s%s\n", lobby.showing( ) ? "open" : "closed",
			                   lobby.returning( ) ? ", on the way back" : "" );
			    lobby.print_status( []( void*, const char* line ) { console_print( "%s\n", line ); }, nullptr );
		    } );
		// p2sr_coop_swap_host: the pause menu's Swap host entry as a bindable
		// command: both players press it, and the swap starts once
		// both have; pressed again while waiting, it withdraws.
		client.m_engine.add_command(
		    "p2sr_coop_swap_host",
		    "Coop: press Swap host (the swap starts once both players pressed it; again to withdraw).",
		    []( const sdk::CCommand& ) {
			    coop::HostSwap& swap = g_client.m_host_swap;
			    const char*     why  = swap.unavailable( );
			    if( swap.phase( ) == coop::swap_phase_t::idle && why[ 0 ] ) {
				    console_print( "[p2sr] Swap host isn't offered: %s\n", why );
				    return;
			    }
			    if( !swap.act( ) ) {
				    console_print( "[p2sr] Swap host: a swap is already under way\n" );
				    return;
			    }
			    coop::swap_view_t view{ };
			    swap.view( view );
			    console_print( "[p2sr] %s: %s\n", view.m_title, view.m_note );
		    } );
	}

}
