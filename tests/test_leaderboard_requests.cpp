#include "board.h"
#include "config.h"
#include "demos/demos.h"
#include "files.h"
#include "folders_test_support.h"
#include "http.h"
#include "leaderboard.h"
#include "leaderboard_test_support.h"
#include "store.h"
#include "test_support.h"
#include "tests.h"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <string>
#include <system_error>
#include <thread>

// the leaderboard's worker with a fake network: its cache, and when it asks the boards.
namespace p2sr::tests {
	namespace {
		namespace fs = std::filesystem;

		// answers requests from fixtures by URL and counts them.
		struct fake_network_t {
			bool             m_online{ true };
			bool             m_bad_demo{ };
			bool             m_endless{ };  // every answer is larger than anything the boards have
			std::atomic_bool m_slow{ };     // an answer stays out until this is off again, or its request is cancelled
			std::atomic_int  m_requests{ };
			std::string      m_last_agent;
			std::string      m_last_etag;
		};

		// what starts as a demo and is 80 MB large, as far as the request takes it.
		os::http_status_t send_endless( const os::http_request_t& request ) {
			std::string piece( 1024 * 1024, ' ' );
			piece.replace( 0, sizeof( sdk::DEMO_HEADER_ID ), sdk::DEMO_HEADER_ID, sizeof( sdk::DEMO_HEADER_ID ) );

			for( int sent = 0; sent < 80; ++sent ) {
				if( !request.m_sink( request.m_sink_context, piece.data( ), piece.size( ) ) )
					return os::http_status_t::cancelled;
			}

			return os::http_status_t::ok;
		}

		os::http_response_t fake_transport( void* context, const os::http_request_t& request ) {
			auto* network = static_cast< fake_network_t* >( context );
			++network->m_requests;

			// keep what was asked.
			network->m_last_agent = request.m_user_agent ? request.m_user_agent : "";
			network->m_last_etag  = request.m_if_none_match ? request.m_if_none_match : "";

			os::http_response_t response{ };

			if( !network->m_online ) {
				response.m_status = os::http_status_t::network_error;
				return response;
			}

			while( network->m_slow ) {
				if( *request.m_cancel ) {
					response.m_status = os::http_status_t::cancelled;
					return response;
				}

				std::this_thread::sleep_for( std::chrono::milliseconds{ 1 } );
			}

			if( network->m_endless ) {
				response.m_status = send_endless( request );
				return response;
			}

			// answer by address.
			const std::string url{ request.m_url };
			std::string       body;

			if( url.find( "board.portal2.sr/chamber/" ) != std::string::npos )
				body = fixture( "old_chamber_47458.json" );
			else if( url.find( "/map/sp/" ) != std::string::npos )
				body = fixture( "map_sp_47458.json" );
			else if( url.find( "/map/coop/" ) != std::string::npos )
				body = fixture( "map_coop_47825.json" );
			else if( url.find( "/demos/" ) != std::string::npos || url.find( "getDemo" ) != std::string::npos )
				body = network->m_bad_demo ? std::string{ "<html>not a demo</html>" }
				                           : std::string( "HL2DEMO\0demo body", 17 );

			if( body.empty( ) ) {
				response.m_status = os::http_status_t::http_error;
				response.m_code   = 404;

				return response;
			}

			// deliver in two chunks, as a real transfer would.
			const std::size_t half = body.size( ) / 2;
			if( !request.m_sink( request.m_sink_context, body.data( ), half ) ||
			    !request.m_sink( request.m_sink_context, body.data( ) + half, body.size( ) - half ) ) {
				response.m_status = os::http_status_t::cancelled;
				return response;
			}

			response.m_status   = os::http_status_t::ok;
			response.m_code     = 200;
			response.m_received = body.size( );
			response.m_etag     = "\"v1\"";

			return response;
		}

		std::atomic< std::int64_t > g_now{ };

		std::int64_t fake_clock( void* ) {
			return g_now;
		}

