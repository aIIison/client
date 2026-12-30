#include "game_restart.h"

#include "boot_screen.h"
#include "bridge/engine_bridge.h"
#include "challenge_mode/cm_screen.h"
#include "client.h"
#include "clock.h"
#include "cm_maps.h"
#include "console.h"
#include "core_start.h"
#include "demos/demos_screen.h"
#include "fullgame/fullgame_screen.h"
#include "game_maps.h"
#include "game_state.h"
#include "menus/game_menu.h"
#include "menus/menu_screen.h"
#include "practice/practice_rows.h"
#include "practice/practice_screen.h"
#include "relaunch.h"
#include "restart_cover.h"
#include "run/instant_restart.h"
#include "run/map_start.h"
#include "run/restart.h"
#include "settings/open_settings.h"
#include "settings/settings_screen.h"
#include "splash.h"
#include "startup_film_client.h"
#include "ui.h"
#include "ui_backend.h"
#include "workshop/workshop_screen.h"

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>
#include <system_error>

namespace p2sr::game_restart {
	namespace {
		// the main menu is up this many frames before the client goes back, so the menus and the engine's own
		// start-up have settled.
		constexpr std::uint32_t resume_delay_frames{ 5 };

		// frames a resumed map has to take its players back.
		constexpr std::uint32_t place_frames{ 60 };

		// how long the way out waits for the switching screen's picture, and for the cover.
		constexpr float picture_seconds{ 1.0f };
		constexpr float cover_seconds{ 3.0f };

		void remove_file( const std::string& path ) {
			std::error_code error;
			std::filesystem::remove( std::filesystem::u8path( path ), error );
		}

		// the map a restart goes back to, once it has loaded, with where each player stands.
		void resume_map( const Client& client, resume_t& resume ) {
			const game_state_t&  state   = client.game_state( );
			const coop_partner_t partner = client.game( ).coop_partner( );
			const bool           split   = partner == coop_partner_t::splitscreen;
			const bool           coop    = state.m_coop_role != coop_role_t::none || partner != coop_partner_t::none;

			// online coop is only named, since one game can't bring it back.
			if( coop && !split ) {
				resume.m_coop = coop_t::online;
				return;
			}

			// which map, and how it was played.
			resume.m_coop      = split ? coop_t::splitscreen : coop_t::none;
			resume.m_map       = state.m_map;
			resume.m_challenge = state.m_challenge_mode;

			// split screen's two come back on the same map.
			const std::size_t players = split ? 2 : 1;

			for( std::size_t index = 0; index < players; ++index ) {
				const player_state_t player =
				    client.game( ).server_player( static_cast< std::int32_t >( index ) );

				if( !player.m_known )
					break;

				resume.m_players[ index ] = { player.m_position, player.m_angles, player.m_velocity };
				resume.m_player_count     = index + 1;
			}
		}

		// or the screen that shows at the main menu, with its chosen chamber.
		void resume_screen( Client& client, resume_t& resume ) {
			const auto& browser  = client.get< cm::CmScreen >( );
			const auto& practice = client.get< practice::PracticeScreen >( );

			if( client.ui( ).showing( settings::SettingsScreen::screen_id ) )
				resume.m_screen = settings::SettingsScreen::screen_id;
			else if( client.get< demos::DemosScreen >( ).showing( ) )
				resume.m_screen = demos::DemosScreen::screen_id;
			else if( practice.showing( ) ) {
				resume.m_screen = practice::PracticeScreen::screen_id;

				if( practice.selected( ) >= 0 )
					resume.m_chamber = game_maps( )[ practice.selected( ) ].m_file;
			}
			else if( client.get< workshop::WorkshopScreen >( ).showing( ) )
				resume.m_screen = workshop::WorkshopScreen::screen_id;
			else if( client.get< fullgame::FullgameScreen >( ).showing( ) )
				resume.m_screen = fullgame::FullgameScreen::screen_id;
			else if( browser.showing( ) ) {
				resume.m_screen = cm::CmScreen::screen_id;

				if( browser.selected( ) >= 0 )
					resume.m_chamber = cm_maps[ browser.selected( ) ].m_file;
			}
		}

