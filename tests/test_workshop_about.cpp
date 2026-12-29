#include "tests.h"

#include "callback.h"
#include "clock.h"
#include "http.h"
#include "test_support.h"
#include "version.h"
#include "workshop/comments.h"
#include "workshop/map_about.h"
#include "workshop/map_details.h"
#include "workshop/stranger_text.h"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

// what the Workshop page's card says about a map: strangers' texts as plain ones, the comments of Steam's web address,
// and what the card shows of the answers.
namespace p2sr::tests {
	namespace {
		using namespace workshop;

		// -- texts --

		bool test_clean_lines( ) {
			checks_t check;

			check( clean_line( "  Funnel\nVision\t", "none" ) == "Funnel Vision" );
			check( clean_line( "<b>{{ name }}</b>", "none" ) == "<b>{{ name }}</b>" );
			check( clean_line( "\xE2\x80\xAEturned\xE2\x80\x8B", "none" ) == "turned" );
			check( clean_line( "\xD0\x9B\xE3\x83\x9D", "none" ) == "\xD0\x9B\xE3\x83\x9D" );
			check( clean_line( "cut\xE3", "none" ) == "cut\xEF\xBF\xBD" );
			check( clean_line( " \n\xE2\x80\x8B ", "none" ) == "none" );

			return check.m_passed;
		}

		// Steam's tags leave their words.
		bool test_plain_tags( ) {
			checks_t check;

			check( plain_text( "[h1]Relay[/h1]\nTwo [b]big[/b] [I]rooms[/I]." ) == "Relay\nTwo big rooms." );
			check( plain_text( "[list]\n[*]Lasers\n[*] Cubes\n[/list]Go" ) == "\xE2\x80\xA2 Lasers\n\xE2\x80\xA2 Cubes\nGo" );
			check( plain_text( "one\n[h2]Two[/h2]\n\nthree" ) == "one\n\xC2\xA0\nTwo\n\xC2\xA0\nthree" );
			check( plain_text( "a [url=https://example.com/a?b=1]link[/url] b" ) == "a link b" );
			check( plain_text( "a[img]https://example.com/x.png[/img] b[hr][/hr]c" ) == "a b\nc" );
			check( plain_text( "[table][tr][th]Name[/th][th]Time[/th][/tr][tr][td]One[/td][td]9.41[/td][/tr][/table]" ) ==
			       "Name \xC2\xB7 Time\nOne \xC2\xB7 9.41" );
			check( plain_text( "[quote=Chell]so[/quote][code]x[/code]" ) == "so\nx" );
			check( plain_text( "[spoiler][u]It [strike]was[/strike] is[/u][/spoiler]" ) == "It was is" );

			return check.m_passed;
		}

		// unclosed and nested tags, brackets that are none, and what clean_line takes out too.
		bool test_plain_garbage( ) {
			checks_t check;

			check( plain_text( "[b]never [url=https://example.com ends" ) == "never [url=https://example.com ends" );
			check( plain_text( "[img]no end" ) == "no end" );
			check( plain_text( "[/b][/list][*][*]" ).empty( ) );
			check( plain_text( "[[b]x[/b]] [ ] [] [1] [bold] [" ) == "[x] [ ] [] [1] [bold] [" );
			check( plain_text( "<b>{{ text }}</b> &amp;" ) == "<b>{{ text }}</b> &amp;" );
			check( plain_text( "\r\n\r\none\r\n\r\n\r\n\r\ntwo  \t three\n\n" ) == "one\n\xC2\xA0\ntwo three" );
			check( plain_text( "\xE2\x80\xAEturned\x01\xE2\x80\xA8next\xE3" ) == "turned\nnext\xEF\xBF\xBD" );

			// thousands of openings end in time too.
			std::string many;
			for( int count = 0; count < 2000; ++count )
				many += "[img]";

			check( plain_text( many ).empty( ) );

			return check.m_passed;
		}

		// -- the comments' answer --

		// as Steam answers, with made-up people.
		constexpr const char* two_comments{
		    R"({"response":{"comments":[)"
		    R"({"gidcomment":"501","steamid":"5","timestamp":1778771488,"text":"[b]Great[/b] map\nThanks","upvotes":2},)"
		    R"({"gidcomment":"500","steamid":"6","timestamp":1778000000,"text":"nice","gidparentcomment":"0"},)"
		    R"({"gidcomment":"499","steamid":"7","timestamp":1777000000,"text":"[img]x[/img]","gidparentcomment":"0"}],)"
		    R"("start":0,"count":3,"total_count":287,"commentthreadid":"9"}})" };