		bool test_board_cache_and_ttl( ) {
			// a board over the fake network and clock.
			TempFolder     folder{ "leaderboard" };
			Store          store;
			Config         config;
			fake_network_t network;

			if( !store.open( folder.path( ) ) )
				return false;

			g_now = static_cast< std::int64_t >( std::time( nullptr ) );
			Leaderboard board;
			board.set_transport( fake_transport, &network );
			board.set_clock( fake_clock, nullptr );

			if( !board.install( config, store, folder.path( ) ) )
				return false;

			// the first ask goes to the network.
			board_result_t result;

			if( board.request_sp_board( "47458" ) == invalid_board_request || !wait_result( board, result ) )
				return false;

			if( result.m_status != board_status_t::ok || result.m_entries.size( ) != 8 ||
			    result.m_source != leaderboard::source_t::new_boards || network.m_requests != 1 )
				return false;

			if( network.m_last_agent.rfind( "P2SR-Client/", 0 ) != 0 )
				return false;

			// asked again within the TTL: served from the store, no request.
			if( board.request_sp_board( "47458" ) == invalid_board_request || !wait_result( board, result ) ||
			    result.m_status != board_status_t::ok || network.m_requests != 1 )
				return false;

			// past the TTL the board is asked again, with the ETag it sent.
			g_now += Leaderboard::board_ttl + 1;

			if( board.request_sp_board( "47458" ) == invalid_board_request || !wait_result( board, result ) ||
			    result.m_status != board_status_t::ok || network.m_requests != 2 )
				return false;

			if( network.m_last_etag != "\"v1\"" )
				return false;

			// offline past the TTL: the last answer, marked stale. the old
			// boards are offline too, so they can't replace it.
			g_now += Leaderboard::board_ttl + 1;
			network.m_online = false;

			if( board.request_sp_board( "47458" ) == invalid_board_request || !wait_result( board, result ) )
				return false;

			if( result.m_status != board_status_t::stale || result.m_entries.size( ) != 8 || board.online( ) )
				return false;

			// offline with nothing cached: a quiet offline status, no entries.
			if( board.request_coop_board( "47825" ) == invalid_board_request || !wait_result( board, result ) )
				return false;

			return result.m_status == board_status_t::offline && result.m_entries.empty( ) &&
			       board.request_sp_board( "x" ) == invalid_board_request;
		}

		// the new boards fail; the old boards answer single player boards.
		os::http_response_t new_boards_down( void* context, const os::http_request_t& request ) {
			if( std::strstr( request.m_url, "preview.portal2.sr" ) ) {
				os::http_response_t response{ };
				response.m_status = os::http_status_t::http_error;
				response.m_code   = 502;

				return response;
			}

			return fake_transport( context, request );
		}

		bool test_board_old_fallback( ) {
			// a board whose new server is down.
			TempFolder     folder{ "leaderboard_old" };
			Store          store;
			Config         config;
			fake_network_t network;
			store.open( folder.path( ) );
			g_now = static_cast< std::int64_t >( std::time( nullptr ) );

			Leaderboard board;
			board.set_transport( new_boards_down, &network );
			board.set_clock( fake_clock, nullptr );

			if( !board.install( config, store, folder.path( ) ) )
				return false;

			// the old boards answer.
			board_result_t result;

			if( board.request_sp_board( "47458" ) == invalid_board_request || !wait_result( board, result ) )
				return false;

			if( result.m_status != board_status_t::ok || result.m_source != leaderboard::source_t::old_boards ||
			    result.m_entries.size( ) != 8 )
				return false;

			// with the fallback switched off, a broken answer stays broken.
			const setting_id_t fallback = config.find( "leaderboard_old_fallback" );
			if( fallback == invalid_setting || !config.set_toggle( fallback, false ) )
				return false;

			if( board.request_sp_board( "47736" ) == invalid_board_request || !wait_result( board, result ) )
				return false;

			return result.m_status == board_status_t::bad_response && result.m_entries.empty( );
		}

		// the files in the folder of the demos, half ones too.
		std::size_t demo_files( const Leaderboard& board ) {
			return names_in( fs::u8path( board.demo_folder( ) ) ).size( );
		}

