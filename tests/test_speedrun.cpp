#include "http.h"
#include "fullgame/speedrun_board.h"
#include "fullgame/speedrun_boards.h"
#include "test_support.h"
#include "tests.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <mutex>
#include <string>
#include <system_error>
#include <thread>
#include <vector>

namespace p2sr::tests {
	namespace {
		using speedrun::board_url;
		using speedrun::Boards;
		using speedrun::invalid_request;
		using speedrun::parse_board;
		using speedrun::parse_run;
		using speedrun::request_id_t;
		using speedrun::result_t;
		using speedrun::run_t;
		using speedrun::run_url;
		using speedrun::runner_t;
		using speedrun::status_t;

		// recorded speedrun.com answers (2026-12-19), cut to a few runs.
		std::string fixture( const char* name ) {
			return read_text( fixture_path( ( std::string{ "fixtures/speedrun/" } + name ).c_str( ) ) );
		}

		bool runner_is( const runner_t& runner, const char* name, bool guest ) {
			return runner.m_name == name && runner.m_guest == guest && runner.m_user_id.empty( ) == guest &&
			       runner.m_weblink.empty( ) == guest;
		}

		// --- parsing ---

		bool test_parse_coop_board( ) {
			// parse the recorded coop board.
			const std::string    body = fixture( "board_coop_amc.json" );
			std::vector< run_t > runs;

			if( !parse_board( body.data( ), body.size( ), runs ) || runs.size( ) != 5 )
				return false;

			// the record: two users, two videos, the demos linked in the comment.
			const run_t& first = runs[ 0 ];
			if( first.m_place != 1 || first.m_id != "yow3q00z" || first.m_time_ms != 1500150 ||
			    first.m_date != "2026-12-17" || first.m_videos.size( ) != 2 )
				return false;

			if( first.m_runners.size( ) != 2 || !runner_is( first.m_runners[ 0 ], "Led_Astray", false ) ||
			    !runner_is( first.m_runners[ 1 ], "Rattlery", false ) )
				return false;

			if( first.m_comment.find( "drive.google.com" ) == std::string::npos )
				return false;

			// a user with a guest, and two guests.
			const run_t& mixed  = runs[ 3 ];
			const run_t& guests = runs[ 4 ];

			if( mixed.m_place != 52 || mixed.m_runners.size( ) != 2 ||
			    !runner_is( mixed.m_runners[ 0 ], "ADGOD", false ) ||
			    !runner_is( mixed.m_runners[ 1 ], "nqiep", true ) )
				return false;

			return guests.m_place == 303 && guests.m_runners.size( ) == 2 &&
			       runner_is( guests.m_runners[ 0 ], "Whac", true ) &&
			       runner_is( guests.m_runners[ 1 ], "Sweeney", true );
		}

		bool test_parse_sp_board( ) {
			// parse the recorded single player board.
			const std::string    body = fixture( "board_sp.json" );
			std::vector< run_t > runs;

			if( !parse_board( body.data( ), body.size( ), runs ) || runs.size( ) != 3 )
				return false;

			// each run has one named runner.
			for( const run_t& run : runs ) {
				if( run.m_runners.size( ) != 1 || run.m_runners[ 0 ].m_guest || run.m_runners[ 0 ].m_name.empty( ) )
					return false;
			}

			// places and times are in order.
			return runs[ 0 ].m_place == 1 && runs[ 0 ].m_time_ms == 3293233 && runs[ 2 ].m_place == 3 &&
			       runs[ 1 ].m_time_ms > runs[ 0 ].m_time_ms;
		}

		bool test_parse_run( ) {
			const std::string body = fixture( "run_9me610z7.json" );
			run_t             run;

			if( !parse_run( body.data( ), body.size( ), run ) )
				return false;

			// an old run: whole seconds, no date, its runners embedded in it.
			return run.m_id == "9me610z7" && run.m_place == 0 && run.m_time_ms == 2295000 && run.m_date.empty( ) &&
			       run.m_videos.size( ) == 1 && run.m_runners.size( ) == 2 &&
			       runner_is( run.m_runners[ 0 ], "Whac", true ) && runner_is( run.m_runners[ 1 ], "Sweeney", true );
		}

		bool test_parse_bad_bodies( ) {
			// bodies that are not the answer we asked for.
			const char*          bodies[]{ "",
			                               "<html>rate limited</html>",
			                               "{}",
			                               R"({"data":{"runs":{}}})",
			                               R"({"data":{"runs":[{"place":1,"run":{"id":"x/y"}}]}})",
			                               R"({"data":{"runs":[{"place":1,"run":{"id":"abc","times":{},"players":[]}}]}})" };
			std::vector< run_t > runs;
			run_t                run;

			// neither parser takes any of them.
			for( const char* body : bodies ) {
				if( parse_board( body, std::strlen( body ), runs ) || !runs.empty( ) ||
				    parse_run( body, std::strlen( body ), run ) )
					return false;
			}

			return true;
		}