		// p2sr_test_restart <runs|instant> [script]: the badge's restart, with the script the next start runs in
		// place of this one's (tests/game/game_restart.ps1).
		void test_restart_command( const sdk::CCommand& command ) {
			const bool instant = std::strcmp( command.Arg( 1 ), "instant" ) == 0;

			if( !instant && std::strcmp( command.Arg( 1 ), "runs" ) != 0 ) {
				console_print( "[p2sr] usage: p2sr_test_restart <runs|instant> [next script]\n" );
				return;
			}

			GameRestart& restart = g_client.get< GameRestart >( );
			restart.set_test_script( command.ArgC( ) >= 3 ? command.Arg( 2 ) : "" );
			restart.restart( instant );
		}
	}

	GameRestart::GameRestart( ) : SelfAdding{ "game_restart", stage_t::menus } {
		after< menu::MenuScreen >( );
	}

	void GameRestart::install( ) {
		if( m_waiting && !events( ).add_listener< frame_event_t >( member_callback< &GameRestart::resume_frame >, this ) )
			fail( "it can't go back where you were: no room for its frame listener" );
	}

	void GameRestart::first_frame( ) {
		if( client( ).test_mode( ) )
			game( ).add_command( "p2sr_test_restart",
			                     "Restart the game for runs or with instant savestates (test mode only): "
			                     "p2sr_test_restart <runs|instant> [next script].",
			                     &test_restart_command );
	}

	void GameRestart::came_from( const resume_t& resume ) {
		m_resume  = resume;
		m_waiting = true;
	}

	// -- the way out --

	bool GameRestart::can_restart( ) const {
		return &client( ) == &g_client && os::can_relaunch( );
	}

	const char* GameRestart::caption( bool instant ) noexcept {
		return instant ? "Enabling instant savestates for practice\xE2\x80\xA6"
		               : "Disabling instant savestates for runs\xE2\x80\xA6";
	}

	bool GameRestart::restart( bool instant ) {
		// one is on its way already.
		if( m_step != step_t::none )
			return true;

		if( !can_restart( ) ) {
			ui( ).toast( "The game can't restart itself here: close it and start it again",
			             toast_t::warning );
			return false;
		}

		// where the player is.
		const game_state_t& state = client( ).game_state( );
		resume_t            resume{ };

		resume.m_instant = instant;
		resume.m_mode    = instant ? run_mode_t::practice : run_mode_t::run;

		if( state.m_map[ 0 ] && !state.m_loading )
			resume_map( client( ), resume );
		else
			resume_screen( client( ), resume );

		if( resume.m_player_count ) {
			const vector_t& first = resume.m_players[ 0 ].m_position;

			early_log( "[p2sr] restart: %u players on %s, the first at %.1f %.1f %.1f",
			           static_cast< unsigned >( resume.m_player_count ), resume.m_map.c_str( ),
			           static_cast< double >( first.m_x ), static_cast< double >( first.m_y ),
			           static_cast< double >( first.m_z ) );
		}

		// keep it for the next start.
		resume.m_test_script = client( ).test_mode( ) ? m_test_script : std::string{ };
		resume.m_written     = unix_time( );

		if( !put( client( ).user_data( ), resume ) ) {
			ui( ).toast( "The game couldn't restart: where you are couldn't be saved in the user data folder",
			             toast_t::warning );
			return false;
		}

		early_log( "[p2sr] restart: switching %s instant savestates", instant ? "to" : "away from" );

		m_instant = instant;
		m_seconds = 0.0f;

		if( !events( ).add_listener< frame_event_t >( member_callback< &GameRestart::switch_frame >, this ) )
			return launch_restart( instant, { } );

		// the startup film goes on from this game to the next.
		if( get< startup_film::StartupFilm >( ).start( caption( instant ) ) ) {
			m_step = step_t::filming;
			return true;
		}

		return open_switching( );
	}

	// without the film the switching screen fades in first; its frame becomes the cover's picture.
	bool GameRestart::open_switching( ) {
		if( get< loading::SwitchingScreen >( ).open( caption( m_instant ) ) ) {
			m_step    = step_t::fading;
			m_seconds = 0.0f;
			return true;
		}

		// without that one the game quits at once.
		get< loading::SwitchingScreen >( ).close( );
		stop_switching( );
		return launch_restart( m_instant, { } );
	}

