#include "boards/boards.h"
#include "callback.h"
#include "clock.h"
#include "config.h"
#include "events.h"
#include "fake_game/fake_display.h"
#include "fake_game/test_client.h"
#include "fake_object.h"
#include "full_run_demos.h"
#include "game_maps.h"
#include "leaderboard.h"
#include "match_lobby.h"
#include "menus/menu_screen.h"
#include "menus/pause_screen.h"
#include "partner_session/partner_session.h"
#include "partner_sets/partner_sets.h"
#include "practice/practice_screen.h"
#include "private_member.h"
#include "recorded_partner/recorded_partner.h"
#include "run/map_start.h"
#include "run/timer.h"
#include "screen_input.h"
#include "shown.h"
#include "takeover/takeover.h"
#include "test_demo_files.h"
#include "test_support.h"
#include "tests.h"
#include "text.h"

#include <array>
#include <chrono>
#include <cstdio>
#include <initializer_list>
#include <optional>
#include <string>
#include <thread>
#include <vector>

// the Practice screen: its rows, its starts, and the cards of its recorded partner and its takeover.
namespace p2sr::tests {
	using practice::PracticeScreen;
	using recorded_partner::RecordedPartner;
	using takeover::Takeover;

	namespace {
		// -- what nothing says from outside --

		std::array< practice::map_row_t, practice::max_rows > PracticeScreen::* g_rows{ };
		std::size_t PracticeScreen::* g_row_count{ };
		char ( PracticeScreen::*g_partner_time )[ 16 ]{ };
		practice::TakeoverCard PracticeScreen::* g_takeover_card{ };
		practice::card_row_t practice::TakeoverTimeline::* g_point_row{ };
		char ( practice::TakeoverTimeline::*g_since )[ 128 ]{ };
		bool map_start::MapStart::* g_in_challenge_mode{ };
		bool pause::PauseScreen::* g_menu_up{ };
		sdk::IMatchFramework* MatchLobby::* g_framework{ };
		partner_sets::list_t partner_sets::PartnerSets::* g_sets_list{ };
		takeover::ChamberRun* Takeover::* g_taken_over{ };
	}

	template struct private_member_t< g_rows, &PracticeScreen::m_rows >;
	template struct private_member_t< g_row_count, &PracticeScreen::m_row_count >;
	template struct private_member_t< g_partner_time, &PracticeScreen::m_partner_time >;
	template struct private_member_t< g_takeover_card, &PracticeScreen::m_takeover >;
	template struct private_member_t< g_point_row, &practice::TakeoverTimeline::m_row >;
	template struct private_member_t< g_since, &practice::TakeoverTimeline::m_since >;
	template struct private_member_t< g_in_challenge_mode, &map_start::MapStart::m_challenge >;
	template struct private_member_t< g_menu_up, &pause::PauseScreen::m_open >;
	template struct private_member_t< g_framework, &MatchLobby::m_framework >;
	template struct private_member_t< g_sets_list, &partner_sets::PartnerSets::m_list >;
	template struct private_member_t< g_taken_over, &Takeover::m_run >;

	namespace {
		// the map as the screen selects it; -1 for one it doesn't have.
		std::int32_t map_index( const char* file ) {
			std::size_t  chapter{ };
			std::int32_t index{ };

			return practice::find_map( file, chapter, index ) ? index : -1;
		}

		// rows per chapter, numbered; a map's chapter and index.
		bool test_practice_rows( ) {
			practice::map_row_t rows[ practice::max_rows ]{ };

			// the chapters hold every map but the two coop hubs, Tube Ride and Long Fall. a search doesn't find those.
			const std::size_t total = practice::build_rows( 0, cm::chapter_count, "", rows, practice::max_rows );
			bool              left  = total == game_map_count - 4;

			for( const char* file : { "mp_coop_lobby_2", "mp_coop_lobby_3", "sp_a2_bts6", "sp_a3_00" } )
				left = left && map_index( file ) == -1;

			for( const char* name : { "hub", "tube ride", "long fall" } )
				left = left && practice::build_rows( 0, cm::chapter_count, name, rows, practice::max_rows ) == 0;

			// so the calibration course is followed by the first chamber.
			practice::build_rows( 9, 10, "", rows, practice::max_rows );
			const bool course = text_is( rows[ 0 ].m_file, "mp_coop_start" ) && text_is( rows[ 1 ].m_number, "02" ) &&
			                    text_is( rows[ 1 ].m_file, "mp_coop_doors" );

			// chapter 5 ends with the core; chapter 1 is numbered.
			const std::size_t five = practice::build_rows( 4, 5, "", rows, practice::max_rows );
			const bool        core = five > 1 && text_is( rows[ five - 2 ].m_file, "sp_a2_bts5" ) &&
			                  text_is( rows[ five - 1 ].m_file, "sp_a2_core" );
			const std::size_t first    = practice::build_rows( 0, 1, "", rows, practice::max_rows );
			const bool        numbered = first > 1 && text_is( rows[ 0 ].m_number, "01" ) &&
			                      text_is( rows[ 1 ].m_number, "02" ) && text_is( rows[ 0 ].m_file, "sp_a1_intro1" );

			// a map is found by name.
			std::size_t  chapter{ };
			std::int32_t index{ };
			const bool   found = practice::find_map( "mp_coop_doors", chapter, index ) && chapter == 9 &&
			                   game_maps( )[ index ].m_file == std::string{ "mp_coop_doors" } &&
			                   !practice::find_map( "nope", chapter, index ) &&
			                   !practice::find_map( nullptr, chapter, index );

			return left && course && core && numbered && found;
		}