		bool test_urls( ) {
			// a coop category, with its variable.
			const std::string amc  = board_url( "coop_amc" );
			const std::string solo = board_url( "solo" );

			if( amc != "https://www.speedrun.com/api/v1/leaderboards/om1mw4d2/category/"
			           "l9kv40kg?top=100&embed=players&var-38dj54e8=mln3x8nq" )
				return false;

			// other categories, with and without a variable.
			if( solo.find( "category/prkl4wdn?" ) == std::string::npos || solo.find( "var-" ) != std::string::npos )
				return false;

			if( board_url( "sp_sla" ).find( "var-9l7x7xzn=p12r4mdl" ) == std::string::npos )
				return false;

			// a later page is the board asked deeper.
			if( board_url( "coop_amc", 200 ).find( "?top=200&" ) == std::string::npos ||
			    !board_url( "coop_amc", 0 ).empty( ) )
				return false;

			// chapters and courses are level boards; ids are letters and digits.
			return board_url( "sp_ch1" ).empty( ) && board_url( nullptr ).empty( ) &&
			       run_url( "9me610z7" ) == "https://www.speedrun.com/api/v1/runs/9me610z7?embed=players" &&
			       run_url( "../x" ).empty( ) && run_url( "" ).empty( ) && run_url( "abcdefghijklmnopq" ).empty( );
		}

		// --- the worker ---

		struct fake_network_t {
			std::mutex                     m_mutex;
			std::vector< std::string >     m_urls;
			std::vector< std::thread::id > m_threads;
			std::string                    m_agent;
			bool                           m_down{ };
			bool                           m_too_many{ };
			bool                           m_endless{ };  // an answer is larger than any speedrun.com sends

			std::size_t requests( ) {
				const std::lock_guard lock{ m_mutex };
				return m_urls.size( );
			}
		};

		os::http_response_t fake_transport( void* context, const os::http_request_t& request ) {
			auto*             network = static_cast< fake_network_t* >( context );
			const std::string url{ request.m_url };
			{
				const std::lock_guard lock{ network->m_mutex };
				network->m_urls.push_back( url );
				network->m_threads.push_back( std::this_thread::get_id( ) );
				network->m_agent = request.m_user_agent ? request.m_user_agent : "";
			}

			os::http_response_t response;

			if( network->m_down ) {
				response.m_status = os::http_status_t::network_error;
				return response;
			}

			if( network->m_too_many ) {
				response.m_status = os::http_status_t::http_error;
				response.m_code   = 420;

				return response;
			}

			// 32 MB, as far as the request takes it.
			if( network->m_endless ) {
				const std::string piece( 1024 * 1024, ' ' );
				response.m_status = os::http_status_t::ok;

				for( int sent = 0; sent < 32 && response.m_status == os::http_status_t::ok; ++sent ) {
					if( !request.m_sink( request.m_sink_context, piece.data( ), piece.size( ) ) )
						response.m_status = os::http_status_t::cancelled;
				}

				return response;
			}

			std::string body;

			if( url.find( "/category/l9kv40kg" ) != std::string::npos )
				body = fixture( "board_coop_amc.json" );
			else if( url.find( "/category/jzd33ndn" ) != std::string::npos )
				body = fixture( "board_sp.json" );
			else if( url.find( "/runs/9me610z7" ) != std::string::npos )
				body = fixture( "run_9me610z7.json" );

			if( body.empty( ) ) {
				response.m_status = os::http_status_t::http_error;
				response.m_code   = 404;

				return response;
			}

			request.m_sink( request.m_sink_context, body.data( ), body.size( ) );
			response.m_status   = os::http_status_t::ok;
			response.m_code     = 200;
			response.m_received = body.size( );

			return response;
		}

		std::atomic< std::int64_t > g_now{ };

		std::int64_t fake_clock( void* ) {
			return g_now.load( );
		}

		bool wait_result( Boards& boards, result_t& result ) {
			for( int attempt = 0; attempt < 500; ++attempt ) {
				if( boards.take_result( result ) )
					return true;

				std::this_thread::sleep_for( std::chrono::milliseconds{ 10 } );
			}

			return false;
		}

		bool ask_board( Boards& boards, const char* category, result_t& result ) {
			const request_id_t id = boards.board( category );
			return id != invalid_request && wait_result( boards, result ) && result.m_id == id;
		}