	// a step that doesn't come within its time goes on without it.
	void GameRestart::switch_frame( const frame_event_t& event ) {
		m_seconds += event.m_frame_time;

		switch( m_step ) {
		case step_t::filming:
			wait_for_splash( );
			return;
		case step_t::fading:
			save_switch_picture( );
			return;
		case step_t::saving:
			start_cover( );
			return;
		case step_t::covering:
			quit_under_cover( );
			return;
		case step_t::none:
			stop_switching( );
			return;
		}
	}

	void GameRestart::wait_for_splash( ) {
		const bool covers = os::splash_covers( );
		if( !covers && !os::splash_plays( ) ) {
			early_log( "[p2sr] restart: the startup film can't play" );
			open_switching( );
			return;
		}

		if( !covers && m_seconds < cover_seconds )
			return;

		early_log( "[p2sr] restart: %s", covers ? "the startup film covers this game" : "no startup film after 3 s" );

		stop_switching( );
		launch_restart( m_instant, { } );
	}

	// once the switching screen is in, its next frame is saved.
	void GameRestart::save_switch_picture( ) {
		if( !get< loading::SwitchingScreen >( ).ready( ) )
			return;

		const std::string folder = client( ).user_data( ) + "/cache";
		std::error_code   error;
		std::filesystem::create_directories( std::filesystem::u8path( folder ), error );

		m_picture = folder + "/restart_cover.bmp";
		UiBackend::instance( ).request_capture( m_picture.c_str( ), 0 );

		// wait for it.
		m_step    = step_t::saving;
		m_seconds = 0.0f;
	}

	// once the picture is saved, the boot step starts and shows it in its cover.
	void GameRestart::start_cover( ) {
		// the capture's text file says the picture is there.
		const std::string report = m_picture + ".txt";
		std::error_code   error;
		const bool        saved = std::filesystem::exists( std::filesystem::u8path( report ), error );

		if( !saved && m_seconds < picture_seconds )
			return;

		remove_file( report );

		early_log( "[p2sr] restart: the switching screen is in%s",
		           saved ? "; its frame is saved for the cover" : ", but its frame wasn't saved: no cover" );

		launch_restart( m_instant, saved ? m_picture : std::string{ } );
	}

	// once the cover shows, this game quits.
	void GameRestart::quit_under_cover( ) {
		if( !os::restart_cover_shown( m_process ) && m_seconds < cover_seconds )
			return;

		early_log( "[p2sr] restart: %s; this game quits",
		           os::restart_cover_shown( m_process ) ? "the cover shows" : "no cover after 3 s" );

		stop_switching( );
		get< menu::GameMenu >( ).quit_game( );
	}

	void GameRestart::stop_switching( ) {
		events( ).remove_listener< frame_event_t >( member_callback< &GameRestart::switch_frame >, this );
	}

	// starts the boot step again; with a picture, its cover shows it.
	bool GameRestart::launch_restart( bool instant, const std::string& picture ) {
		if( !picture.empty( ) )
			os::name_restart_cover( picture, static_cast< float >( loading::switching_percent ) );

		// start it: it waits until this game has closed.
		std::uint32_t process{ };
		std::string   problem;
		const bool    started = os::relaunch_after_exit( process, problem );
		os::allow_restart_cover( started ? process : 0 );

		// it didn't start: this game goes on, and nothing of the restart stays.
		if( !started ) {
			remove_file( client( ).user_data( ) + "/" + file_name );

			if( !picture.empty( ) )
				remove_file( picture );

			stop_switching( );
			m_step = step_t::none;
			get< loading::SwitchingScreen >( ).close( );
			os::close_splash( );
			client( ).run_command( "soundfade 100 0 0 0.2" );
			ui( ).toast( ( "The game couldn't restart: " + problem ).c_str( ), toast_t::warning );
			return false;
		}

		// it did: a startup film goes on over the next game. say so.
		os::hand_over_splash( process );
		early_log( "[p2sr] restart: p2sr (process %u) starts the game again %s instant savestates once this one "
		           "has closed",
		           static_cast< unsigned >( process ), instant ? "with" : "without" );
		console_detail( "[p2sr] restarting the game %s instant savestates\n", instant ? "with" : "without" );

		// no cover to wait for.
		if( picture.empty( ) )
			return get< menu::GameMenu >( ).quit_game( );

		m_process = process;
		m_seconds = 0.0f;
		m_step    = step_t::covering;

		return true;
	}