		// -- the runs --

		constexpr const char* doors{ "mp_coop_doors" };
		constexpr const char* after_doors{ "mp_coop_race_2" };

		// the demos of a world record: no demo, the two robots', and one that can't be had.
		constexpr std::int64_t no_demo{ 0 };
		constexpr std::int64_t blue_demo{ 1 };
		constexpr std::int64_t orange_demo{ 2 };
		constexpr std::int64_t lost_demo{ 3 };

		// five seconds of walking along x, into the zones of write_walk_set at 91 and 191.
		constexpr std::int32_t run_ticks{ 300 };

		std::string long_run( const char* map ) {
			std::vector< std::uint8_t > bytes = demo_bytes( map, run_ticks );

			for( std::int32_t tick = 0; tick <= run_ticks; ++tick ) {
				const vector_t position{ static_cast< float >( tick ), 0.0f, 0.0f };

				add_server_packet( bytes, tick, static_cast< std::uint32_t >( 500 + tick ), position );
				add_tick_command( bytes, tick, 501 + tick );
			}

			add_frame( bytes, sdk::dem_stop, run_ticks );
			return std::string( bytes.begin( ), bytes.end( ) );
		}

		// what isn't in the boards' cache can't be had.
		os::http_response_t no_network( void*, const os::http_request_t& ) {
			return { };
		}

		// -- the screen --

		// the Practice screen at the main menu, with what starts its chambers.
		struct screen_rig_t {
			TempFolder       m_folder{ "practice_screen" };
			full_run_demos_t m_full_run;
			fake_object_t    m_matchmaking;
			TestClient       m_client;
			FakeDisplay      m_display{ m_client.client( ) };
			FakeGame&        m_game{ m_client.game( ) };
			Config&          m_config{ m_client.config( ) };
			PracticeScreen&  m_screen{ m_client.get< PracticeScreen >( ) };
			RecordedPartner& m_partner{ m_client.get< RecordedPartner >( ) };
			Takeover&        m_takeover{ m_client.get< Takeover >( ) };

			bool start( ) {
				m_client.set_user_data( m_folder.path( ) );
				m_client.get< Leaderboard >( ).set_transport( &no_network, nullptr );

				return m_client.start< menu::MenuScreen, map_start::MapStart, Leaderboard, boards::Boards, timer::Timer,
				                       RecordedPartner, Takeover, PracticeScreen >( );
			}

			// -- what it shows --

			bool shows( const char* value, const std::string& text ) const {
				return shown( PracticeScreen::screen_id, value ) == text;
			}

			// that chapter, with that chamber selected.
			bool at( std::size_t chapter, const char* map ) const {
				return shows( "chapter", std::to_string( chapter ) ) && shows( "selected", std::to_string( map_index( map ) ) );
			}

			// the same, once it does: what it waits for is read on other threads.
			bool comes( const char* value, const std::string& text ) {
				for( int tries = 0; tries < 5000 && !shows( value, text ); ++tries ) {
					std::this_thread::sleep_for( std::chrono::milliseconds( 1 ) );
					m_client.frame( );
				}

				return shows( value, text );
			}

			std::size_t row_count( ) const {
				return m_screen.*g_row_count;
			}

			const practice::map_row_t& row( std::size_t index ) const {
				return ( m_screen.*g_rows )[ index ];
			}

			const char* text( const char* setting ) const {
				return m_config.text( m_config.find( setting ) );
			}

			void set_text( const char* setting, const char* text ) {
				m_config.set_text( m_config.find( setting ), text );
			}

			bool toggle( const char* setting ) const {
				return m_config.toggle( m_config.find( setting ) );
			}

			// -- what it does --

			void press( std::initializer_list< std::int32_t > keys ) {
				for( const std::int32_t key : keys )
					m_screen.key( key );
			}

			// the map, in whatever chapter it is.
			void select( const char* map ) {
				std::size_t  chapter{ };
				std::int32_t index{ };
				practice::find_map( map, chapter, index );

				m_screen.select_chapter( chapter );
				m_screen.select_map( index );
			}

			// the client starts again: what the player chose is all it has of before.
			bool start_again( ) {
				m_screen.remove( );
				return m_client.start< PracticeScreen >( );
			}

