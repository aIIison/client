#include "boards/roles.h"
#include "config.h"
#include "display_format.h"
#include "fake_game/test_client.h"
#include "leaderboard_test_support.h"
#include "menus/player_card.h"
#include "private_member.h"
#include "rank_colour.h"
#include "test_support.h"
#include "tests.h"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

// the main menu's player card: rank colours, roles, and both sites' recorded answers as the card's text.
namespace p2sr::tests {
	namespace {
		speedrun::Boards menu::PlayerCard::* g_speedrun{ };
	}

	template struct private_member_t< g_speedrun, &menu::PlayerCard::m_speedrun >;

	namespace {
		// the boards' website on a dark background: the stops of its scale, places between them, and beyond it.
		bool test_rank_colours( ) {
			struct place_t {
				std::int32_t m_rank;
				const char*  m_colour;
			};

			const place_t places[]{
			    { 1, "#D980FF" },
			    { 2, "#AE8EF2" },
			    { 10, "#6699FF" },
			    { 13, "#698EDC" },
			    { 20, "#7EA97A" },
			    { 29, "#92AA7C" },
			    { 50, "#ECB28A" },
			    { 200, "#E09E82" },
			    { 500, "#C78075" },
			    { 501, "#BCBCBC" },
			};

			for( const place_t& place : places ) {
				char colour[ 10 ];
				format_hex_colour( rank_colour( place.m_rank ), colour_format_t::rgb, colour, sizeof( colour ) );

				if( !text_is( colour, place.m_colour ) ) {
					std::printf( "  place %d is %s, not %s\n", place.m_rank, colour, place.m_colour );
					return false;
				}
			}

			return true;
		}

		// the points each board asks for, and the higher of two roles.
		bool test_roles( ) {
			using boards::points_board_t;
			using boards::role_for;

			const boards::role_t* expert   = role_for( points_board_t::overall, 15828.0f );
			const boards::role_t* advanced = role_for( points_board_t::single_player, 6999.9f );
			const boards::role_t* pro      = role_for( points_board_t::coop, 8000.0f );
			const boards::role_t* legends  = role_for( points_board_t::overall, 21000.0f );

			// each board's own points.
			const bool roles = expert && text_is( expert->m_name, "Expert" ) && advanced &&
			                   text_is( advanced->m_name, "Advanced" ) && pro && text_is( pro->m_name, "Professional" ) &&
			                   legends && text_is( legends->m_name, "Legends" );

			// overall points below Expert's give none, and neither do a beginner's first.
			const bool none = !role_for( points_board_t::overall, 12499.0f ) &&
			                  !role_for( points_board_t::single_player, 249.0f );

			return roles && none && boards::higher_role( expert, pro ) == pro &&
			       boards::higher_role( pro, expert ) == pro && boards::higher_role( nullptr, expert ) == expert &&
			       !boards::higher_role( nullptr, nullptr );
		}

		// the recorded profile of a player on every board.
		bool test_standing( ) {
			const std::string       body = fixture( "profile_standing.json" );
			leaderboard::standing_t standing{ };

			if( !leaderboard::parse_standing( body.data( ), body.size( ), standing ) )
				return false;

			menu::player_card_view_t view{ };
			menu::fill_standing( &standing, view );

			// who, and Professional for their coop points.
			const bool player = text_is( view.m_name, "Runner" ) && text_is( view.m_role, "Professional" ) &&
			                    text_is( view.m_role_colour, "#73FAFF" );

			// the points in each board's role, and the places.
			const bool overall = text_is( view.m_overall.m_points, "15,828" ) && text_is( view.m_overall.m_rank, "#19" ) &&
			                     text_is( view.m_overall.m_colour, "#CD01EC" );
			const bool single = text_is( view.m_boards[ 0 ].m_points, "7,597" ) &&
			                    text_is( view.m_boards[ 0 ].m_rank, "#29" ) &&
			                    text_is( view.m_boards[ 0 ].m_colour, "#CD01EC" );
			const bool coop = text_is( view.m_boards[ 1 ].m_points, "8,231" ) && text_is( view.m_boards[ 1 ].m_rank, "#13" );
			const bool maps = text_is( view.m_world_records, "16" ) && text_is( view.m_top_ten, "47" ) &&
			                  text_is( view.m_maps, "108 / 108" );

			return player && overall && single && coop && maps;
		}