	// -- the way back --

	// every frame until the main menu has been up for a moment.
	void GameRestart::resume_frame( const frame_event_t& event ) {
		// without the boot screen nothing takes the cover over: it goes at the first frame.
		if( !m_cover_gone ) {
			m_cover_gone = true;

			if( !get< loading::BootScreen >( ).showing( ) )
				os::close_restart_cover( );
		}

		// is there something to go back to, and has the menu settled?
		if( m_waiting ) {
			const game_state_t& state = *event.m_state;

			if( state.m_loading || state.m_map[ 0 ] || !get< menu::MenuScreen >( ).showing( ) )
				return;

			if( ++m_frames < resume_delay_frames )
				return;
		}

		events( ).remove_listener< frame_event_t >( member_callback< &GameRestart::resume_frame >, this );

		if( m_waiting )
			resume( );
	}

	// goes back where the player was.
	void GameRestart::resume( ) {
		m_waiting = false;

		const plan_t plan = game_restart::plan( m_resume );
		client( ).set_mode( m_resume.m_mode );

		// the main menu is there already.
		bool went = true;

		if( plan.m_action == action_t::start_map )
			went = start_resumed_map( plan.m_place );
		else if( plan.m_action == action_t::open_screen )
			went = open_resumed_screen( );

		tell_resumed( plan, went );
	}

	// place: the players go back to their spots.
	bool GameRestart::start_resumed_map( bool place ) {
		const char* map       = m_resume.m_map.c_str( );
		const bool  challenge = m_resume.m_challenge;
		bool        started{ };

		// split screen starts as the menus start it, both players in this game. a run starts the way the menus start
		// one too, through the pre-run check.
		if( m_resume.m_coop == coop_t::splitscreen )
			started = get< map_start::MapStart >( ).start_solo_coop( map, challenge );
		else if( m_resume.m_mode == run_mode_t::run && challenge )
			started = get< map_start::MapStart >( ).play_chamber( map );
		else
			started = get< map_start::MapStart >( ).start_map( map, challenge );

		// Practice goes back to the spot once the map runs.
		if( started && place )
			m_placing = events( ).add_listener< level_start_event_t >(
			    member_callback< &GameRestart::resume_place >, this );

		return started;
	}

	bool GameRestart::open_resumed_screen( ) {
		auto&              browser  = get< cm::CmScreen >( );
		auto&              practice = get< practice::PracticeScreen >( );
		const std::string& screen   = m_resume.m_screen;
		const char*        chamber  = m_resume.m_chamber.c_str( );

		if( screen == settings::SettingsScreen::screen_id )
			return get< settings::OpenSettings >( ).open( );

		if( screen == demos::DemosScreen::screen_id )
			return get< demos::DemosScreen >( ).open( );

		if( screen == practice::PracticeScreen::screen_id )
			return chamber[ 0 ] ? practice.open_at( chamber ) : practice.open( );

		if( screen == workshop::WorkshopScreen::screen_id )
			return get< workshop::WorkshopScreen >( ).open( );

		if( screen == fullgame::FullgameScreen::screen_id )
			return get< fullgame::FullgameScreen >( ).open( );

		// the challenge mode browser.
		if( screen != cm::CmScreen::screen_id || !browser.open( ) )
			return false;

		// the browser goes back to its chamber.
		const std::int32_t index = chamber[ 0 ] ? cm::map_index( chamber ) : -1;

		if( index >= 0 ) {
			browser.select_chapter( cm::chapter_of( chamber ) );
			browser.select_chamber( index );
		}

		return true;
	}