		// boards on the fake speedrun.com and the fake clock, with interval between requests.
		bool start_boards( Boards& boards, fake_network_t& network, const TempFolder& folder, int interval = 0 ) {
			boards.set_transport( fake_transport, &network );
			boards.set_clock( fake_clock, nullptr );
			boards.set_min_interval( std::chrono::milliseconds{ interval } );

			return boards.install( folder.path( ) );
		}

		// a board asked once comes from the net; again within its time, from the cache.
		bool cached_within_ttl( Boards& boards, fake_network_t& network ) {
			result_t result;

			// the first ask: one request, sent with our name.
			if( !ask_board( boards, "coop_amc", result ) || result.m_status != status_t::ok ||
			    result.m_runs.size( ) != 5 || network.requests( ) != 1 )
				return false;

			if( network.m_agent.rfind( "P2SR-Client/", 0 ) != 0 )
				return false;

			// asked again within its time: the cache, no request.
			g_now += Boards::ttl - 1;

			if( !ask_board( boards, "coop_amc", result ) || result.m_status != status_t::ok ||
			    result.m_runs.size( ) != 5 || network.requests( ) != 1 )
				return false;

			return true;
		}

		// a deeper page is a request and a cache of its own.
		bool deeper_page_is_its_own( Boards& boards, fake_network_t& network, const TempFolder& folder ) {
			result_t result;

			const request_id_t page = boards.board( "coop_amc", 200 );
			if( page == invalid_request || !wait_result( boards, result ) || result.m_id != page ||
			    result.m_top != 200 || network.requests( ) != 2 ||
			    network.m_urls.back( ).find( "top=200" ) == std::string::npos ||
			    boards.board( "coop_amc", 0 ) != invalid_request )
				return false;

			return std::filesystem::exists( std::filesystem::u8path( folder.path( ) ) / "cache" / "speedrun" /
			                                "board_coop_amc_200.json" );
		}

		// offline the cache answers as stale; online again, runs load by id.
		bool offline_then_online( Boards& boards, fake_network_t& network ) {
			result_t result;

			// past it and offline: the cached board, marked stale.
			g_now += 2;
			network.m_down = true;

			if( !ask_board( boards, "coop_amc", result ) || result.m_status != status_t::stale ||
			    result.m_runs.size( ) != 5 || network.requests( ) != 3 || boards.online( ) )
				return false;

			// nothing cached and offline; then back online, a run by id.
			if( !ask_board( boards, "sp", result ) || result.m_status != status_t::offline || !result.m_runs.empty( ) )
				return false;

			network.m_down        = false;
			const request_id_t id = boards.run( "9me610z7" );
			if( id == invalid_request || !wait_result( boards, result ) || result.m_status != status_t::ok ||
			    result.m_run.m_runners.size( ) != 2 || !boards.online( ) )
				return false;

			// a run speedrun.com doesn't know is an answer, not an outage.
			if( boards.run( "zzzzzzzz" ) == invalid_request || !wait_result( boards, result ) ||
			    result.m_status != status_t::not_found )
				return false;

			return true;
		}

		bool test_boards_cache_and_offline( ) {
			TempFolder     folder{ "speedrun" };
			fake_network_t network;
			g_now = static_cast< std::int64_t >( std::time( nullptr ) );

			Boards boards;

			if( !start_boards( boards, network, folder ) )
				return false;

			if( !cached_within_ttl( boards, network ) || !deeper_page_is_its_own( boards, network, folder ) ||
			    !offline_then_online( boards, network ) )
				return false;

			// the cache survives the client: a new one reads it offline.
			boards.remove( );
			network.m_down = true;
			Boards   again;
			result_t result;

			if( !start_boards( again, network, folder ) || !ask_board( again, "coop_amc", result ) ||
			    result.m_status != status_t::stale )
				return false;

			// no request ran on this (the game's) thread.
			const std::lock_guard lock{ network.m_mutex };

			for( const std::thread::id thread : network.m_threads ) {
				if( thread == std::this_thread::get_id( ) )
					return false;
			}

			return std::filesystem::exists( std::filesystem::u8path( folder.path( ) ) / "cache" / "speedrun" /
			                                "board_coop_amc.json" );
		}

		bool test_boards_back_off( ) {
			// first a board is fetched and cached.
			TempFolder     folder{ "speedrun" };
			fake_network_t network;
			g_now = static_cast< std::int64_t >( std::time( nullptr ) );

			Boards boards;

			if( !start_boards( boards, network, folder ) )
				return false;

			result_t result;

			if( !ask_board( boards, "coop_amc", result ) || result.m_status != status_t::ok )
				return false;

			// past its time, speedrun.com says too many: the cached board,
			// and no request at all until the back off ends.
			g_now += Boards::ttl + 1;
			network.m_too_many = true;

			if( !ask_board( boards, "coop_amc", result ) || result.m_status != status_t::stale ||
			    network.requests( ) != 2 )
				return false;

			if( !ask_board( boards, "sp", result ) || result.m_status != status_t::offline || network.requests( ) != 2 )
				return false;

			// after the back off, requests go out again.
			network.m_too_many = false;
			g_now += Boards::backoff;

			return ask_board( boards, "sp", result ) && result.m_status == status_t::ok && result.m_runs.size( ) == 3 &&
			       network.requests( ) == 3;
		}