		bool test_board_demo_download( ) {
			// a board over the fake network.
			TempFolder     folder{ "leaderboard_demo" };
			Store          store;
			Config         config;
			fake_network_t network;
			g_now = static_cast< std::int64_t >( std::time( nullptr ) );

			Leaderboard board;
			board.set_transport( fake_transport, &network );
			board.set_clock( fake_clock, nullptr );

			if( !board.install( config, store, folder.path( ) ) )
				return false;

			// a demo is saved under its id.
			board_result_t result;

			if( board.request_demo( 166711, leaderboard::source_t::new_boards ) == invalid_board_request ||
			    !wait_result( board, result ) || result.m_status != board_status_t::ok )
				return false;

			std::error_code error;
			const fs::path  path = fs::u8path( result.m_demo_path );
			if( !fs::exists( path, error ) || fs::file_size( path, error ) != 17 ||
			    path.filename( ) != "board_166711.dem" )
				return false;

			// cached: no second download.
			if( board.request_demo( 166711, leaderboard::source_t::new_boards ) == invalid_board_request ||
			    !wait_result( board, result ) || result.m_status != board_status_t::ok || network.m_requests != 1 )
				return false;

			// an HTML page instead of a demo is refused and leaves nothing behind.
			network.m_bad_demo = true;

			if( board.request_demo( 348449, leaderboard::source_t::old_boards ) == invalid_board_request ||
			    !wait_result( board, result ) )
				return false;

			if( result.m_status != board_status_t::bad_response || !result.m_demo_path.empty( ) )
				return false;

			// only the good demo is in the folder.
			return demo_files( board ) == 1;
		}

		bool test_board_cancel( ) {
			// a board over the fake network.
			TempFolder     folder{ "leaderboard_cancel" };
			Store          store;
			Config         config;
			fake_network_t network;
			Leaderboard    board;
			board.set_transport( fake_transport, &network );

			if( !board.install( config, store, folder.path( ) ) )
				return false;

			// queue several; cancel the last before the worker reaches it.
			board.request_sp_board( "47458" );
			board.request_sp_board( "47458" );
			const board_request_id_t last = board.request_coop_board( "47825" );
			board.cancel( last );

			// all three answer; the last may already have finished.
			bool           cancelled{ };
			int            seen{ };
			board_result_t result;
			while( seen < 3 && wait_result( board, result ) ) {
				++seen;

				if( result.m_id == last )
					cancelled = result.m_status == board_status_t::cancelled || result.m_status == board_status_t::ok;
			}

			// removed, it takes no requests.
			board.remove( );

			return seen == 3 && cancelled && !board.installed( ) &&
			       board.request_sp_board( "47458" ) == invalid_board_request;
		}

		// a leaderboard over the fake network, whose clock only the test moves.
		struct board_rig_t {
			TempFolder     m_folder{ "leaderboard_again" };
			Store          m_store;
			Config         m_config;
			fake_network_t m_network;
			Leaderboard    m_board;

			bool start( ) {
				g_now = static_cast< std::int64_t >( std::time( nullptr ) );
				m_board.set_transport( fake_transport, &m_network );
				m_board.set_clock( fake_clock, nullptr );

				return m_store.open( m_folder.path( ) ) && m_board.install( m_config, m_store, m_folder.path( ) );
			}

			// whether the next answer is this request's.
			bool answers( board_request_id_t request ) {
				board_result_t result;
				const bool     answered = wait_result( m_board, result );
				const bool     right    = answered && result.m_id == request;

				if( !right )
					std::printf( "  request %u: answered=%d request %u\n", static_cast< unsigned >( request ), answered,
					             static_cast< unsigned >( result.m_id ) );

				return right;
			}

			// the same, with so many requests sent in all. only for the last one that can go out: the worker is fast.
			bool answers( board_request_id_t request, int sent ) {
				const bool right = answers( request );
				const int  all   = m_network.m_requests;

				if( all != sent )
					std::printf( "  request %u: %d sent, not %d\n", static_cast< unsigned >( request ), all, sent );

				return right && all == sent;
			}
		};

