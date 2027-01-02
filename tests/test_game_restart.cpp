#include "config.h"
#include "config_file.h"
#include "files.h"
#include "loading/instant_launch.h"
#include "loading/resume.h"
#include "test_support.h"
#include "tests.h"

#include <cstddef>
#include <cstring>
#include <filesystem>
#include <string>

// the game starting again by itself: what it goes back to, and whether instant savestates come along.
namespace p2sr::tests {
	namespace {
		game_restart::resume_t full_resume( ) {
			game_restart::resume_t written{ };
			written.m_instant      = true;
			written.m_mode         = run_mode_t::practice;
			written.m_map          = "sp_a1_intro3";
			written.m_challenge    = true;
			written.m_screen       = "practice";
			written.m_chamber      = "sp_a2_\"quote\"";
			written.m_coop         = game_restart::coop_t::splitscreen;
			written.m_test_script  = "C:/tests/after restart.cfg";
			written.m_written      = 1000;
			written.m_players[ 0 ] = { { 1.5f, -2.25f, 3.0f }, { 10.0f, 90.0f, 0.0f }, { 0.0f, 0.0f, -300.125f } };
			written.m_players[ 1 ] = { { -4096.0f, 0.1f, 64.0f }, { -5.0f, 180.0f, 0.0f }, { 200.0f, 0.0f, 0.0f } };
			written.m_player_count = 2;

			return written;
		}

		bool same_vector( const vector_t& a, const vector_t& b ) {
			return a.m_x == b.m_x && a.m_y == b.m_y && a.m_z == b.m_z;
		}

		bool same_players( const game_restart::resume_t& read, const game_restart::resume_t& written ) {
			if( read.m_player_count != 2 )
				return false;

			for( std::size_t index = 0; index < 2; ++index ) {
				const game_restart::player_t& a = read.m_players[ index ];
				const game_restart::player_t& b = written.m_players[ index ];

				if( !same_vector( a.m_position, b.m_position ) || !same_vector( a.m_angles, b.m_angles ) ||
				    !same_vector( a.m_velocity, b.m_velocity ) )
					return false;
			}

			return true;
		}

		// the resume file says the same after a round trip, is used once, and a stale one is ignored.
		bool test_resume_file( ) {
			const TempFolder             temp{ "game_restart" };
			const game_restart::resume_t written = full_resume( );

			// written and taken back.
			game_restart::resume_t read{ };

			if( !game_restart::put( temp.path( ), written ) || !game_restart::take( temp.path( ), 1010, read ) )
				return false;

			const bool same = read.m_instant && read.m_mode == run_mode_t::practice && read.m_map == written.m_map &&
			                  read.m_challenge && read.m_screen == written.m_screen &&
			                  read.m_chamber == written.m_chamber && read.m_coop == game_restart::coop_t::splitscreen &&
			                  read.m_test_script == written.m_test_script && read.m_written == 1000;

			if( !same || !same_players( read, written ) )
				return false;

			// used once: the file is gone.
			const std::string file = std::string{ temp.path( ) } + "/" + game_restart::file_name;

			if( std::filesystem::exists( std::filesystem::u8path( file ) ) ||
			    game_restart::take( temp.path( ), 1010, read ) )
				return false;

			// one from a restart that never started is ignored, and goes too.
			if( !game_restart::put( temp.path( ), written ) ||
			    game_restart::take( temp.path( ), 1000 + game_restart::max_age_seconds + 1, read ) ||
			    game_restart::take( temp.path( ), 1010, read ) )
				return false;

			// junk is refused.
			game_restart::resume_t junk{ };

			return !game_restart::parse( "{}", junk ) && !game_restart::parse( "not json", junk );
		}

		// a restart lands on the map (in Practice at the players' spots), a menu screen, or the main menu with a
		// note for online coop, which one game can't resume.
		bool test_resume_plan( ) {
			game_restart::resume_t at{ };

			// nothing to go back to: the main menu.
			if( game_restart::plan( at ).m_action != game_restart::action_t::main_menu ||
			    game_restart::plan( at ).m_note )
				return false;

			// a known screen opens; an unknown one is the main menu.
			at.m_screen = "challenge_mode";

			if( game_restart::plan( at ).m_action != game_restart::action_t::open_screen )
				return false;

			at.m_screen = "hud_editor";

			if( game_restart::plan( at ).m_action != game_restart::action_t::main_menu )
				return false;

			// a map wins over the screen.
			at.m_map = "sp_a1_intro3";

			if( game_restart::plan( at ).m_action != game_restart::action_t::start_map ||
			    game_restart::plan( at ).m_note || game_restart::plan( at ).m_place )
				return false;

			// runs start the map from its start; Practice goes back to the spot.
			at.m_player_count = 1;

			if( game_restart::plan( at ).m_place )
				return false;

			at.m_mode = run_mode_t::practice;

			if( !game_restart::plan( at ).m_place )
				return false;

			// online coop: the main menu, with a note.
			at.m_coop = game_restart::coop_t::online;

			if( game_restart::plan( at ).m_action != game_restart::action_t::main_menu ||
			    !game_restart::plan( at ).m_note )
				return false;

			// split screen starts the map and places both.
			at.m_coop         = game_restart::coop_t::splitscreen;
			at.m_player_count = 2;

			if( game_restart::plan( at ).m_action != game_restart::action_t::start_map ||
			    !game_restart::plan( at ).m_place || game_restart::plan( at ).m_note )
				return false;

			// without a map it says why.
			at.m_map.clear( );

			return game_restart::plan( at ).m_action == game_restart::action_t::main_menu &&
			       game_restart::plan( at ).m_note &&
			       std::strstr( game_restart::plan( at ).m_note, "Split screen" ) != nullptr;
		}