		// an answer larger than the client takes is a broken one, not one that somebody cancelled: the last good one stands
		// in for it.
		bool test_boards_answer_too_large( ) {
			TempFolder     folder{ "speedrun" };
			fake_network_t network;
			g_now = static_cast< std::int64_t >( std::time( nullptr ) );

			Boards boards;

			if( !start_boards( boards, network, folder ) )
				return false;

			// without one.
			result_t result;
			network.m_endless = true;

			if( !ask_board( boards, "coop_amc", result ) || result.m_status != status_t::bad_response || !boards.online( ) )
				return false;

			// the next try brings one, which is there when it is old.
			network.m_endless = false;

			if( !ask_board( boards, "coop_amc", result ) || result.m_status != status_t::ok )
				return false;

			network.m_endless = true;
			g_now += Boards::ttl + 1;

			return ask_board( boards, "coop_amc", result ) && result.m_status == status_t::stale &&
			       result.m_runs.size( ) == 5;
		}

		bool test_boards_pace( ) {
			TempFolder     folder{ "speedrun" };
			fake_network_t network;
			g_now = static_cast< std::int64_t >( std::time( nullptr ) );

			Boards boards;

			if( !start_boards( boards, network, folder, 200 ) )
				return false;

			// three different answers asked at once go out 200 ms apart.
			const auto start = std::chrono::steady_clock::now( );
			boards.board( "coop_amc" );
			boards.board( "sp" );
			boards.run( "9me610z7" );
			result_t result;

			for( int count = 0; count < 3; ++count ) {
				if( !wait_result( boards, result ) || result.m_status != status_t::ok )
					return false;
			}

			const auto took = std::chrono::steady_clock::now( ) - start;

			// a category with no board is never queued; removing mid-wait
			// returns at once.
			if( boards.board( "sp_ch1" ) != invalid_request || boards.run( "a/b" ) != invalid_request )
				return false;

			boards.board( "coop_any" );
			boards.remove( );

			return took >= std::chrono::milliseconds{ 400 } && network.requests( ) == 3 && !boards.installed( ) &&
			       boards.board( "sp" ) == invalid_request;
		}

		// opt-in (a p2sr_live_tests file in the working folder): every
		// category's board from speedrun.com itself, through the real client.
		bool test_live_boards( ) {
			std::error_code error;

			if( !std::filesystem::exists( "p2sr_live_tests", error ) )
				return true;

			// the real client, with a real cache folder.
			TempFolder folder{ "speedrun_live" };
			Boards     boards;

			if( !boards.install( folder.path( ) ) )
				return false;

			// ask for every board, waiting up to 30 seconds each, and print what came.
			bool good = true;

			for( const char* category : { "sp", "sp_sla", "coop_amc", "coop_any", "coop_all", "solo" } ) {
				result_t   result;
				const bool asked = boards.board( category ) != invalid_request;
				for( int attempt = 0; asked && attempt < 3000 && !boards.take_result( result ); ++attempt )
					std::this_thread::sleep_for( std::chrono::milliseconds{ 10 } );

				const run_t* first = result.m_runs.empty( ) ? nullptr : &result.m_runs.front( );
				std::printf( "    live speedrun %s: %d, %zu runs, first %s %lld ms by %zu\n", category,
				             static_cast< int >( result.m_status ), result.m_runs.size( ),
				             first ? first->m_id.c_str( ) : "-",
				             first ? static_cast< long long >( first->m_time_ms ) : 0LL,
				             first ? first->m_runners.size( ) : std::size_t{ 0 } );
				good = good && result.m_status == status_t::ok && first && first->m_place == 1;
			}

			return good;
		}

		const test_t tests[]{
		    { "speedrun coop board", test_parse_coop_board },
		    { "speedrun sp board", test_parse_sp_board },
		    { "speedrun run", test_parse_run },
		    { "speedrun bad bodies", test_parse_bad_bodies },
		    { "speedrun urls", test_urls },
		    { "speedrun cache and offline", test_boards_cache_and_offline },
		    { "speedrun back off", test_boards_back_off },
		    { "speedrun answer that is too large", test_boards_answer_too_large },
		    { "speedrun pace", test_boards_pace },
		    { "speedrun live boards (opt-in)", test_live_boards },
		};
	}

	test_table_t speedrun_tests( ) noexcept {
		return make_table( tests );
	}
}
