#include "../mods/livesplit/src/livesplit_os.h"
#include "board.h"
#include "clock.h"
#include "files.h"
#include "http.h"
#include "json.h"
#include "leaderboard.h"
#include "leaderboard_test_support.h"
#include "test_support.h"
#include "tests.h"
#include "ticks.h"
#include "update_test_support.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>
#include <system_error>
#include <thread>
#include <vector>

namespace p2sr::tests {
	namespace {
		namespace fs = std::filesystem;

		bool parses( const char* text, json::value_t& value ) {
			return json::parse( text, std::strlen( text ), value );
		}

		bool rejects( const char* text ) {
			json::value_t value;

			return !json::parse( text, std::strlen( text ), value );
		}

		// --- json ---

		bool test_json_values( ) {
			json::value_t value;

			// one of each kind of value.
			if( !parses( R"( { "a": [1, -2.5, 3e2, true, false, null], "b": "x", "big": 9007199254740993 } )",
			             value ) ||
			    value.m_type != json::type_t::object )
				return false;

			// whole numbers stay whole, the others don't.
			const json::value_t* array = json::member( value, "a" );
			if( !array || array->m_items.size( ) != 6 || array->m_items[ 0 ].m_integer != 1 ||
			    !array->m_items[ 0 ].m_integral )
				return false;

			if( array->m_items[ 1 ].m_number != -2.5 || array->m_items[ 1 ].m_integral ||
			    array->m_items[ 2 ].m_number != 300.0 )
				return false;

			if( !array->m_items[ 3 ].m_boolean || array->m_items[ 4 ].m_boolean ||
			    array->m_items[ 5 ].m_type != json::type_t::null )
				return false;

			// integers past 2^53 keep every digit.
			return json::integer( value, "big" ) == 9007199254740993LL && json::text( value, "b" ) == "x" &&
			       json::member( value, "missing" ) == nullptr;
		}

		bool test_json_strings( ) {
			json::value_t value;

			// escapes, and text beyond ASCII.
			if( !parses( R"(["a\/b", "\"\\\b\f\n\r\t", "caf\u00e9", "\ud83d\ude00", "日本"])", value ) )
				return false;

			const auto& items = value.m_items;

			return items[ 0 ].m_text == "a/b" && items[ 1 ].m_text == "\"\\\b\f\n\r\t" &&
			       items[ 2 ].m_text == "caf\xC3\xA9" && items[ 3 ].m_text == "\xF0\x9F\x98\x80" &&
			       items[ 4 ].m_text == "\xE6\x97\xA5\xE6\x9C\xAC";
		}

		bool test_json_errors( ) {
			// broken structure.
			if( !rejects( "" ) || !rejects( "[1,]" ) || !rejects( "{\"a\":1,}" ) || !rejects( "01" ) ||
			    !rejects( "[1] 2" ) || !rejects( "\"abc" ) )
				return false;

			// broken strings, words and numbers.
			if( !rejects( "\"\\ud83d\"" ) || !rejects( "\"\\x\"" ) || !rejects( "tru" ) || !rejects( "{1:2}" ) ||
			    !rejects( "\"a\nb\"" ) || !rejects( "1." ) )
				return false;

			// nesting is bounded so a hostile answer can't exhaust the stack.
			std::string deep( json::max_depth + 2, '[' );
			deep += std::string( json::max_depth + 2, ']' );
			std::string shallow( json::max_depth, '[' );
			shallow += std::string( json::max_depth, ']' );
			json::value_t value;

			return !json::parse( deep.data( ), deep.size( ), value ) &&
			       json::parse( shallow.data( ), shallow.size( ), value );
		}

		bool test_json_typed_reads( ) {
			json::value_t value;

			// a read converts where it can and falls back where it can't.
			if( !parses( R"({"id":"76561198795823814","n":12,"s":"12x","flag":1,"f":2.5})", value ) )
				return false;

			return json::integer( value, "id" ) == 76561198795823814LL && json::integer( value, "s", -7 ) == -7 &&
			       json::boolean( value, "flag" ) && json::number( value, "f" ) == 2.5 &&
			       json::text( value, "n" ) == "12" && json::text( value, "f" ).empty( );
		}

		// --- fixtures: one per endpoint ---