		// the fake network has no segments: every request for a run's fails.
		constexpr std::int64_t failing_run{ 5 };

		// what ask requests fails, and is asked for again only after a pause. runs from other_run on are answered meanwhile.
		template < typename ask_t >
		bool waits_after_a_failure( board_rig_t& rig, ask_t ask, std::int64_t other_run ) {
			Leaderboard& board = rig.m_board;
			const int    sent  = rig.m_network.m_requests;
			const bool   first = rig.answers( ask( ), sent + 1 );

			// the second request waits, another run's doesn't.
			const board_request_id_t again = ask( );
			const bool               other = rig.answers( board.request_segments( other_run ), sent + 2 );
			g_now += Leaderboard::ask_again_after - 1;
			const bool early = rig.answers( board.request_segments( other_run + 1 ), sent + 3 );
			++g_now;

			return first && other && early && rig.answers( again, sent + 4 );
		}

		// a failed request goes out again only after a pause, however it failed.
		bool test_board_asks_again_later( ) {
			board_rig_t rig;

			if( !rig.start( ) )
				return false;

			const auto segments = [ & ] { return rig.m_board.request_segments( failing_run ); };

			const auto demo = [ & ] {
				return rig.m_board.request_demo( failing_run, leaderboard::source_t::new_boards );
			};

			// not there, a web page in place of the demo, and offline.
			const bool missing       = waits_after_a_failure( rig, segments, 10 );
			rig.m_network.m_bad_demo = true;
			const bool broken        = waits_after_a_failure( rig, demo, 20 );
			rig.m_network.m_online   = false;
			const bool offline       = waits_after_a_failure( rig, segments, 30 );

			if( !( missing && broken && offline ) )
				std::printf( "  missing=%d broken=%d offline=%d\n", missing, broken, offline );

			return missing && broken && offline;
		}

		// a button's request goes out at once, and one of those that wait already, though that one fails first.
		bool test_board_press_asks_at_once( ) {
			board_rig_t rig;

			if( !rig.start( ) )
				return false;

			Leaderboard&             board  = rig.m_board;
			const bool               first  = rig.answers( board.request_segments( failing_run ), 1 );
			const board_request_id_t waited = board.request_segments( failing_run );
			board.request_segments( failing_run );
			const bool other = rig.answers( board.request_segments( failing_run + 1 ), 2 );

			board.forget_tries( );
			const board_request_id_t pressed = board.request_segments( failing_run );
			const bool               at_once = rig.answers( waited ) && rig.answers( pressed, 4 );

			// after the button's try there is a pause again, also for the other one that waited.
			board.request_segments( failing_run );

			return first && other && at_once && rig.answers( board.request_segments( failing_run + 2 ), 5 );
		}

		// a request that waits can be cancelled, and a clock that was set back holds none up.
		bool test_board_waiting_ends( ) {
			board_rig_t rig;

			if( !rig.start( ) )
				return false;

			Leaderboard&             board     = rig.m_board;
			const bool               first     = rig.answers( board.request_segments( failing_run ), 1 );
			const board_request_id_t cancelled = board.request_segments( failing_run );

			// once another run's is answered, the worker has seen that this one has to wait.
			const bool other = rig.answers( board.request_segments( failing_run + 1 ), 2 );
			board.cancel( cancelled );
			const bool ended = rig.answers( cancelled, 2 );
			g_now -= 3600;

			return first && other && ended && rig.answers( board.request_segments( failing_run ), 3 );
		}

		// two requests wait for the same demo: once one of them has it, the other finds it in the cache.
		bool test_board_waiting_share( ) {
			board_rig_t rig;

			if( !rig.start( ) )
				return false;

			const auto demo = [ & ] {
				return rig.m_board.request_demo( failing_run, leaderboard::source_t::new_boards );
			};

			rig.m_network.m_bad_demo          = true;
			const bool               failed   = rig.answers( demo( ), 1 );
			const board_request_id_t one      = demo( );
			const board_request_id_t other    = demo( );
			const bool               answered = rig.answers( rig.m_board.request_segments( failing_run ), 2 );

			// the pause is over, and the demo is there now.
			rig.m_network.m_bad_demo = false;
			g_now += Leaderboard::ask_again_after;

			return failed && answered && rig.answers( one, 3 ) && rig.answers( other, 3 );
		}