			// the level on its way since the last look, as in "mp_coop_doors cm as blue"; "" for none. its partner and its
			// takeover end here, so that nothing of them is left for the next one.
			std::string started( ) {
				std::string level;

				for( const std::string& line : m_game.m_commands ) {
					if( line.find( "map " ) != std::string::npos || line.find( "changelevel " ) != std::string::npos )
						level += line.substr( line.rfind( ' ' ) + 1 );
				}

				m_game.m_commands.clear( );
				if( level.empty( ) )
					return level;

				if( m_client.get< map_start::MapStart >( ).*g_in_challenge_mode )
					level += " cm";

				if( m_partner.session( ) )
					level += m_partner.player_robot( ) == robot_t::orange ? " as orange" : " as blue";

				if( m_partner.full_run( ) )
					level += " in the full run";

				if( m_takeover.running( ) )
					level += " taken over";

				m_client.get< partner_session::PartnerSession >( ).stop( );
				m_partner.stop( );
				m_takeover.stop( );

				return level;
			}

			// -- the game --

			// it is paused in that map: alone, or in Solo Co-op.
			void pause_in( const char* map ) {
				const bool coop = cm::coop_map( map );

				m_game.enter( map );
				m_game.m_state.m_splitscreen = coop;
				m_game.m_state.m_coop_role   = coop ? coop_role_t::host : coop_role_t::none;
				m_game.m_partner             = coop ? coop_partner_t::splitscreen : coop_partner_t::none;
				set_paused( true );
			}

			void set_paused( bool paused ) {
				m_client.get< pause::PauseScreen >( ).*g_menu_up = paused;
			}

			// -- the runs --

			// in the boards' cache.
			void put_demo( std::int64_t demo, const std::string& bytes ) {
				put_file( m_folder.file( "cache/demos/board_" ) + std::to_string( demo ) + ".dem", bytes );
			}

			// the chamber's world record: its demo, or blue's and orange's.
			void put_record( const char* map, std::int64_t demo, std::int64_t orange = no_demo ) {
				const bool coop = cm::coop_map( map );

				leaderboard::board_entry_t run{ };
				run.m_score                  = run_ticks * 100 / 60;
				run.m_rank                   = 1;
				run.m_runner_count           = coop ? 2 : 1;
				run.m_roles                  = coop;
				run.m_runners[ 0 ].m_demo_id = demo;
				run.m_runners[ 1 ].m_demo_id = orange;
				copy_text( run.m_runners[ 0 ].m_name, "a" );
				copy_text( run.m_runners[ 1 ].m_name, "b" );

				m_client.get< boards::Boards >( ).set_board( map, { run }, board_status_t::ok,
				                                             leaderboard::source_t::new_boards, unix_time( ) );
			}

			// the full run, of which only Doors isn't downloaded. it starts where no match session could save what is played.
			bool add_full_run( ) {
				m_matchmaking.m_table[ 12 ]                = reinterpret_cast< void* >( &note0< 12 > );
				m_client.get< MatchLobby >( ).*g_framework = reinterpret_cast< sdk::IMatchFramework* >( &m_matchmaking );
				m_game.m_marks_unsaved                     = true;

				auto& sets        = m_client.get< partner_sets::PartnerSets >( );
				sets.*g_sets_list = m_full_run.list( m_folder.path( ), 1 );
				sets.set_transport( member_callback< &full_run_demos_t::get >, &m_full_run );

				return m_client.start< partner_sets::PartnerSets, partner_session::PartnerSession >( );
			}
		};

		// the Challenge mode switch starts maps in challenge mode, and is kept: the next start of the client has it on.
		bool challenge_switch_is_kept( screen_rig_t& rig ) {
			rig.m_screen.set_challenge( true );
			const bool cm = rig.toggle( PracticeScreen::challenge_setting ) && rig.m_screen.start_map( "sp_a1_intro3" ) &&
			                rig.started( ) == "sp_a1_intro3 cm";

			const bool kept = rig.start_again( ) && rig.shows( "challenge", "1" );

			rig.m_screen.set_challenge( false );
			const bool off = !rig.toggle( PracticeScreen::challenge_setting ) && rig.m_screen.start_map( "sp_a1_intro4" ) &&
			                 rig.started( ) == "sp_a1_intro4";

			return cm && kept && off;
		}