		// what the launch dialog answers, and how often it was shown.
		int                    asked;
		game_restart::answer_t answer;

		game_restart::answer_t ask_player( ) {
			++asked;

			return answer;
		}

		game_restart::launch_choice_t choose( const std::string& folder, bool test_mode, const char* test_answer,
		                                      game_restart::answer_t given ) {
			answer = given;

			return game_restart::choose_at_boot( folder, test_mode, test_answer, ask_player );
		}

		// an old config file's instant_savestates line goes at the next save, while a mod's line stays.
		bool old_setting_dropped( const char* folder_path ) {
			const std::string folder = folder_path;

			if( !write_file( folder + "/" + config_file_name,
			                 "version = 2\ninstant_savestates = 1\nmod.speedometer.size = 2\n" ) )
				return false;

			{
				Config config;

				if( !config.load( folder_path ) || config.find( "instant_savestates" ) != invalid_setting ||
				    !config.save( ) )
					return false;
			}

			std::string text;

			return read_file( folder + "/" + settings_file_name, text ) &&
			       text.find( "instant_savestates" ) == std::string::npos &&
			       text.find( "mod.speedometer.size = 2" ) != std::string::npos;
		}

		// after a game without them there is no question; after one with them the player's answer counts for that
		// start only.
		bool asks_after_instant_game( const std::string& folder ) {
			// without them.
			asked                                     = 0;
			const game_restart::launch_choice_t quiet = choose( folder, false, "", game_restart::answer_t::with );

			if( quiet.m_instant || quiet.m_asked || asked != 0 || game_restart::ran_with_instant( folder ) )
				return false;

			// with them.
			if( !game_restart::mark_instant( folder, true ) || !game_restart::ran_with_instant( folder ) )
				return false;

			const game_restart::launch_choice_t with    = choose( folder, false, "", game_restart::answer_t::with );
			const game_restart::launch_choice_t without = choose( folder, false, "", game_restart::answer_t::without );
			const game_restart::launch_choice_t none    = choose( folder, false, "", game_restart::answer_t::unavailable );

			return with.m_instant && with.m_asked && !without.m_instant && without.m_asked && !none.m_instant &&
			       none.m_asked && asked == 3 && game_restart::ran_with_instant( folder );
		}

		// a test run's answer stands in for the dialog, and only in a test run.
		bool test_answer_stands_in( const std::string& folder ) {
			asked = 0;

			const game_restart::launch_choice_t test  = choose( folder, true, "with", game_restart::answer_t::without );
			const game_restart::launch_choice_t plain = choose( folder, false, "with",
			                                                    game_restart::answer_t::without );

			return test.m_instant && asked == 1 && !plain.m_instant &&
			       game_restart::parse_answer( "" ) == game_restart::answer_t::unavailable &&
			       std::strstr( game_restart::question_without, "Start for runs" ) == game_restart::question_without;
		}

		// a restart's resume file decides, so a restart never asks.
		bool restart_never_asks( const std::string& folder ) {
			asked = 0;
			game_restart::resume_t into{ };
			into.m_instant = true;
			into.m_written = 1000;

			// with a resume file waiting.
			if( !game_restart::put( folder, into ) ||
			    choose( folder, false, "", game_restart::answer_t::with ).m_asked || asked != 0 )
				return false;

			// and once it is taken and the game ran without them.
			return game_restart::take( folder, 1010, into ) && game_restart::mark_instant( folder, false ) &&
			       !game_restart::ran_with_instant( folder ) &&
			       !choose( folder, false, "", game_restart::answer_t::with ).m_asked && asked == 0;
		}

		// instant savestates last one game: no setting, and the next start asks only after a game with them.
		bool test_instant_launch( ) {
			const TempFolder  temp{ "instant_launch" };
			const std::string folder = temp.path( );

			return old_setting_dropped( temp.path( ) ) && asks_after_instant_game( folder ) &&
			       test_answer_stands_in( folder ) && restart_never_asks( folder );
		}

		constexpr test_t tests[]{
		    { "restart resume file", test_resume_file },
		    { "restart resume plan", test_resume_plan },
		    { "restart instant savestates per launch", test_instant_launch },
		};
	}

	const add_tests_t add{ tests };
}