		bool test_parse_chapters( ) {
			// the recorded answer.
			const std::string                     body = fixture( "chapters.json" );
			std::vector< leaderboard::chapter_t > chapters;

			if( !leaderboard::parse_chapters( body.data( ), body.size( ), chapters ) || chapters.size( ) != 42 )
				return false;

			return chapters[ 0 ].m_id == 1 && chapters[ 0 ].m_multiplayer &&
			       std::strcmp( chapters[ 0 ].m_name, "Team Building" ) == 0 && chapters[ 6 ].m_id == 7 &&
			       !chapters[ 6 ].m_multiplayer && std::strcmp( chapters[ 6 ].m_name, "The Courtesy Call" ) == 0;
		}

		bool test_parse_maps( ) {
			// the recorded answer.
			const std::string                 body = fixture( "maps.json" );
			std::vector< leaderboard::map_t > maps;

			if( !leaderboard::parse_maps( body.data( ), body.size( ), maps ) || maps.size( ) != 108 )
				return false;

			const leaderboard::map_t& gun = maps[ 0 ];

			return std::strcmp( gun.m_steam_id, "47458" ) == 0 && std::strcmp( gun.m_lp_id, "47459" ) == 0 &&
			       std::strcmp( gun.m_name, "Portal Gun" ) == 0 && gun.m_chapter_id == 7 && gun.m_public &&
			       std::strcmp( maps[ 1 ].m_lp_id, "" ) == 0 && !maps[ 1 ].m_public;
		}

		bool test_parse_sp_board( ) {
			// the recorded answer.
			const std::string                         body = fixture( "map_sp_47458.json" );
			std::vector< leaderboard::board_entry_t > entries;

			if( !leaderboard::parse_sp_board( body.data( ), body.size( ), entries ) || entries.size( ) != 8 )
				return false;

			// the record and its runner.
			const leaderboard::board_entry_t& wr     = entries[ 0 ];
			const leaderboard::runner_t&      runner = wr.m_runners[ 0 ];

			if( wr.m_score != 2243 || wr.m_rank != 1 || wr.m_points != 200.0f || wr.m_portals != 4 ||
			    wr.m_runner_count != 1 )
				return false;

			if( std::strcmp( runner.m_profile, "76561198795823814" ) != 0 ||
			    std::strcmp( runner.m_name, "i spider" ) != 0 || runner.m_demo_id != 166711 ||
			    runner.m_changelog_id != 348449 )
				return false;

			if( std::strcmp( wr.m_timestamp, "2026-06-12T17:42:44" ) != 0 )
				return false;

			return entries[ 1 ].m_rank == 2 && entries[ 1 ].m_score == 2253;
		}

		bool test_parse_coop_board( ) {
			// the recorded answer.
			const std::string                         body = fixture( "map_coop_47825.json" );
			std::vector< leaderboard::board_entry_t > entries;

			if( !leaderboard::parse_coop_board( body.data( ), body.size( ), entries ) || entries.size( ) != 8 )
				return false;

			// two runners to a run.
			const leaderboard::board_entry_t& wr = entries[ 0 ];
			if( wr.m_score != 1756 || wr.m_rank != 1 || wr.m_runner_count != 2 || wr.m_portals != 11 )
				return false;

			// the host comes first: the second runner here, the first in the
			// third run. nobody does when the board doesn't say.
			const leaderboard::board_entry_t& third = entries[ 2 ];
			bool                              roles = wr.m_roles && third.m_roles &&
			             std::strcmp( third.m_runners[ 0 ].m_name, "RealCreative" ) == 0 &&
			             std::strcmp( third.m_runners[ 1 ].m_name, "unity" ) == 0;
			std::string                               unknown{ body };
			std::vector< leaderboard::board_entry_t > older;
			unknown.replace( unknown.find( "\"p1_is_host\":false" ), 18, "\"p1_is_host\":null" );
			roles = roles && leaderboard::parse_coop_board( unknown.data( ), unknown.size( ), older ) &&
			        !older[ 0 ].m_roles && std::strcmp( older[ 0 ].m_runners[ 0 ].m_name, "hero" ) == 0;

			return std::strcmp( wr.m_runners[ 0 ].m_profile, "76561198295368421" ) == 0 &&
			       wr.m_runners[ 0 ].m_demo_id == 111781 &&
			       std::strcmp( wr.m_runners[ 1 ].m_profile, "76561198254956991" ) == 0 &&
			       std::strcmp( wr.m_runners[ 1 ].m_name, "hero" ) == 0 && wr.m_runners[ 1 ].m_demo_id == 111780 &&
			       wr.m_runners[ 1 ].m_changelog_id == 286767 && roles;
		}