		// it opens at the last map, keys move through it, Enter starts it in
		// practice, in challenge mode by default, and remembers it; no frame while closed.
		bool test_practice_screen( ) {
			screen_rig_t rig;
			if( !rig.start( ) )
				return false;

			PracticeScreen&   screen = rig.m_screen;
			const Ui&         ui     = rig.m_client.ui( );
			const Events&     events = rig.m_client.events( );
			const std::size_t others = events.listener_count( event_t::frame );

			// the Challenge mode switch is on until the player turns it off.
			const bool fresh = rig.shows( "challenge", "1" );
			screen.set_challenge( false );

			// it opens at the last map.
			rig.set_text( PracticeScreen::last_map_setting, "sp_a2_bts5" );
			const bool opened = screen.open( ) && ui.showing( PracticeScreen::screen_id ) && rig.at( 4, "sp_a2_bts5" ) &&
			                    events.listener_count( event_t::frame ) == others + 1;
			screen.close( );
			const bool closed = !ui.showing( PracticeScreen::screen_id ) && events.listener_count( event_t::frame ) == others;

			// Right: the next chapter's first map; Down and Up; Enter starts it.
			screen.open( );
			screen.key( ui_key::right );
			const bool next = rig.at( 5, "sp_a3_01" );
			rig.press( { ui_key::down, ui_key::down, ui_key::up, ui_key::enter } );
			const bool started = rig.started( ) == "sp_a3_03" && text_is( rig.text( PracticeScreen::last_map_setting ), "sp_a3_03" );

			// coop courses are there too; Escape closes it.
			screen.select_chapter( 9 );
			const bool coop = rig.row_count( ) > 0 && text_is( rig.row( 0 ).m_file, "mp_coop_start" );
			screen.key( ui_key::escape );
			const bool escaped = !screen.showing( ) && events.listener_count( event_t::frame ) == others;

			// the console's start selects the map, open or not.
			const bool console = screen.start_map( doors ) && rig.at( 9, doors ) && !screen.start_map( "nope" ) &&
			                     rig.started( ) == doors;

			const bool kept = challenge_switch_is_kept( rig );

			if( !fresh || !opened || !closed || !next || !started || !coop || !escaped || !console || !kept )
				std::printf( "    practice screen: fresh %d opened %d closed %d next %d started %d coop %d escaped %d console %d "
				             "kept %d\n",
				             fresh, opened, closed, next, started, coop, escaped, console, kept );

			return fresh && opened && closed && next && started && coop && escaped && console && kept;
		}

		// a session started here comes back at its chamber: open_at selects the map, an unknown one keeps the last.
		bool test_practice_return( ) {
			screen_rig_t rig;
			if( !rig.start( ) )
				return false;

			PracticeScreen& screen = rig.m_screen;
			rig.set_text( PracticeScreen::last_map_setting, "sp_a1_intro3" );

			// open at once.
			const bool at = screen.open_at( "sp_a2_bts5" ) && rig.at( 4, "sp_a2_bts5" );
			screen.close( );

			// closing remembered the map it showed, so an unknown map opens there.
			const bool unknown = screen.open_at( "my_workshop_map" ) && rig.at( 4, "sp_a2_bts5" ) &&
			                     text_is( rig.text( PracticeScreen::last_map_setting ), "sp_a2_bts5" );
			screen.close( );

			return at && unknown && rig.m_game.m_commands.empty( );
		}

		// a search lists every chapter's maps, over a paused map only its own kind's, and ends with a chapter or as the
		// screen opens again.
		bool test_practice_search( ) {
			screen_rig_t rig;
			if( !rig.start( ) || !rig.m_screen.open_at( "sp_a1_intro3" ) )
				return false;

			PracticeScreen& screen = rig.m_screen;

			// one of chapter 5, picked at once, with its place in that chapter.
			screen.search( "neurotoxin SAB" );
			const bool one = rig.row_count( ) == 1 && rig.at( 0, "sp_a2_bts5" ) && text_is( rig.row( 0 ).m_number, "03" );

			// ten single player chambers and three of coop's. Down goes through them, Enter starts one.
			screen.search( "laser" );
			const bool both = rig.row_count( ) == 13 && rig.at( 0, "sp_a2_laser_intro" ) &&
			                  text_is( rig.row( 12 ).m_file, "mp_coop_tbeam_laser_1" );
			rig.press( { ui_key::down, ui_key::enter } );
			const bool started = rig.started( ) == "sp_a2_laser_stairs cm";

			// nothing found: no chamber, and no start.
			screen.search( "no such chamber" );
			screen.key( ui_key::enter );
			const bool none = rig.row_count( ) == 0 && rig.shows( "selected", "-1" ) && rig.m_game.m_commands.empty( );

			// the chapter it was at ends it.
			screen.select_chapter( 0 );
			const bool chapter = rig.row_count( ) > 1 && rig.at( 0, "sp_a1_intro1" );

			// so does opening again.
			screen.search( "laser" );
			screen.close( );
			const bool again = screen.open_at( "sp_a1_intro3" ) && rig.at( 0, "sp_a1_intro3" );
			screen.close( );

			// over a coop map, coop's three.
			screen.open_over_map( doors, true, false );
			screen.search( "laser" );
			const bool coop = rig.row_count( ) == 3 && rig.at( 9, "mp_coop_laser_2" );

			if( !one || !both || !started || !none || !chapter || !again || !coop )
				std::printf( "    practice search: one %d both %d started %d none %d chapter %d again %d coop %d\n", one, both,
				             started, none, chapter, again, coop );

			return one && both && started && none && chapter && again && coop;
		}

		// the demo's states as the card words them.
		bool demo_states_worded( ) {
			using recorded_partner::demo_state_t;

			return text_is( practice::demo_text( demo_state_t::no_demo, robot_t::blue ),
			                "No demo of the blue robot" ) &&
			       text_is( practice::demo_text( demo_state_t::failed, robot_t::orange ), "Couldn't be downloaded" ) &&
			       text_is( practice::demo_text( demo_state_t::unknown, robot_t::orange ), "Waiting for the board" );
		}