		// a mistake that asks for two runs in turn, every millisecond, and cancels each time what it asked for before:
		// the boards get one request for each run, and every request ends.
		bool test_board_cancelled_asks( ) {
			constexpr int rounds{ 200 };
			board_rig_t   rig;
			rig.m_network.m_slow = true;

			if( !rig.start( ) )
				return false;

			board_request_id_t last = invalid_board_request;

			for( int round = 0; round < rounds; ++round ) {
				rig.m_board.cancel( last );
				last = rig.m_board.request_segments( failing_run + round % 2 );
				std::this_thread::sleep_for( std::chrono::milliseconds{ 1 } );
			}

			rig.m_board.cancel( last );

			// none is lost.
			int            ended{ };
			board_result_t result;
			while( ended < rounds && wait_result( rig.m_board, result ) )
				++ended;

			const int sent = rig.m_network.m_requests;
			if( sent != 2 || ended != rounds )
				std::printf( "  %d requests, %d ended\n", sent, ended );

			return sent == 2 && ended == rounds;
		}

		// downloads a demo as a button does, and waits for the answer.
		board_result_t download_demo( board_rig_t& rig ) {
			board_result_t result;
			rig.m_board.forget_tries( );
			rig.m_board.request_demo( 166711, leaderboard::source_t::new_boards );
			wait_result( rig.m_board, result );

			return result;
		}

		// whether a demo that the disk has no room for fails, and leaves no half file.
		bool fails_on_full_disk( board_rig_t& rig, disk_full_t noticed ) {
			const FullDisk       disk{ noticed };
			const board_result_t result = download_demo( rig );
			const std::size_t    files  = demo_files( rig.m_board );
			const bool           failed = result.m_status == board_status_t::bad_response && result.m_demo_path.empty( );

			if( !failed || files != 0 )
				std::printf( "  noticed %d: status %d, %zu files\n", static_cast< int >( noticed ),
				             static_cast< int >( result.m_status ), files );

			return failed && files == 0;
		}

		// a demo whose file can't be written, or not closed, has failed: nobody cancelled it. with room for it, it comes.
		bool test_board_demo_not_saved( ) {
			board_rig_t rig;

			if( !rig.start( ) )
				return false;

			const bool written = fails_on_full_disk( rig, disk_full_t::on_write );
			const bool closed  = fails_on_full_disk( rig, disk_full_t::on_close );

			return written && closed && download_demo( rig ).m_status == board_status_t::ok &&
			       demo_files( rig.m_board ) == 1;
		}

		// asks for a chamber's board as a button does, and waits for the answer.
		board_result_t ask_board( board_rig_t& rig ) {
			board_result_t result;
			rig.m_board.forget_tries( );
			rig.m_board.request_sp_board( "47458" );
			wait_result( rig.m_board, result );

			return result;
		}

		// an answer larger than the client takes is a broken one, not one that somebody cancelled: the last good one stands
		// in for it, and the next try can bring a new one.
		bool test_board_answer_too_large( ) {
			board_rig_t rig;
			rig.m_network.m_endless = true;

			if( !rig.start( ) )
				return false;

			// a board and a demo, which leaves no half file.
			const board_status_t board  = ask_board( rig ).m_status;
			const board_status_t demo   = download_demo( rig ).m_status;
			const bool           online = rig.m_board.online( );
			const std::size_t    files  = demo_files( rig.m_board );

			// the next try, and once more when that answer is old.
			rig.m_network.m_endless    = false;
			const board_status_t again = ask_board( rig ).m_status;
			rig.m_network.m_endless    = true;
			g_now += Leaderboard::board_ttl + 1;
			const board_result_t stale = ask_board( rig );

			const bool passed = board == board_status_t::bad_response && demo == board_status_t::bad_response && online &&
			                    files == 0 && again == board_status_t::ok && stale.m_status == board_status_t::stale &&
			                    stale.m_entries.size( ) == 8;
			if( !passed )
				std::printf( "  board=%d demo=%d online=%d files=%zu again=%d stale=%d\n", static_cast< int >( board ),
				             static_cast< int >( demo ), online, files, static_cast< int >( again ),
				             static_cast< int >( stale.m_status ) );

			return passed;
		}