		bool test_parse_scores( ) {
			// the recorded answer.
			const std::string                   body = fixture( "profile_scores.json" );
			std::vector< leaderboard::score_t > scores;

			if( !leaderboard::parse_scores( body.data( ), body.size( ), scores ) || scores.size( ) != 108 )
				return false;

			// one single player score and one coop score among them.
			bool turret{ };
			bool coop{ };

			for( const leaderboard::score_t& score : scores ) {
				if( std::strcmp( score.m_map, "47756" ) == 0 )
					turret = score.m_score == 1475 && score.m_rank == 1 && !score.m_coop &&
					         std::strcmp( score.m_timestamp, "2026-10-24T14:48:15" ) == 0;

				if( std::strcmp( score.m_map, "45467" ) == 0 )
					coop = score.m_score == 945 && score.m_coop;
			}

			return turret && coop && !leaderboard::parse_scores( "{}", 2, scores ) && scores.empty( );
		}

		// the player's runs on a map, newest first; the banned duplicate of
		// 15.25 is left out, so is an unverified run.
		bool test_parse_changelog( ) {
			// the recorded single player answer.
			const std::string                    body = fixture( "changelog_sp_47756.json" );
			std::vector< leaderboard::change_t > changes;

			if( !leaderboard::parse_changelog( body.data( ), body.size( ), changes ) || changes.size( ) != 19 )
				return false;

			// the banned duplicate is counted once.
			std::size_t fifteen_25{ };

			for( const leaderboard::change_t& change : changes )
				fifteen_25 += change.m_score == 1525 ? 1 : 0;

			// the coop answer.
			const std::string                    coop_body = fixture( "changelog_coop_52740.json" );
			std::vector< leaderboard::change_t > coop;

			const bool coop_read = leaderboard::parse_changelog( coop_body.data( ), coop_body.size( ), coop ) &&
			                       coop.size( ) == 3 && coop[ 0 ].m_score == 3753 && coop[ 0 ].m_id == 131881;

			// false is left out, null is not.
			const char unverified[]{
			    R"([{"id":1,"map_id":"47756","score":900,"timestamp":"2026-01-01T00:00:00","banned":false,"verified":false},)"
			    R"({"id":2,"map_id":"47756","score":950,"timestamp":"2026-01-01T00:00:00","banned":false,"verified":null}])" };
			std::vector< leaderboard::change_t > pending;

			const bool skipped = leaderboard::parse_changelog( unverified, sizeof( unverified ) - 1, pending ) &&
			                     pending.size( ) == 1 && pending[ 0 ].m_id == 2;

			return changes[ 0 ].m_id == 366394 && changes[ 0 ].m_score == 1475 &&
			       std::strcmp( changes[ 0 ].m_map, "47756" ) == 0 &&
			       std::strcmp( changes[ 0 ].m_timestamp, "2026-10-24T14:48:15" ) == 0 &&
			       changes.back( ).m_score == 2180 && fifteen_25 == 1 && coop_read && skipped;
		}