		// Legends once reached is kept when the points drop; a lower role isn't.
		bool test_kept_role( ) {
			const std::string body{ R"({"coop":{"points":9453.2,"date":"2024-11-16"},"sp":{"points":11716.5}})" };

			leaderboard::standing_t standing{ };
			standing.m_overall.m_points = 20931.0f;

			menu::player_card_view_t view{ };
			menu::fill_standing( &standing, view );
			const bool elite = text_is( view.m_role, "Elite" );

			// a peak below Legends changes nothing.
			standing.m_overall.m_points = 17500.0f;
			standing.m_peak.m_overall   = 20931.0f;
			menu::fill_standing( &standing, view );
			const bool lost = text_is( view.m_role, "Professional" );

			// any board's peak keeps it, and the points have the colour of their own role.
			if( !leaderboard::parse_peak_points( body.data( ), body.size( ), standing.m_peak ) )
				return false;

			menu::fill_standing( &standing, view );
			const bool kept = text_is( view.m_role, "Legends" ) && text_is( view.m_overall.m_colour, "#73FAFF" );

			// a player without points has no peak.
			const bool none = leaderboard::parse_peak_points( "{}", 2, standing.m_peak ) &&
			                  standing.m_peak.m_coop == 0.0f &&
			                  !leaderboard::parse_peak_points( "[]", 2, standing.m_peak );

			return elite && lost && kept && none;
		}

		// a player the boards don't know has an empty profile, and dashes on the card; anything else isn't one.
		bool test_no_standing( ) {
			const std::string       body{ R"({"points":[],"ranks":{}})" };
			leaderboard::standing_t standing{ };

			if( !leaderboard::parse_standing( body.data( ), body.size( ), standing ) || standing.m_maps != 0 )
				return false;

			menu::player_card_view_t view{ };
			menu::fill_standing( &standing, view );
			const bool empty = text_is( view.m_overall.m_points, display::missing_text ) &&
			                   text_is( view.m_overall.m_rank, display::missing_text ) && text_is( view.m_role, "" );

			// before any answer it is the same.
			menu::fill_standing( nullptr, view );

			return empty && text_is( view.m_overall.m_rank, display::missing_text ) &&
			       !leaderboard::parse_standing( "[]", 2, standing ) &&
			       !leaderboard::parse_standing( "{\"points\"", 9, standing );
		}

		// the recorded runs: the client's categories in its order, the faster of two Coop AMC runs, no level run.
		bool test_personal_bests( ) {
			const std::string                        body = fixture( "personal_bests.json", "speedrun" );
			std::vector< speedrun::personal_best_t > bests;

			if( !speedrun::parse_personal_bests( body.data( ), body.size( ), bests ) || bests.size( ) != 5 )
				return false;

			menu::player_card_view_t view{ };
			menu::fill_runs( bests, view );

			// the first two, and the one with two runs.
			const menu::card_run_t& single = view.m_runs[ 0 ];
			const menu::card_run_t& sla    = view.m_runs[ 1 ];
			const menu::card_run_t& amc    = view.m_runs[ 2 ];
			const bool              rows   = view.m_run_count == 5 && text_is( single.m_name, "Single player" ) &&
			                  text_is( single.m_time, "55:53.71" ) && text_is( single.m_rank, "#5" ) &&
			                  text_is( sla.m_category, "sp_sla" ) && text_is( sla.m_rank, "#1" ) &&
			                  text_is( amc.m_name, "Coop AMC" ) && text_is( amc.m_rank, "#14" ) && amc.m_index == 2;

			// a player without a run, and something that isn't an answer.
			const bool none = speedrun::parse_personal_bests( "{\"data\":[]}", 11, bests ) && bests.empty( );

			return rows && none && !speedrun::parse_personal_bests( "{}", 2, bests );
		}