		// the partner is picked by default and Enter starts with it; a failed demo takes the choice back until Retry
		// download asks again, and the next start of the client remembers it.
		bool start_choice_follows_demo( screen_rig_t& rig ) {
			PracticeScreen& screen = rig.m_screen;

			screen.key( ui_key::enter );
			const bool with_partner = rig.shows( "with_partner", "1" ) && rig.started( ) == "mp_coop_doors cm as orange";

			rig.put_record( doors, lost_demo, lost_demo );
			const bool failed = rig.comes( "partner_demo", "Couldn't be downloaded" ) && rig.shows( "with_partner", "0" ) &&
			                    !screen.set_start_partner( true );

			screen.download_partner( );
			const bool retried = rig.shows( "partner_demo", "Downloading" ) && screen.set_start_partner( true );

			const bool kept = rig.start_again( ) && screen.open_at( doors ) && rig.shows( "with_partner", "1" );

			if( !with_partner || !failed || !retried || !kept )
				std::printf( "    practice partner choice: with %d failed %d retried %d kept %d\n", with_partner, failed,
				             retried, kept );

			return with_partner && failed && retried && kept;
		}

		// on a coop map the card shows the partner's run, its time and its demo, You play sets the robot, and the demo is
		// shown again as its download goes.
		bool test_practice_partner_card( ) {
			// the record's orange half can't be had.
			screen_rig_t rig;
			rig.put_demo( blue_demo, robot_demo( 0, 100, doors ) );
			if( !rig.start( ) )
				return false;

			PracticeScreen& screen = rig.m_screen;
			rig.put_record( doors, blue_demo, lost_demo );

			// a single-player map asks nothing.
			rig.set_text( PracticeScreen::last_map_setting, "sp_a1_intro3" );
			const bool single = screen.open( ) && rig.shows( "partner", "0" ) && rig.shows( "partner_runners", "" );

			// Doors: the WR's partner, downloading.
			const bool starts = screen.start_map( doors, true ) && rig.started( ) == "mp_coop_doors cm as blue" &&
			                    rig.shows( "partner_runners", "a & b (WR)" ) && rig.shows( "partner_time", "5.00" ) &&
			                    rig.shows( "partner_demo", "Downloading" );

			// You play Orange: asked again, for the other robot, whose demo is there.
			screen.set_player_robot( robot_t::orange );
			const bool orange = rig.m_partner.player_robot( ) == robot_t::orange && rig.shows( "player_orange", "1" ) &&
			                    rig.comes( "partner_demo", "Ready" );

			// frames ask again only once the boards have something new.
			copy_text( screen.*g_partner_time, "kept" );
			rig.m_client.frame( );
			const bool idle = rig.shows( "partner_time", "kept" );
			rig.put_record( doors, blue_demo, lost_demo );
			rig.m_client.frame( );
			const bool again = rig.shows( "partner_time", "5.00" ) && rig.shows( "partner_demo", "Ready" );

			const bool choice = start_choice_follows_demo( rig );
			const bool words  = demo_states_worded( );

			if( !single || !starts || !orange || !idle || !again || !choice || !words )
				std::printf( "    practice partner card: single %d starts %d orange %d idle %d again %d choice %d words %d\n",
				             single, starts, orange, idle, again, choice, words );

			return single && starts && orange && idle && again && choice && words;
		}