		// the half demo of a client that was closed in the middle of the download goes at the next start.
		bool test_board_half_demo_deleted( ) {
			board_rig_t       rig;
			const std::string cache = std::string{ rig.m_folder.path( ) } + "/cache/demos";
			const std::string half  = cache + "/board_1.dem.part";
			const std::string whole = cache + "/board_2.dem";
			std::error_code   error;
			fs::create_directories( fs::u8path( cache ), error );

			if( !write_file( half, "HL2DEMO" ) || !write_file( whole, "HL2DEMO" ) || !rig.start( ) )
				return false;

			// the worker looks before its first request.
			return rig.answers( rig.m_board.request_segments( failing_run ) ) && !fs::exists( fs::u8path( half ), error ) &&
			       fs::exists( fs::u8path( whole ), error );
		}

		// the demos of an older version's demo_cache are in cache/demos after a start, and the old folder is gone.
		bool test_board_old_cache_moved( ) {
			board_rig_t       rig;
			const std::string old_cache = std::string{ rig.m_folder.path( ) } + "/demo_cache";
			std::error_code   error;
			fs::create_directories( fs::u8path( old_cache ), error );

			if( !write_file( old_cache + "/board_1.dem", "HL2DEMO" ) || !rig.start( ) )
				return false;

			const std::string moved = std::string{ rig.m_folder.path( ) } + "/cache/demos/board_1.dem";
			return fs::exists( fs::u8path( moved ), error ) && !fs::exists( fs::u8path( old_cache ), error );
		}

		// a demo in the cache whose name isn't text: the cache's limit passes over it, and the download comes.
		bool test_board_demo_beside_unnamed( ) {
			board_rig_t rig;

			return rig.start( ) && write_unnamed( fs::u8path( rig.m_board.demo_folder( ) ), L"board_\xD800.dem" ) &&
			       download_demo( rig ).m_status == board_status_t::ok;
		}

		// a demo that is cancelled on its way ends as cancelled, and leaves no half file.
		bool test_board_demo_cancelled( ) {
			board_rig_t rig;
			rig.m_network.m_slow = true;

			if( !rig.start( ) )
				return false;

			const board_request_id_t demo = rig.m_board.request_demo( 166711, leaderboard::source_t::new_boards );

			// it is on its way.
			for( int attempt = 0; attempt < 500 && rig.m_network.m_requests == 0; ++attempt )
				std::this_thread::sleep_for( std::chrono::milliseconds{ 10 } );

			rig.m_board.cancel( demo );
			board_result_t result;

			return wait_result( rig.m_board, result ) && result.m_status == board_status_t::cancelled &&
			       rig.m_network.m_requests == 1 && demo_files( rig.m_board ) == 0;
		}

		constexpr test_t tests[]{
		    { "board cache and ttl", test_board_cache_and_ttl },
		    { "board old fallback", test_board_old_fallback },
		    { "board demo download", test_board_demo_download },
		    { "board cancel", test_board_cancel },
		    { "board asks again after a pause", test_board_asks_again_later },
		    { "board asks at once for a button", test_board_press_asks_at_once },
		    { "board drops a waiting request that is cancelled", test_board_waiting_ends },
		    { "board waiting requests share an answer", test_board_waiting_share },
		    { "board limits requests that are cancelled", test_board_cancelled_asks },
		    { "board answer that is too large", test_board_answer_too_large },
		    { "board demo that can't be saved", test_board_demo_not_saved },
		    { "board half demo deleted", test_board_half_demo_deleted },
		    { "board old cache moved", test_board_old_cache_moved },
		    { "board demo beside one without a name", test_board_demo_beside_unnamed },
		    { "board demo that is cancelled", test_board_demo_cancelled },
		};
	}

	const add_tests_t add{ tests };
}