		// a run's segments: the Ricochet WR as the boards sent it, a
		// segment that lists several splits, a run without any ("null"),
		// and answers that aren't segments.
		bool test_parse_segments( ) {
			// the address; there is none without a run.
			const bool url = leaderboard::segments_url( "https://preview.portal2.sr/", 264232 ) ==
			                     "https://preview.portal2.sr/api/v1/changelog/264232/segments" &&
			                 leaderboard::segments_url( "https://preview.portal2.sr", 0 ).empty( );

			// the recorded run.
			const std::string                     body = fixture( "segments_264232.json" );
			std::vector< leaderboard::segment_t > segments;
			const bool                            read =
			    leaderboard::parse_segments( body.data( ), body.size( ), segments ) && segments.size( ) == 5 &&
			    std::strcmp( segments[ 0 ].m_name, "Ricochet - Door Trigger" ) == 0 && segments[ 0 ].m_ticks == 372 &&
			    std::strcmp( segments[ 4 ].m_name, "Ricochet - Flags" ) == 0 && segments[ 4 ].m_ticks == 71;
			std::int32_t total{ };

			for( const leaderboard::segment_t& segment : segments )
				total += segment.m_ticks;

			// a segment's splits are listed one by one.
			const char grouped[]{
			    R"([{"name":"A - One","ticks":30,"splits":[{"name":"A - One","ticks":10},{"name":"A - Two","ticks":20}]},{"name":"A - Flags","ticks":5,"splits":[]}])" };
			std::vector< leaderboard::segment_t > split_up;

			const bool inner = leaderboard::parse_segments( grouped, sizeof( grouped ) - 1, split_up ) &&
			                   split_up.size( ) == 3 && std::strcmp( split_up[ 1 ].m_name, "A - Two" ) == 0 &&
			                   split_up[ 1 ].m_ticks == 20 && split_up[ 2 ].m_ticks == 5;

			// no segments, and answers that are none.
			std::vector< leaderboard::segment_t > none{ { "x", 1 } };

			const bool empty = leaderboard::parse_segments( "null", 4, none ) && none.empty( );
			const char broken[]{ R"([{"name":"A - One","ticks":30},{"name":"A - Two"}])" };
			const bool refused = !leaderboard::parse_segments( broken, sizeof( broken ) - 1, none ) && none.empty( ) &&
			                     !leaderboard::parse_segments( "{}", 2, none ) &&
			                     !leaderboard::parse_segments( "[", 1, none );

			// the segments add up to the run's time: 979 ticks is the board's 16.31.
			return url && read && total == 979 && ticks_to_centiseconds( total, default_interval_per_tick ) == 1631 &&
			       inner && empty && refused;
		}

		// board timestamps are UTC; anything else is 0.
		bool test_timestamps( ) {
			// dates to days and back.
			int      year{ };
			unsigned month{ }, day{ };
			civil_date( civil_days( 2024, 2, 29 ), year, month, day );
			const bool round_trip = year == 2024 && month == 2 && day == 29 && civil_days( 1970, 1, 1 ) == 0 &&
			                        civil_days( 1969, 12, 31 ) == -1;

			return round_trip && parse_utc( "2026-10-24T14:48:15" ) == 1792853295 &&
			       parse_utc( "1970-01-01T00:00:00" ) == 0 &&
			       parse_utc( "2026-10-24 14:48:15" ) == 1792853295 &&
			       parse_utc( "2026-13-01T00:00:00" ) == 0 &&
			       parse_utc( "2026-10-24" ) == 0 &&
			       parse_utc( "2026-1x-24T14:48:15" ) == 0;
		}

		bool test_parse_old_chamber( ) {
			// the recorded answer.
			const std::string                         body = fixture( "old_chamber_47458.json" );
			std::vector< leaderboard::board_entry_t > entries;

			if( !leaderboard::parse_old_chamber( body.data( ), body.size( ), entries ) || entries.size( ) != 8 )
				return false;

			// ranks come in order.
			for( std::size_t index = 1; index < entries.size( ); ++index ) {
				if( entries[ index ].m_rank < entries[ index - 1 ].m_rank )
					return false;
			}

			const leaderboard::board_entry_t& wr = entries[ 0 ];

			return wr.m_score == 2243 && wr.m_rank == 1 && wr.m_portals == -1 &&
			       std::strcmp( wr.m_runners[ 0 ].m_profile, "76561198795823814" ) == 0 &&
			       wr.m_runners[ 0 ].m_changelog_id == 348449 &&
			       std::strcmp( wr.m_runners[ 0 ].m_name, "Zonji" ) == 0 &&
			       std::strcmp( wr.m_timestamp, "2026-06-12T17:42:44" ) == 0;
		}

		bool test_parse_bad_bodies( ) {
			std::vector< leaderboard::board_entry_t > entries;
			const char                                html[]{ "<html>502 Bad Gateway</html>" };
			const char                                object[]{ "{}" };

			// not JSON, not a list, and an entry without a score.
			return !leaderboard::parse_sp_board( html, sizeof( html ) - 1, entries ) && entries.empty( ) &&
			       !leaderboard::parse_sp_board( object, 2, entries ) &&
			       leaderboard::parse_sp_board( "[{\"rank\":1}]", 12, entries ) && entries.empty( );
		}

		// --- urls, demos, cache ---