		// the Takeover block by its keys: the start with it and remembered, the point and the lead-in, all in the
		// shared settings. Start takes over as the map loads, and starts nothing while the run can't be played.
		bool test_practice_takeover( ) {
			constexpr const char* chamber{ "sp_a1_intro3" };

			screen_rig_t rig;
			rig.put_demo( blue_demo, long_run( chamber ) );
			write_walk_set( rig.m_folder.path( ), chamber );
			if( !rig.start( ) )
				return false;

			PracticeScreen&    screen  = rig.m_screen;
			const setting_id_t lead_in = rig.m_config.find( takeover::lead_in_setting );
			rig.put_record( chamber, blue_demo );
			rig.m_config.set_decimal( lead_in, 5.0f );
			screen.open_at( chamber );

			// from the beginning first; T takes over, but not without challenge mode.
			screen.set_challenge( false );
			screen.key( ui_key::t );
			const bool needs_challenge = rig.shows( "take_over", "0" );
			screen.set_challenge( true );
			const bool off = rig.shows( "take_over", "0" ) && screen.start( ) && rig.started( ) == "sp_a1_intro3 cm";
			screen.key( ui_key::t );
			const bool on = rig.shows( "take_over", "1" ) && rig.toggle( practice::TakeoverCard::start_setting ) &&
			                rig.comes( "takeover_demo", "Ready" );

			// from its middle back to what happened before, on by a tick, and the last thing stays the last.
			const bool middle = rig.m_takeover.point( ) == 135 && rig.shows( "takeover_since", "0.73 s after Door" );
			screen.key( ui_key::page_up );
			const bool door = rig.m_takeover.point( ) == 91 && rig.shows( "takeover_since", "Door" );
			screen.key( ui_key::period );
			const bool picked = middle && door && rig.m_takeover.point( ) == 92 &&
			                    rig.shows( "takeover_since", "0.01 s after Door" );
			rig.press( { ui_key::page_down, ui_key::page_down } );
			const bool exit = rig.m_takeover.point( ) == 191 && rig.shows( "takeover_since", "Exit" );

			// the lead-in goes around.
			screen.key( ui_key::l );
			const bool shortest = rig.m_config.decimal( lead_in ) == 0.0f;
			screen.key( ui_key::l );
			const bool longer = rig.m_config.decimal( lead_in ) == 0.1f &&
			                    ( screen.*g_takeover_card ).lead_in( ).row( ).m_number == 0.1f;

			const bool started = screen.start( ) && rig.started( ) == "sp_a1_intro3 cm taken over";

			// its download failed: nothing starts, and D tries again.
			rig.put_record( chamber, lost_demo );
			const bool refused = rig.comes( "takeover_demo", "Couldn't be downloaded" ) && !screen.start( ) &&
			                     rig.m_game.m_commands.empty( );
			screen.key( ui_key::d );
			const bool retried = rig.shows( "takeover_demo", "Downloading" );

			const bool point = picked && exit;
			const bool lasts = shortest && longer;
			if( !needs_challenge || !off || !on || !point || !lasts || !started || !refused || !retried )
				std::printf( "    practice takeover: challenge %d off %d on %d point %d %d %d %d lead-in %d %d start %d %d %d\n",
				             needs_challenge, off, on, middle, door, picked, exit, shortest, longer, started, refused, retried );

			return needs_challenge && off && on && point && lasts && started && refused && retried;
		}

		// the timeline's numbers: what its controls do with the point, and what it says of one.
		bool test_takeover_timeline( ) {
			practice::TakeoverTimeline timeline;
			takeover::run_timeline_t   run{ 600, 570, { }, { }, {} };
			run.m_points.push_back( { 126, 126, takeover::point_kind_t::pickup, "Cube" } );

			const practice::card_row_t& row   = timeline.*g_point_row;
			const char* const           since = timeline.*g_since;

			// 4.75 into it: - and + go to the next tenth, Alt by one tick, and nothing goes past the ends.
			timeline.show( run, 285, 60 );
			const bool steps = timeline.stepped( 1.0 ) == 288 && timeline.stepped( -1.0 ) == 282 && timeline.stepped( 0.1 ) == 286 &&
			                   timeline.stepped( 100.0 ) == 570 && timeline.stepped( -100.0 ) == 0;

			const bool places = timeline.at( 0.5f ) == 300 && timeline.at( 1.0f ) == 570 && timeline.at( 0.0f ) == 0;
			const bool typed  = timeline.typed( "3.5" ) == 210 && timeline.typed( "0:03.50" ) == 210 && timeline.typed( "99" ) == 570 &&
			                   timeline.typed( "-4" ) == 0 && timeline.typed( "soon" ) == 285;
			const bool says = text_is( row.m_value, "4.75" ) && text_is( since, "2.65 s after Cube" );

			// back to the cube, from there to the start, and on to it again.
			const bool back = timeline.jumped( -1 ) == 126 && timeline.jumped( 1 ) == 285;
			timeline.show( run, 126, 60 );
			const bool start = timeline.jumped( -1 ) == 0;
			timeline.show( run, 60, 60 );
			const bool before = text_is( since, "1.00 s after the start" );
			timeline.show( run, 0, 60 );
			const bool whole = text_is( since, "The whole run plays" ) && timeline.jumped( 1 ) == 126;

			if( !steps || !places || !typed || !says || !back || !start || !before || !whole )
				std::printf( "    takeover timeline: steps %d places %d typed %d says %d back %d start %d before %d whole %d\n",
				             steps, places, typed, says, back, start, before, whole );

			return steps && places && typed && says && back && start && before && whole;
		}