		bool test_speedrun_names( ) {
			const bool names = speedrun::valid_user_name( "Runner_1.x-y" ) && !speedrun::valid_user_name( "" ) &&
			                   !speedrun::valid_user_name( "a/b" ) && !speedrun::valid_user_name( "two words" ) &&
			                   !speedrun::valid_user_name( "a?game=b" );

			return names && speedrun::personal_bests_url( "Runner" ) ==
			                    "https://www.speedrun.com/api/v1/users/Runner/personal-bests?game=om1mw4d2";
		}

		// speedrun.com knows one player.
		os::http_response_t known_player( void* requests, const os::http_request_t& request ) {
			++*static_cast< std::atomic_int* >( requests );

			os::http_response_t response;
			response.m_status = os::http_status_t::http_error;
			response.m_code   = 404;

			if( std::strstr( request.m_url, "/users/Runner/" ) ) {
				const std::string body = fixture( "personal_bests.json", "speedrun" );
				request.m_sink( request.m_sink_context, body.data( ), body.size( ) );
				response.m_status = os::http_status_t::ok;
				response.m_code   = 200;
			}

			return response;
		}

		// frames until the card changed.
		bool wait_for_card( menu::PlayerCard& card ) {
			for( int tries = 0; tries < 500; ++tries ) {
				if( card.tick( 0.0f ) )
					return true;

				std::this_thread::sleep_for( std::chrono::milliseconds{ 10 } );
			}

			return false;
		}

		// no name: nothing is asked. a name typed in Settings is looked up once it rests, and its runs show.
		bool test_player_card_name( ) {
			const TempFolder folder{ "player_card" };
			std::atomic_int  requests{ };
			TestClient       client;
			client.set_user_data( folder.path( ) );

			menu::PlayerCard& card   = client.get< menu::PlayerCard >( );
			Config&           config = client.config( );
			( card.*g_speedrun ).set_transport( &known_player, &requests );

			if( !client.start< menu::PlayerCard >( ) )
				return false;

			card.refresh( 1000 );
			const bool invited = std::strstr( card.runs_note( ), "Add your speedrun.com name" ) && !card.tick( 5.0f );

			// half typed, then whole.
			const setting_id_t name = config.find( speedrun::name_setting );
			config.set_text( name, "Run" );
			card.tick( 0.0f );
			const bool half = card.tick( 0.6f );
			config.set_text( name, "Runner" );
			card.tick( 0.0f );
			const bool early = card.tick( 0.6f );
			const bool asked = card.tick( 0.6f ) && wait_for_card( card );
			const bool shown = card.view( ).m_run_count == 5 && card.runs_note( )[ 0 ] == '\0';

			// opened again soon after, nothing is asked; a name nobody has says so.
			card.refresh( 1060 );
			const bool once = requests == 1;
			config.set_text( name, "Nobody" );
			card.refresh( 1070 );
			const bool unknown = wait_for_card( card ) && card.view( ).m_run_count == 0 &&
			                     text_is( card.runs_note( ), "speedrun.com has no player called Nobody." );

			return invited && !half && !early && asked && shown && once && unknown;
		}

		bool test_points_text( ) {
			char small[ 16 ];
			char large[ 16 ];
			display::format_points( 999.4f, small, sizeof( small ) );
			display::format_points( 21000.6f, large, sizeof( large ) );

			return text_is( small, "999" ) && text_is( large, "21,001" );
		}

		constexpr test_t tests[]{
		    { "rank colours", test_rank_colours },
		    { "board roles", test_roles },
		    { "player card standing", test_standing },
		    { "player card kept role", test_kept_role },
		    { "player card no standing", test_no_standing },
		    { "player card runs", test_personal_bests },
		    { "speedrun names", test_speedrun_names },
		    { "player card name", test_player_card_name },
		    { "points text", test_points_text },
		};
	}

	const add_tests_t add{ tests };
}