		bool test_urls( ) {
			// boards, demos, profiles and the changelog.
			const char* base = "https://preview.portal2.sr/";
			if( leaderboard::sp_board_url( base, "47458" ) != "https://preview.portal2.sr/api/v1/map/sp/47458" ||
			    leaderboard::coop_board_url( base, "47825" ) != "https://preview.portal2.sr/api/v1/map/coop/47825" )
				return false;

			if( leaderboard::demo_url( base, 166711 ) != "https://preview.portal2.sr/api/v1/demos/166711/file" )
				return false;

			if( leaderboard::scores_url( base, "76561198795823814" ) !=
			        "https://preview.portal2.sr/api/v1/profile/scores/76561198795823814" ||
			    leaderboard::changelog_url( base, "76561198795823814", "47756" ) !=
			        "https://preview.portal2.sr/api/v1/"
			        "changelog?profile_number=76561198795823814&chamber=47756&limit=64" )
				return false;

			if( leaderboard::profile_page_url( base, "76561198795823814" ) !=
			        "https://preview.portal2.sr/profile/76561198795823814" ||
			    !leaderboard::profile_page_url( base, "" ).empty( ) )
				return false;

			// bad ids give no address.
			if( !leaderboard::changelog_url( base, "7656&x=1", "47756" ).empty( ) ||
			    !leaderboard::changelog_url( base, "76561198795823814", "" ).empty( ) ||
			    !leaderboard::scores_url( base, nullptr ).empty( ) )
				return false;

			// the old boards.
			if( leaderboard::old_chamber_url( "https://board.portal2.sr", "47458" ) !=
			        "https://board.portal2.sr/chamber/47458/json" ||
			    leaderboard::old_demo_url( "https://board.portal2.sr", 348449 ) !=
			        "https://board.portal2.sr/getDemo?id=348449" )
				return false;

			// ids go into paths, so nothing but digits gets through.
			return leaderboard::sp_board_url( base, "../admin" ).empty( ) &&
			       leaderboard::demo_url( base, 0 ).empty( ) && leaderboard::sp_board_url( nullptr, "47458" ).empty( );
		}

		bool test_demo_header( ) {
			// a demo, a web page, too short and nothing.
			const char good[]{ "HL2DEMO\0\x04\0\0\0" };
			const char bad[]{ "<!DOCTYPE html>" };

			return leaderboard::demo_header_valid( good, sizeof( good ) ) &&
			       !leaderboard::demo_header_valid( bad, sizeof( bad ) ) &&
			       !leaderboard::demo_header_valid( good, 7 ) && !leaderboard::demo_header_valid( nullptr, 8 );
		}

		bool test_cache_rules( ) {
			// fresh only within the time, and never from the future or never fetched.
			if( !leaderboard::cache_fresh( 1000, 1100, 300 ) || leaderboard::cache_fresh( 1000, 1300, 300 ) ||
			    leaderboard::cache_fresh( 2000, 1000, 300 ) || leaderboard::cache_fresh( 0, 10, 300 ) )
				return false;

			// least recently used goes first; the new download stays.
			const std::vector< leaderboard::cached_file_t > files{
			    { "a", 40, 3 }, { "b", 40, 1 }, { "c", 40, 2 }, { "new", 40, 0 } };
			const std::vector< std::string > evict = leaderboard::files_to_evict( files, 90, "new" );

			return evict.size( ) == 2 && evict[ 0 ] == "b" && evict[ 1 ] == "c" &&
			       leaderboard::files_to_evict( files, 1000, "new" ).empty( );
		}

		// --- real requests ---

		// a request's sink: keeps the reply.
		bool append_reply( void* context, const void* data, std::size_t size ) {
			static_cast< std::string* >( context )->append( static_cast< const char* >( data ), size );
			return true;
		}

		// a sink that keeps what it got and stops the download.
		bool refuse_reply( void* context, const void* data, std::size_t size ) {
			static_cast< std::string* >( context )->append( static_cast< const char* >( data ), size );
			return false;
		}