		// with the Challenge mode switch off the partner is the full run's. while that can't start the map starts alone,
		// and the remembered choice comes back with the partner.
		bool test_practice_full_run_partner( ) {
			screen_rig_t rig;
			if( !rig.start( ) || !rig.add_full_run( ) )
				return false;

			PracticeScreen& screen = rig.m_screen;
			rig.put_record( doors, lost_demo, lost_demo );

			// on, as it is at first: with the WR's partner, then alone or with them, as chosen.
			const bool first = screen.open_at( doors ) && screen.start( ) && rig.started( ) == "mp_coop_doors cm as blue";
			const bool alone = screen.set_start_partner( false ) && screen.start( ) && rig.started( ) == "mp_coop_doors cm";
			const bool on    = first && alone && screen.set_start_partner( true ) && screen.start( ) &&
			                rig.started( ) == "mp_coop_doors cm as blue";

			// off, and not all of its demos are here: alone, until D has them downloaded.
			screen.set_challenge( false );
			const bool missing = rig.comes( "download_offered", "1" ) && rig.shows( "with_partner", "0" ) &&
			                     !screen.set_start_partner( true ) && screen.start( ) && rig.started( ) == doors;
			screen.key( ui_key::d );
			const bool here = missing && rig.comes( "partner_demo", "Ready" ) && rig.shows( "with_partner", "1" );
			screen.key( ui_key::d );
			const bool once = here && rig.shows( "partner_demo", "Ready" );

			// the same choice as before, out of challenge mode.
			const bool full = screen.start( ) && rig.started( ) == "mp_coop_doors as blue in the full run" &&
			                  rig.shows( "partner_runners", "Led_Astray & Rattlery" );
			const bool story = screen.set_start_partner( false ) && screen.start( ) && rig.started( ) == doors;
			const bool off   = full && story && screen.set_start_partner( true ) && rig.shows( "challenge", "0" );

			// a chamber it can't start in: alone there, and the partner again in the next.
			rig.select( "mp_coop_separation_1" );
			screen.key( ui_key::p );
			const bool elsewhere = rig.shows( "with_partner", "0" ) && screen.start( ) &&
			                       rig.started( ) == "mp_coop_separation_1" && rig.m_partner.player_robot( ) != robot_t::orange;
			rig.select( doors );
			const bool back = rig.shows( "with_partner", "1" );

			if( !on || !once || !off || !elsewhere || !back )
				std::printf( "    practice full run partner: on %d missing %d here %d once %d full %d story %d elsewhere %d back %d\n",
				             on, missing, here, once, full, story, elsewhere, back );

			return on && once && off && elsewhere && back;
		}

		// what Enter starts on Doors in a new player's Practice screen, once the card says this of the partner's demo.
		// the record's orange half has that demo; without one the board isn't known.
		std::string first_start( const char* says, std::optional< std::int64_t > orange = { } ) {
			screen_rig_t rig;
			rig.put_demo( orange_demo, robot_demo( 1, 100, doors ) );
			if( !rig.start( ) )
				return "not in";

			if( orange )
				rig.put_record( doors, blue_demo, *orange );

			if( !rig.m_screen.open_at( doors ) || !rig.comes( "partner_demo", says ) )
				return "not open";

			rig.m_screen.key( ui_key::enter );
			return rig.started( );
		}

		// the same with a partner online: none is offered.
		std::string first_start_online( ) {
			screen_rig_t rig;
			rig.m_game.m_state.m_coop_role = coop_role_t::host;
			rig.m_game.m_partner           = coop_partner_t::stock;

			if( !rig.start( ) || !rig.m_screen.open_at( doors ) || !rig.shows( "partner", "0" ) )
				return "not open";

			rig.m_screen.key( ui_key::enter );
			return rig.started( );
		}

		// a coop chamber starts with the recorded partner by default, also while its demo is on its way; without a
		// demo, or with a partner online, it starts without one.
		bool test_practice_partner_default( ) {
			const char* const with_partner = "mp_coop_doors cm as blue";
			const char* const alone        = "mp_coop_doors cm";

			const bool unknown     = first_start( "Waiting for the board" ) == with_partner;
			const bool downloading = first_start( "Downloading", orange_demo ) == with_partner;
			const bool ready       = first_start( "Ready", orange_demo ) == with_partner;
			const bool none        = first_start( "No demo of the orange robot", no_demo ) == alone;
			const bool failed      = first_start( "Couldn't be downloaded", lost_demo ) == alone;
			const bool online      = first_start_online( ) == alone;

			if( !unknown || !downloading || !ready || !none || !failed || !online )
				std::printf( "    practice partner by default: unknown %d downloading %d ready %d none %d failed %d online %d\n",
				             unknown, downloading, ready, none, failed, online );

			return unknown && downloading && ready && none && failed && online;
		}