	// says where the game is again: in the log, the console and a toast.
	void GameRestart::tell_resumed( const plan_t& plan, bool went ) {
		const bool  to_map = plan.m_action == action_t::start_map;
		const char* mode   = run_mode_name( client( ).mode( ) );
		const char* where  = "main_menu";

		if( to_map )
			where = m_resume.m_map.c_str( );
		else if( plan.m_action == action_t::open_screen )
			where = m_resume.m_screen.c_str( );

		// the log and the console.
		const bool  split_screen   = m_resume.m_coop == coop_t::splitscreen;
		const char* challenge_note = m_resume.m_challenge ? ", challenge mode" : "";
		const char* split_note     = split_screen ? ", split screen" : "";
		const char* savestates     = get< practice::Savestates >( ).in_this_game( ) ? "on" : "off";
		const char* failed_note    = went ? "" : " (it couldn't be opened)";

		early_log( "[p2sr] restart: resumed %s in %s mode%s%s, instant savestates %s%s", where, mode, challenge_note,
		           split_note, savestates, failed_note );
		console_detail( "[p2sr] restart: back at %s in %s mode\n", where, mode );

		// did it come back?
		if( went ) {
			ui( ).toast( get< practice::Savestates >( ).in_this_game( ) ? "Restarted with instant savestates"
			                                                            : "Restarted for runs: instant savestates are off",
			             toast_t::info );
		}
		else {
			char toast[ 160 ];

			std::snprintf( toast, sizeof( toast ), "Restarted, but %s couldn't be opened again",
			               to_map ? where : "that screen" );
			ui( ).toast( toast, toast_t::warning );
		}

		// what couldn't be brought back.
		if( plan.m_note )
			ui( ).toast( plan.m_note, toast_t::warning );
	}

	// the resumed map runs: in Practice, each player goes back where the restart found them, as soon as the server has
	// run a frame of the map.
	void GameRestart::resume_place( const level_start_event_t& ) {
		events( ).remove_listener< level_start_event_t >( member_callback< &GameRestart::resume_place >, this );
		m_frames = 0;

		m_placing = events( ).add_listener< frame_event_t >( member_callback< &GameRestart::resume_place_frame >, this );
		if( !m_placing )
			ui( ).toast( "Restarted at the map's start: you couldn't be put back where you were",
			             toast_t::warning );
	}

	// one that can't within place_frames stays at the map's start, and the player hears why.
	void GameRestart::resume_place_frame( const frame_event_t& ) {
		// only Practice mode teleports, and only while its feature is on.
		const bool practice = client( ).mode( ) == run_mode_t::practice;
		const bool allowed  = practice && get< practice::Teleports >( ).on( );
		const bool placed   = allowed && place_players( );

		// try again next frame.
		if( allowed && !placed && ++m_frames < place_frames )
			return;

		events( ).remove_listener< frame_event_t >( member_callback< &GameRestart::resume_place_frame >, this );

		m_placing = false;

		// how it went.
		const char* outcome = "the players are back where they were";
		const char* toast{ };

		if( !allowed ) {
			outcome = "the players stay at the map's start: teleports are off";
			toast   = "Restarted at the map's start: teleports are off, so you couldn't be put back where you were";
		}
		else if( !placed ) {
			outcome = "the players couldn't be put back: the server didn't take the teleport";
			toast   = "Restarted, but the game couldn't put you back where you were: you're at the map's start";
		}

		const vector_t& first = m_resume.m_players[ 0 ].m_position;

		early_log( "[p2sr] restart: %s (the first at %.1f %.1f %.1f)", outcome, static_cast< double >( first.m_x ),
		           static_cast< double >( first.m_y ), static_cast< double >( first.m_z ) );

		if( toast )
			ui( ).toast( toast, toast_t::warning );
	}

	// with the engine's teleport that bookmarks use; false when the server didn't take one.
	bool GameRestart::place_players( ) {
		get< instant_restart::InstantRestart >( ).player_placed( );

		for( std::size_t index = 0; index < m_resume.m_player_count; ++index ) {
			const player_t& player = m_resume.m_players[ index ];

			if( !game( ).teleport( static_cast< std::int32_t >( index ), &player.m_position,
			                       &player.m_angles, &player.m_velocity ) )
				return false;
		}

		return true;
	}
}