		// opt-in: an empty file named p2sr_live_tests in the working directory asks the real boards once (CI never
		// creates it). a file, not an environment variable, needs no compiler-specific code.
		bool test_live_smoke( ) {
			// only when asked for.
			std::error_code error;

			if( !fs::exists( "p2sr_live_tests", error ) )
				return true;

			if( !os::http_available( ) ) {
				std::printf( "live: no http stack\n" );
				return false;
			}

			// a real board.
			std::string        body;
			os::http_request_t request{ };
			const std::string  url = leaderboard::sp_board_url( Leaderboard::default_base_url, "47458" );
			request.m_url          = url.c_str( );
			request.m_user_agent   = "P2SR-Client/live-test";
			request.m_timeout_ms   = 15000;
			request.m_sink         = &append_reply;

			request.m_sink_context = &body;

			const os::http_response_t                 response = os::http_get( request );
			std::vector< leaderboard::board_entry_t > entries;

			const bool parsed = leaderboard::parse_sp_board( body.data( ), body.size( ), entries );
			std::printf( "live: board %s %d, %zu bytes, %zu entries\n", os::http_status_name( response.m_status ),
			             response.m_code, body.size( ), entries.size( ) );

			// a real demo's header, cancelled after the first chunk.
			std::string        head;
			const std::string  demo = leaderboard::demo_url( Leaderboard::default_base_url, 166711 );
			os::http_request_t demo_request{ };
			demo_request.m_url          = demo.c_str( );
			demo_request.m_user_agent   = "P2SR-Client/live-test";
			demo_request.m_timeout_ms   = 15000;
			demo_request.m_sink_context = &head;
			demo_request.m_sink         = &refuse_reply;

			const os::http_response_t demo_response = os::http_get( demo_request );
			const bool                demo_valid    = leaderboard::demo_header_valid( head.data( ), head.size( ) );
			std::printf( "live: demo %s %d, header %s\n", os::http_status_name( demo_response.m_status ),
			             demo_response.m_code, demo_valid ? "HL2DEMO" : "invalid" );

			return response.m_status == os::http_status_t::ok && parsed && !entries.empty( ) && demo_valid;
		}

		void cancel_soon( std::atomic_bool* cancel ) {
			std::this_thread::sleep_for( std::chrono::milliseconds{ 200 } );
			*cancel = true;
		}

		// whether the headers are there, and as much after them as they say.
		bool whole_request( const std::string& request ) {
			const std::size_t end = request.find( "\r\n\r\n" );
			if( end == std::string::npos )
				return false;

			const std::string length_header = "Content-Length: ";
			const std::size_t length        = request.find( length_header );
			const std::size_t size          = length < end ? std::stoul( request.substr( length + length_header.size( ) ) ) : 0;

			return request.size( ) >= end + 4 + size;
		}

		// a server on this machine for one request: once it has the request it sends reply, and closes the connection if
		// asked to. an empty reply never answers.
		void answer_once( livesplit_socket_t listener, const std::string* reply, bool closes,
		                  livesplit_socket_t* connection, std::string* request ) {
			for( int step = 0; step < 500 && *connection == LIVESPLIT_NO_SOCKET; ++step ) {
				*connection = livesplit_os_accept( listener );
				livesplit_os_sleep( 10 );
			}

			// the whole request first.
			for( int step = 0; step < 500 && !whole_request( *request ); ++step ) {
				char               buffer[ 512 ];
				const std::int32_t received = livesplit_os_receive( *connection, buffer, sizeof( buffer ) );
				if( received < 0 )
					return;

				request->append( buffer, static_cast< std::size_t >( received ) );
				livesplit_os_sleep( 10 );
			}

			livesplit_os_send( *connection, reply->data( ), reply->size( ), 5000 );

			if( closes ) {
				livesplit_os_close( *connection );
				*connection = LIVESPLIT_NO_SOCKET;
			}
		}

		struct local_answer_t {
			os::http_response_t       m_response;
			std::string               m_body;
			std::string               m_request;  // as the server got it
			std::chrono::milliseconds m_waited{ };
		};

		// one real request to such a server. a request that is to be cancelled is, shortly after its start; for any other
		// the server closes the connection after its reply. with a form it is a POST.
		local_answer_t ask_local_server( const std::string& reply, bool cancelled, const std::string& form = "" ) {
			local_answer_t           out;
			const livesplit_socket_t listener   = livesplit_os_listen( "127.0.0.1", 0 );
			livesplit_socket_t       connection = LIVESPLIT_NO_SOCKET;
			const std::string        url        = "http://127.0.0.1:" + std::to_string( livesplit_os_bound_port( listener ) ) + "/";

			std::atomic_bool   cancel{ };
			os::http_request_t request{ };
			request.m_url          = url.c_str( );
			request.m_user_agent   = "P2SR-Client/test";
			request.m_timeout_ms   = 30000;
			request.m_sink         = &append_reply;
			request.m_sink_context = &out.m_body;
			request.m_cancel       = cancelled ? &cancel : nullptr;

			// ask, with the server and the cancel on threads of their own.
			const auto  start = std::chrono::steady_clock::now( );
			std::thread server{ &answer_once, listener, &reply, !cancelled, &connection, &out.m_request };
			std::thread quit{ &cancel_soon, &cancel };

			if( form.empty( ) )
				out.m_response = os::http_get( request );
			else
				out.m_response = os::http_post( { request, "application/x-www-form-urlencoded", form.data( ), form.size( ) } );

			out.m_waited =
			    std::chrono::duration_cast< std::chrono::milliseconds >( std::chrono::steady_clock::now( ) - start );

			quit.join( );
			server.join( );
			livesplit_os_close( connection );
			livesplit_os_close( listener );

			return out;
		}