		bool test_comment_answers( ) {
			checks_t       check;
			map_comments_t comments;

			check( parse_comments( two_comments, comments ) && comments.m_total == 287 && comments.m_newest.size( ) == 2 );
			check( comments.m_newest[ 0 ].m_text == "Great map\nThanks" && comments.m_newest[ 0 ].m_author_id == 5 &&
			       comments.m_newest[ 0 ].m_written == 1778771488 );

			// nobody wrote one.
			check( parse_comments( R"({"response":{}})", comments ) && comments.m_total == 0 && comments.m_newest.empty( ) );

			// another shape, or none.
			check( !parse_comments( "", comments ) );
			check( !parse_comments( "<html>Method not allowed</html>", comments ) );
			check( !parse_comments( std::string( two_comments ).substr( 0, 200 ), comments ) );
			check( !parse_comments( R"({"error":"no"})", comments ) );
			check( !parse_comments( R"({"response":[]})", comments ) );
			check( !parse_comments( R"({"response":{"comments":"many"}})", comments ) );
			check( parse_comments( R"({"response":{"comments":[1,null,{}]}})", comments ) && comments.m_newest.empty( ) );

			return check.m_passed;
		}

		// -- the request --

		// Steam's web address, which holds each answer back until it may go.
		struct server_t {
			std::string                m_answer = two_comments;
			os::http_status_t          m_status{ os::http_status_t::ok };
			std::atomic_bool           m_silent{ };
			std::atomic_int            m_finished{ };
			std::mutex                 m_mutex;
			std::vector< std::string > m_forms;
			std::string                m_agent;

			os::http_response_t answer( const os::http_post_t& post ) {
				{
					const std::lock_guard lock{ m_mutex };
					m_forms.emplace_back( static_cast< const char* >( post.m_body ), post.m_body_size );
					m_agent = post.m_request.m_user_agent;
				}

				while( m_silent && !*post.m_request.m_cancel )
					std::this_thread::sleep_for( std::chrono::milliseconds( 1 ) );

				os::http_response_t response;
				response.m_status = *post.m_request.m_cancel ? os::http_status_t::cancelled : m_status;

				if( response.m_status == os::http_status_t::ok )
					post.m_request.m_sink( post.m_request.m_sink_context, m_answer.data( ), m_answer.size( ) );

				++m_finished;

				return response;
			}

			std::size_t asked( ) {
				const std::lock_guard lock{ m_mutex };

				return m_forms.size( );
			}
		};

		// false when they didn't come, though the server is done with all it was asked.
		bool wait_for( Comments& source, server_t& server, int finished, map_comments_t& comments ) {
			const auto deadline = std::chrono::steady_clock::now( ) + std::chrono::seconds( 10 );

			while( std::chrono::steady_clock::now( ) < deadline ) {
				if( source.take( comments ) )
					return true;

				if( server.m_finished == finished )
					break;

				std::this_thread::sleep_for( std::chrono::milliseconds( 1 ) );
			}

			// the worker still reads the last answer.
			std::this_thread::sleep_for( std::chrono::milliseconds( 50 ) );

			return source.take( comments );
		}

		// one request for each map, and nothing in it about the player.
		bool test_comment_requests( ) {
			server_t       server;
			Comments       source;
			map_comments_t comments;
			checks_t       check;
			source.set_transport( member_callback< &server_t::answer >, &server );

			source.ask( 104, 77 );
			check( wait_for( source, server, 1, comments ) && comments.m_item == 104 && comments.m_newest.size( ) == 2 );
			check( !source.take( comments ) && server.asked( ) == 1 );
			check( server.m_forms[ 0 ] == "steamid=77&comment_thread_type=5&gidfeature=104&count=10" &&
			       server.m_agent == user_agent( ) );

			// refused, broken and too long: nothing comes.
			server.m_status = os::http_status_t::http_error;
			source.ask( 105, 77 );
			check( !wait_for( source, server, 2, comments ) );

			server.m_status = os::http_status_t::ok;
			server.m_answer = "{";
			source.ask( 106, 77 );
			check( !wait_for( source, server, 3, comments ) );

			server.m_answer = std::string( Comments::max_answer_size, ' ' ) + two_comments;
			source.ask( 107, 77 );
			check( !wait_for( source, server, 4, comments ) );

			return check.m_passed;
		}

		// a newer question ends the one before, and so does closing the page.
		bool test_comment_stops( ) {
			server_t       server;
			Comments       source;
			map_comments_t comments;
			checks_t       check;
			source.set_transport( member_callback< &server_t::answer >, &server );

			server.m_silent = true;
			source.ask( 104, 77 );

			while( server.asked( ) == 0 )
				std::this_thread::sleep_for( std::chrono::milliseconds( 1 ) );

			server.m_silent = false;
			source.ask( 105, 77 );
			check( wait_for( source, server, 2, comments ) && comments.m_item == 105 );

			// closed: the transfer ends, and no answer is left behind.
			server.m_silent = true;
			source.ask( 106, 77 );
			source.stop( );
			source.remove( );
			check( !source.take( comments ) );

			return check.m_passed;
		}

		// -- the card --

		map_details_t make_details( std::uint64_t item, const char* description ) {
			map_details_t details;
			details.m_item        = item;
			details.m_description = description;
			details.m_updated     = 1700000000;
			details.m_votes_up    = 960;
			details.m_votes_down  = 40;
			details.m_subscribers = 1234567;

			return details;
		}

		map_comments_t make_comments( std::uint64_t item, std::int64_t total ) {
			map_comments_t comments;
			comments.m_item  = item;
			comments.m_total = total;

			if( total > 0 )
				comments.m_newest.push_back( { 5, "", unix_time( ) - 7200, "Great map" } );

			return comments;
		}