		// over the pause menu it shows the session's chamber and choices. what is changed there touches the partner in
		// play only once a chamber starts.
		bool test_practice_over_map( ) {
			// the next chamber's record, and a full run that goes through it.
			screen_rig_t rig;
			rig.put_demo( blue_demo, long_run( after_doors ) );
			rig.put_demo( orange_demo, long_run( after_doors ) );
			if( !rig.start( ) || !rig.add_full_run( ) )
				return false;

			rig.put_record( after_doors, blue_demo, orange_demo );

			// the player left the Practice screen's switches off, and its last map elsewhere, and plays Orange in Doors.
			PracticeScreen&   screen  = rig.m_screen;
			RecordedPartner&  partner = rig.m_partner;
			const char* const last    = PracticeScreen::last_map_setting;
			const char* const timing  = recorded_partner::timing_setting;
			rig.set_text( last, "sp_a1_intro3" );
			rig.set_text( timing, "strict" );
			rig.m_config.set_toggle( rig.m_config.find( PracticeScreen::with_partner_setting ), false );
			partner.set_player_robot( robot_t::orange );
			rig.pause_in( doors );

			// it opens at the chamber, as it is played.
			const bool opened = screen.open_over_map( doors, true, true ) && rig.at( 9, doors ) &&
			                    rig.shows( "with_partner", "1" ) && rig.shows( "player_orange", "1" ) &&
			                    rig.shows( "take_over", "0" );

			// other choices, and Escape: nothing changed.
			rig.press( { ui_key::p, ui_key::e, ui_key::tab, ui_key::down, ui_key::escape } );
			const bool left = !screen.showing( ) && partner.player_robot( ) == robot_t::orange &&
			                  rig.m_game.m_commands.empty( ) && text_is( rig.text( timing ), "strict" ) &&
			                  text_is( rig.text( last ), "sp_a1_intro3" ) &&
			                  !rig.toggle( PracticeScreen::with_partner_setting );

			// it starts the next chamber as chosen, and then without the partner.
			screen.open_over_map( doors, true, true );
			rig.press( { ui_key::p, ui_key::e, ui_key::down, ui_key::enter } );
			const bool started = rig.started( ) == "mp_coop_race_2 cm as blue" && text_is( rig.text( timing ), "adaptive" ) &&
			                     text_is( rig.text( last ), after_doors );
			rig.press( { ui_key::tab, ui_key::enter } );
			const bool alone = rig.started( ) == "mp_coop_race_2 cm";

			// single player chapters aren't offered there, by the arrow keys either.
			screen.select_chapter( 0 );
			screen.key( ui_key::left );
			const bool coop_only = rig.shows( "chapter", "9" );

			// nor the courses over a single player map, whose next one starts out of challenge mode as it is played.
			screen.key( ui_key::escape );
			rig.pause_in( "sp_a1_intro3" );
			screen.open_over_map( "sp_a1_intro3", false, false );
			screen.select_chapter( 9 );
			rig.press( { ui_key::down, ui_key::enter } );
			const bool single = coop_only && rig.shows( "chapter", "0" ) && rig.started( ) == "sp_a1_intro4";

			// a map without a chamber opens at the first of its kind, wherever the player was last.
			screen.key( ui_key::escape );
			rig.pause_in( "mp_coop_lobby_3" );
			screen.open_over_map( "mp_coop_lobby_3", false, false );
			const bool hub = rig.shows( "chapter", "9" );

			// the main menu has them all.
			screen.key( ui_key::escape );
			rig.m_game.leave( );
			screen.open( );
			screen.select_chapter( 0 );
			const bool both = rig.shows( "chapter", "0" );

			// a full run goes on from the next chamber, with its partner.
			screen.key( ui_key::escape );
			rig.pause_in( doors );
			screen.open_over_map( doors, false, true );
			screen.key( ui_key::down );
			const bool ready = rig.comes( "partner_demo", "Ready" );
			screen.key( ui_key::enter );
			const bool full_run = ready && rig.started( ) == "mp_coop_race_2 as blue in the full run";

			// the next chamber can start with a takeover, for the robot chosen here.
			screen.key( ui_key::escape );
			partner.set_player_robot( robot_t::orange );
			screen.open_over_map( doors, true, true );
			rig.press( { ui_key::t, ui_key::p, ui_key::down } );
			const bool read = rig.comes( "takeover_demo", "Ready" );
			screen.key( ui_key::enter );
			const takeover::robots_t robots     = ( rig.m_takeover.*g_taken_over )->robots( );
			const bool               takes_over = read && robots.m_slot == 0 && !robots.m_both &&
			                        rig.started( ) == "mp_coop_race_2 cm as blue taken over";

			// it stays while the map is paused, and goes with the pause.
			rig.m_client.frame( );
			const bool stays = screen.showing( );
			rig.set_paused( false );
			rig.m_client.frame( );
			const bool goes = !screen.showing( );

			if( !opened || !left || !started || !alone || !single || !hub || !both || !full_run || !takes_over || !stays || !goes )
				std::printf( "    practice over a map: opened %d left %d started %d alone %d single %d hub %d both %d full run %d %d "
				             "takes over %d %d stays %d goes %d\n",
				             opened, left, started, alone, single, hub, both, ready, full_run, read, takes_over, stays, goes );

			return opened && left && started && alone && single && hub && both && full_run && takes_over && stays && goes;
		}

		constexpr test_t tests[]{
		    { "practice rows", test_practice_rows },
		    { "practice screen", test_practice_screen },
		    { "practice screen return to its chamber", test_practice_return },
		    { "practice screen search", test_practice_search },
		    { "practice screen partner card", test_practice_partner_card },
		    { "practice screen takeover", test_practice_takeover },
		    { "practice screen takeover timeline", test_takeover_timeline },
		    { "practice partner of the full run", test_practice_full_run_partner },
		    { "practice partner by default", test_practice_partner_default },
		    { "practice screen over a map", test_practice_over_map },
		};
	}

	const add_tests_t add{ tests };
}