		// an answer longer than one read arrives whole, with its headers.
		bool test_http_answer( ) {
			if( !os::http_available( ) || !livesplit_os_startup( ) )
				return true;

			const std::string    body( 200000, 'x' );
			const std::string    reply  = "HTTP/1.1 200 OK\r\nETag: \"one\"\r\nContent-Length: 200000\r\n\r\n" + body;
			const local_answer_t answer = ask_local_server( reply, false );
			livesplit_os_cleanup( );

			return answer.m_response.m_status == os::http_status_t::ok && answer.m_response.m_code == 200 &&
			       answer.m_response.m_etag == "\"one\"" && answer.m_response.m_received == body.size( ) &&
			       answer.m_body == body;
		}

		// a POST sends its body as it is, zeros too, with its type and size, and is answered like a GET.
		bool test_http_post( ) {
			if( !os::http_available( ) || !livesplit_os_startup( ) )
				return true;

			const std::string    form( "steamid=1&\0count=10", 19 );
			const std::string    reply  = "HTTP/1.1 200 OK\r\nContent-Length: 4\r\n\r\ndone";
			const local_answer_t answer = ask_local_server( reply, false, form );
			livesplit_os_cleanup( );

			const std::string& request = answer.m_request;
			const std::size_t  end     = request.find( "\r\n\r\n" );

			checks_t check;
			check( answer.m_response.m_status == os::http_status_t::ok && answer.m_body == "done" );
			check( request.rfind( "POST / HTTP/1.1\r\n", 0 ) == 0 && request.substr( end + 4 ) == form );
			check( request.find( "Content-Type: application/x-www-form-urlencoded\r\n" ) < end );
			check( request.find( "Content-Length: 19\r\n" ) < end );

			// a size without a body isn't sent.
			os::http_post_t broken{ };
			broken.m_body_size = 1;
			check( os::http_post( broken ).m_error == "no body" );

			return check.m_passed;
		}

		// a form goes to no other address: a redirect ends the request with its code. a GET follows it, here to a port
		// that nobody answers on.
		bool test_http_redirect( ) {
			if( !os::http_available( ) || !livesplit_os_startup( ) )
				return true;

			checks_t check;
			for( const char* status : { "302 Found", "307 Temporary Redirect", "308 Permanent Redirect" } ) {
				const std::string reply = std::string{ "HTTP/1.1 " } + status +
				                          "\r\nLocation: http://127.0.0.1:1/\r\nContent-Length: 0\r\n\r\n";

				const os::http_response_t posted = ask_local_server( reply, false, "key=secret" ).m_response;
				check( posted.m_status == os::http_status_t::http_error && posted.m_code == std::atoi( status ) );
			}

			const std::string moved = "HTTP/1.1 302 Found\r\nLocation: http://127.0.0.1:1/\r\nContent-Length: 0\r\n\r\n";
			check( ask_local_server( moved, false ).m_response.m_status == os::http_status_t::network_error );

			livesplit_os_cleanup( );

			return check.m_passed;
		}

		// a body as Content-Encoding: gzip has it, here without making it smaller.
		std::string packed_body( const std::string& body ) {
			std::string packed( "\x1f\x8b\x08\0\0\0\0\0\0\xff", 10 );
			packed += deflate_stored( body );
			put32( packed, crc32( body.data( ), body.size( ) ) );
			put32( packed, static_cast< std::uint32_t >( body.size( ) ) );

			return packed;
		}

		// what a server sends before it closes the connection, and how that ends.
		struct ending_t {
			const char*       m_name;
			std::string       m_headers;
			std::string       m_sent;
			os::http_status_t m_status;
		};