		// the facts and the description first, the comments under them later, and a name when it comes.
		bool test_about_answers( ) {
			MapAbout                 about;
			const MapAbout::shown_t& shown = about.shown( );
			checks_t                 check;

			check( about.show( 1, false ) && shown.m_waiting && !shown.m_described && text_is( shown.m_rating, "\xE2\x80\x94" ) );
			check( !about.show( 1, false ) );

			const std::int32_t turn = shown.m_turn;
			about.set_details( make_details( 1, "Two rooms" ) );
			check( shown.m_described && !shown.m_waiting && text_is( shown.m_description, "Two rooms" ) );
			check( text_is( shown.m_rating, "96%" ) && text_is( shown.m_votes, "1,000" ) );
			check( text_is( shown.m_subscribers, "1,234,567" ) && text_is( shown.m_updated, "2023-11-14" ) );
			check( shown.m_turn == turn + 1 && !shown.m_commented && about.lacks_answers( ) );

			// what is there stays where it is.
			about.set_comments( make_comments( 1, 287 ) );
			check( shown.m_commented && shown.m_row_count == 1 && text_is( shown.m_comments, "The newest 1 of 287" ) );
			check( text_is( shown.m_rows[ 0 ].m_text, "Great map" ) && text_is( shown.m_rows[ 0 ].m_written, "2 h ago" ) );
			check( shown.m_turn == turn + 1 && !about.lacks_answers( ) );

			about.set_author( 5, "Chell" );
			check( text_is( shown.m_rows[ 0 ].m_author, "Chell" ) );

			return check.m_passed;
		}

		// nothing of a map shows under another one, and going back to it asks nothing.
		bool test_about_other_map( ) {
			MapAbout                 about;
			const MapAbout::shown_t& shown = about.shown( );
			checks_t                 check;

			about.show( 1, false );
			about.set_details( make_details( 1, "The first" ) );
			about.set_comments( make_comments( 1, 1 ) );
			about.show( 2, false );
			check( !shown.m_described && !shown.m_commented && shown.m_row_count == 0 &&
			       text_is( shown.m_subscribers, "\xE2\x80\x94" ) );

			// a late answer for a map that isn't shown any more is only kept.
			about.show( 3, false );
			about.set_details( make_details( 2, "The second" ) );
			about.set_comments( make_comments( 2, 0 ) );
			about.fail( 2 );
			check( shown.m_waiting && !shown.m_commented );

			check( !about.show( 2, false ) && text_is( shown.m_description, "The second" ) && text_is( shown.m_comments, "None yet" ) );
			check( !about.show( 1, false ) && text_is( shown.m_description, "The first" ) && shown.m_row_count == 1 );

			// the oldest ones make room, and a new opening asks anew.
			for( std::uint64_t item = 10; item < 10 + MapAbout::kept_maps; ++item )
				about.set_details( make_details( item, "" ) );

			check( about.show( 2, false ) );
			about.clear( );
			check( about.show( 10, false ) );

			return check.m_passed;
		}

		// a map without a description, without a page that is known, without Steam, and without an answer.
		bool test_about_nothing( ) {
			MapAbout                 about;
			const MapAbout::shown_t& shown = about.shown( );
			checks_t                 check;

			about.show( 1, false );
			about.set_details( make_details( 1, "" ) );
			check( !shown.m_described && !shown.m_waiting && text_is( shown.m_description, "This map has no description." ) );

			check( !about.show( 0, false ) && !about.lacks_answers( ) && !shown.m_waiting );
			check( !about.show( 2, true ) && !about.lacks_answers( ) && !shown.m_waiting && !shown.m_commented );

			// Steam is back, but doesn't answer. the next time the map is marked, it is asked again.
			check( about.show( 2, false ) );
			about.fail( 2 );
			check( !shown.m_waiting && text_is( shown.m_description, "Steam didn't give the description." ) );
			about.show( 1, false );
			check( about.show( 2, false ) && shown.m_waiting );

			// a map nobody voted on.
			map_details_t unknown;
			unknown.m_item = 2;
			about.set_details( std::move( unknown ) );
			check( text_is( shown.m_votes, "0" ) && text_is( shown.m_rating, "\xE2\x80\x94" ) &&
			       text_is( shown.m_subscribers, "\xE2\x80\x94" ) && text_is( shown.m_updated, "\xE2\x80\x94" ) );

			return check.m_passed;
		}

		constexpr test_t tests[]{
		    { "workshop clean lines", test_clean_lines },
		    { "workshop plain tags", test_plain_tags },
		    { "workshop plain garbage", test_plain_garbage },
		    { "workshop comment answers", test_comment_answers },
		    { "workshop comment requests", test_comment_requests },
		    { "workshop comment stops", test_comment_stops },
		    { "workshop about answers", test_about_answers },
		    { "workshop about other map", test_about_other_map },
		    { "workshop about nothing", test_about_nothing },
		};
	}

	test_table_t workshop_about_tests( ) noexcept {
		return make_table( tests );
	}
}