		// whether the request ends like that, with body when it is an answer.
		bool ends_so( const ending_t& ending, const std::string& body ) {
			const std::string    reply  = "HTTP/1.1 200 OK\r\n" + ending.m_headers + "\r\n" + ending.m_sent;
			const local_answer_t answer = ask_local_server( reply, false );
			const bool           whole  = ending.m_status != os::http_status_t::ok || answer.m_body == body;

			const bool right = answer.m_response.m_status == ending.m_status && whole;
			if( !right )
				std::printf( "  %s: %s (%s), %zu bytes\n", ending.m_name,
				             os::http_status_name( answer.m_response.m_status ), answer.m_response.m_error.c_str( ),
				             answer.m_body.size( ) );

			return right;
		}

		// an answer that ends before its announced size is none. without a size, or packed, which has the size of the packed
		// bytes, it arrives whole.
		bool test_http_ending( ) {
			if( !os::http_available( ) || !livesplit_os_startup( ) )
				return true;

			// 1000 bytes, the same packed, and the same packed as small as they get.
			const std::string body( 1000, 'x' );
			const std::string packed = packed_body( body );
			const std::string small( "\x1f\x8b\x08\0\0\0\0\0\x02\xff\xab\xa8\x18\x05\xa3\x60\x14\x0c\x77\0\0\xe6\xc9\x41\x3b\xe8\x03\0\0",
			                         29 );

			const std::string size        = "Content-Length: ";
			const std::string packed_size = "Content-Encoding: gzip\r\n" + size;
			const std::string chunked     = "Transfer-Encoding: chunked\r\n";
			const auto        whole       = os::http_status_t::ok;
			const auto        cut         = os::http_status_t::network_error;

			const ending_t endings[]{
			    { "cut short", size + "1000\r\n", body.substr( 0, 600 ), cut },
			    { "without a size", "", body, whole },
			    { "packed", packed_size + std::to_string( packed.size( ) ) + "\r\n", packed, whole },
			    { "packed small", packed_size + std::to_string( small.size( ) ) + "\r\n", small, whole },
			    { "packed, cut short", packed_size + std::to_string( packed.size( ) ) + "\r\n", packed.substr( 0, 600 ), cut },
			    { "in pieces", chunked, "3e8\r\n" + body + "\r\n0\r\n\r\n", whole },
			    { "in pieces, cut short", chunked, "3e8\r\n" + body + "\r\n", cut },
			};

			bool passed{ true };
			for( const ending_t& ending : endings )
				passed = ends_so( ending, body ) && passed;

			livesplit_os_cleanup( );

			return passed;
		}

		// a request ends when it is cancelled, not after its timeout, whether the server never answers or stops in the
		// middle of the body: a game that quits waits for it.
		bool test_http_cancel_while_waiting( ) {
			if( !os::http_available( ) || !livesplit_os_startup( ) )
				return true;

			bool passed = true;
			for( const char* reply : { "", "HTTP/1.1 200 OK\r\nContent-Length: 100\r\n\r\nhello" } ) {
				const local_answer_t answer = ask_local_server( reply, true );
				passed                      = passed && answer.m_response.m_status == os::http_status_t::cancelled &&
				         answer.m_waited < std::chrono::seconds{ 15 };
			}

			livesplit_os_cleanup( );

			return passed;
		}

		constexpr test_t tests[]{
		    { "http answer", test_http_answer },
		    { "http post", test_http_post },
		    { "http redirect", test_http_redirect },
		    { "http ending", test_http_ending },
		    { "http cancel while waiting", test_http_cancel_while_waiting },
		    { "json values", test_json_values },
		    { "json strings", test_json_strings },
		    { "json errors", test_json_errors },
		    { "json typed reads", test_json_typed_reads },
		    { "board chapters", test_parse_chapters },
		    { "board maps", test_parse_maps },
		    { "board sp", test_parse_sp_board },
		    { "board coop", test_parse_coop_board },
		    { "board scores", test_parse_scores },
		    { "board changelog", test_parse_changelog },
		    { "board run segments", test_parse_segments },
		    { "board timestamps", test_timestamps },
		    { "board old chamber", test_parse_old_chamber },
		    { "board bad bodies", test_parse_bad_bodies },
		    { "board urls", test_urls },
		    { "board demo header", test_demo_header },
		    { "board cache rules", test_cache_rules },
		    { "board live smoke (opt-in)", test_live_smoke },
		};
	}

	const add_tests_t add{ tests };
}
