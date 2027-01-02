#include "board_maps.h"
#include "board_submit/board_submit.h"
#include "boards/boards.h"
#include "callback.h"
#include "config.h"
#include "demos/demos.h"
#include "demos/engine_demo_recorder.h"
#include "events.h"
#include "fake_game/fake_recorder.h"
#include "fake_game/printed.h"
#include "fake_game/test_client.h"
#include "leaderboard.h"
#include "private_member.h"
#include "test_support.h"
#include "tests.h"

#include <atomic>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

// the account on the boards and submitting runs: the key and its files, the form, the rules, the queue, and the whole
// of it against a fake board in memory. nothing here reaches a real board, and every key is made up.
namespace p2sr::tests {
	using board_submit::BoardSubmit;

	namespace {
		// whether its worker is at something, or has told something that wasn't heard yet.
		std::atomic_bool BoardSubmit::* g_working{ };
		std::atomic_bool BoardSubmit::* g_has_news{ };

		// the boards it sends to, and what it does with a pasted text.
		std::string ( BoardSubmit::*g_base_url )( ) const { };
		void ( BoardSubmit::*g_take_key )( const std::string& text ){ };
	}

	template struct private_member_t< g_working, &BoardSubmit::m_working >;
	template struct private_member_t< g_has_news, &BoardSubmit::m_has_news >;
	template struct private_member_t< g_base_url, &BoardSubmit::base_url >;
	template struct private_member_t< g_take_key, &BoardSubmit::take_key >;

	namespace {
		using namespace board_submit;

		constexpr const char* fake_key{ "TestKey0123456789abcdefABCDEF0001" };
		constexpr const char* other_key{ "TestKey0123456789abcdefABCDEF0002" };
		constexpr const char* fake_url{ "http://127.0.0.1:5000" };
		constexpr const char* fake_host{ "127.0.0.1:5000" };
		constexpr const char* key_file{ "autosubmit_beta.key" };

		constexpr const char* map{ "sp_a1_intro3" };
		constexpr float       interval{ 1.0f / 60.0f };

		// a key file as the boards hand it out.
		std::string key_file_text( const std::string& key, const std::string& host = fake_host ) {
			return host + "\n" + key + "\n";
		}

		bool same( const char* text, const char* expected ) {
			return text && std::strcmp( text, expected ) == 0;
		}

		// -- a fake board --

		// one form field or file it was sent.
		struct field_t {
			std::string m_name;
			std::string m_file_name;
			std::string m_value;
		};

		// the text after start in headers, up to the next quote.
		std::string quoted_after( const std::string& headers, const char* start ) {
			const std::size_t at = headers.find( start );
			if( at == std::string::npos )
				return { };

			const std::size_t begin = at + std::strlen( start );

			return headers.substr( begin, headers.find( '"', begin ) - begin );
		}

		// the parts of a multipart/form-data body, read back.
		std::vector< field_t > read_form( const std::string& content_type, const std::string& body ) {
			const std::string start{ "multipart/form-data; boundary=" };
			if( content_type.compare( 0, start.size( ), start ) != 0 )
				return { };

			const std::string      delimiter = "--" + content_type.substr( start.size( ) );
			std::vector< field_t > fields;

			for( std::size_t part = body.find( delimiter ); part != std::string::npos; ) {
				const std::size_t head  = part + delimiter.size( );
				const std::size_t blank = body.find( "\r\n\r\n", head );
				const std::size_t next  = body.find( "\r\n" + delimiter, head );
				if( blank == std::string::npos || next == std::string::npos )
					break;

				const std::string headers = body.substr( head, blank - head );
				fields.push_back( { quoted_after( headers, " name=\"" ), quoted_after( headers, "filename=\"" ),
				                    body.substr( blank + 4, next - blank - 4 ) } );
				part = next + 2;
			}

			return fields;
		}

		std::string value_of( const std::vector< field_t >& fields, const char* name ) {
			for( const field_t& field : fields ) {
				if( field.m_name == name )
					return field.m_value;
			}

			return { };
		}

		// the boards' /api-v2 as the boards answer it, in memory.
		struct fake_board_t {
			// how it is.
			std::string  m_key{ fake_key };                 // the key that works
			std::string  m_profile{ "76561190000000001" };  // whose it is
			std::int64_t m_pb{ };                           // their time in centiseconds; 0 for none
			bool         m_down{ };                         // no connection
			bool         m_blocked{ };                      // something in front of it says 403 to everybody
			std::int32_t m_submit_code{ };                  // auto-submit answers with this error

			// what it was sent.
			std::vector< std::string > m_urls;
			std::vector< std::string > m_agents;
			std::vector< field_t >     m_submitted;  // the last auto-submit
			std::size_t                m_submits{ };

			os::http_response_t post( const os::http_post_t& post );
		};

		os::http_response_t answer( const os::http_post_t& post, std::int32_t code, const std::string& body ) {
			os::http_response_t response{ };
			response.m_code   = code;
			response.m_status = code == 200 ? os::http_status_t::ok : os::http_status_t::http_error;

			if( code == 200 )
				post.m_request.m_sink( post.m_request.m_sink_context, body.data( ), body.size( ) );

			return response;
		}

		os::http_response_t fake_board_t::post( const os::http_post_t& post ) {
			const std::string url = post.m_request.m_url;
			m_urls.push_back( url );
			m_agents.emplace_back( post.m_request.m_user_agent );
			if( m_down )
				return { };

			if( m_blocked )
				return answer( post, 403, "" );

			// who is it?
			const std::string            body{ static_cast< const char* >( post.m_body ), post.m_body_size };
			const std::vector< field_t > fields = read_form( post.m_content_type, body );
			if( value_of( fields, "auth_hash" ) != m_key )
				return answer( post, 400, "User validation failed" );

			// what do they want?
			const std::string endpoint = url.substr( url.rfind( '/' ) + 1 );
			if( endpoint == "validate-user" )
				return answer( post, 200, "{\"userId\": \"" + m_profile + "\"}" );

			if( endpoint == "current-pb" )
				return answer( post, 200, m_pb ? "{\"id\": \"5\", \"score\": \"" + std::to_string( m_pb ) + "\"}" : "{}" );

			if( m_submit_code )
				return answer( post, m_submit_code, "No valid score provided" );

			++m_submits;
			m_submitted = fields;
			m_pb        = std::stoll( value_of( fields, "score" ) );

			return answer( post, 200, "{\"id\": 4242}" );
		}

		// the leaderboard's own requests never leave the test either.
		os::http_response_t no_get( void*, const os::http_request_t& ) {
			return { };
		}

		// -- a client that submits --

		std::size_t count_of( const std::string& text, const char* part ) {
			std::size_t count{ };
			for( std::size_t at = text.find( part ); at != std::string::npos; at = text.find( part, at + 1 ) )
				++count;

			return count;
		}

		struct rig_t {
			explicit rig_t( const char* name ) : m_folder( name ) {
			}

			TempFolder m_folder;

			// the board, the clock, and what the client said so far.
			std::mutex                  m_mutex;
			fake_board_t                m_board;
			std::atomic< std::int64_t > m_now{ 1000000 };
			Printed                     m_printed;
			std::string                 m_toasts;
			std::uint32_t               m_attempts{ };

			std::unique_ptr< TestClient > m_client;
			BoardSubmit*                  m_submit{ };
			std::size_t                   m_others{ };  // what else hears the frames

			os::http_response_t post( const os::http_post_t& post ) {
				const std::lock_guard lock{ m_mutex };
				return m_board.post( post );
			}

			std::int64_t now( ) {
				return m_now;
			}

			Config& config( ) {
				return m_client->config( );
			}

			// a scripted test's client with its fake board, or the player's own.
			bool start( bool test_mode = true ) {
				const std::string board = std::string{ BoardSubmit::test_url_setting } + " = \"" + fake_url + "\"\n";
				if( test_mode )
					put_file( m_folder.file( "settings.ini" ), "version = 3\n" + board );

				return restart( test_mode );
			}

			// the client closes, and another starts on the same user data.
			bool restart( bool test_mode = true ) {
				close( );
				m_client = std::make_unique< TestClient >( );
				m_client->set_user_data( m_folder.path( ) );
				m_client->config( ).load( m_folder.path( ) );

				if( test_mode )
					m_client->set_test_mode( );

				// nothing of it reaches a real board.
				m_submit = &m_client->get< BoardSubmit >( );
				m_submit->set_transport( member_callback< &rig_t::post >, this );
				m_submit->set_clock( member_callback< &rig_t::now >, this );
				m_client->get< Leaderboard >( ).set_transport( &no_get, nullptr );

				// in a map the boards don't wait for the Steam ID any more.
				m_client->game( ).enter( map );
				if( !m_client->start< Leaderboard, boards::Boards >( ) )
					return false;

				m_client->frame( );
				m_others = m_client->events( ).listener_count( event_t::frame );

				return m_client->start< BoardSubmit >( ) && settle( );
			}

			// as the client ends: what the worker didn't get to is written, and the settings are saved.
			void close( ) {
				if( !m_client )
					return;

				m_client->stop( );
				m_client->config( ).save( );
				m_toasts += m_client->toasts( );
				m_client.reset( );
			}

			bool hears_frames( ) {
				return m_client->events( ).listener_count( event_t::frame ) != m_others;
			}

			// a frame, this long after the last one.
			void frame( float seconds ) {
				m_client->events( ).dispatch( frame_event_t{ 0, seconds, &m_client->game( ).m_state } );
			}

			// a few frames, until the worker is done and everything it told was heard.
			bool settle( ) {
				// two looks at the clock at least.
				for( int look = 0; look < 5; ++look )
					frame( 1.0f );

				for( int wait = 0; wait < 1000; ++wait ) {
					const link_state_t state = m_submit->state( );
					const bool         idle  = !( m_submit->*g_working ) && !( m_submit->*g_has_news );
					if( idle && state != link_state_t::loading && state != link_state_t::checking )
						return true;

					std::this_thread::sleep_for( std::chrono::milliseconds{ 2 } );
					frame( 0.0f );
				}

				return false;
			}

			bool pass( std::int64_t seconds ) {
				m_now += seconds;
				return settle( );
			}

			bool press( std::size_t button ) {
				m_submit->press( button );
				return settle( );
			}

			// what Paste key does with the clipboard's text. a test's client never reads the clipboard itself.
			bool paste( const char* text ) {
				( m_submit->*g_take_key )( text );
				return settle( );
			}

			bool link( const char* key = fake_key ) {
				return same( m_submit->row( ).label( 1 ), "Paste key" ) && paste( key ) &&
				       m_submit->state( ) == link_state_t::linked;
			}

			// how often the clipboard had no key, as in a test it never has one.
			std::size_t pastes( ) const {
				return count_of( m_toasts + m_client->toasts( ), "There is no key in the clipboard" );
			}

			// a button of the account's row.
			const char* label( std::size_t button ) const {
				return m_submit->row( ).label( button );
			}

			// where the browser would be sent to for a key.
			std::string key_page( ) const {
				return key_page_url( ( m_submit->*g_base_url )( ) );
			}

			void switch_on( ) {
				config( ).set_toggle( config( ).find( submit_setting ), true );
			}

			std::string demo( ) {
				std::string bytes{ "HL2DEMO", 8 };
				bytes.resize( 2048, 'x' );

				const std::string path = m_folder.file( "sp_a1_intro3_9-41.dem" );
				write_file( path, bytes );

				return path;
			}

			// a finished run that counts, with its demo there already, or on its way when the path is empty.
			const char* finish( std::int32_t ticks );
			const char* finish( std::int32_t ticks, const std::string& demo_path );

			std::size_t requests( ) {
				const std::lock_guard lock{ m_mutex };
				return m_board.m_urls.size( );
			}

			std::size_t submits( ) {
				const std::lock_guard lock{ m_mutex };
				return m_board.m_submits;
			}

			std::string file( const char* name ) {
				return read_text( m_folder.file( name ) );
			}

			// a key shows nowhere but in the account's own file: not in what the client says or logs, nor in the
			// settings and the queue.
			bool leaked( const std::string& key ) {
				config( ).save( );

				std::string all = m_toasts + m_client->toasts( ) + m_printed.text( );
				all += m_submit->row( ).state_text( );
				all += m_submit->note( "", "" );
				all += m_submit->finish_line( );

				for( const char* name : { "settings.ini", "state.ini", BoardSubmit::queue_file } )
					all += file( name );

				return all.find( key ) != std::string::npos;
			}
		};

		run_check_t counting( ) {
			run_check_t check{ };
			check.m_finished  = true;
			check.m_verified  = true;
			check.m_saved     = true;
			check.m_board_map = true;
			check.m_faster    = true;
			return check;
		}

		const char* rig_t::finish( std::int32_t ticks ) {
			return finish( ticks, demo( ) );
		}

		const char* rig_t::finish( std::int32_t ticks, const std::string& demo_path ) {
			return m_submit->submit( counting( ), { map, ticks, interval, ++m_attempts, demo_path } );
		}

		// -- the parts --

		bool test_keys( ) {
			const bool forms = valid_key( fake_key ) && !valid_key( "short1234" ) && !valid_key( "TestKey0123456789-abc" ) &&
			                   valid_key( std::string( 128, 'a' ) ) && !valid_key( std::string( 129, 'a' ) );

			// the key alone, blanks and all, or this board's in a key file with several.
			const std::string both = key_file_text( other_key, "board.portal2.sr" ) + key_file_text( fake_key );
			const bool        read = key_from_text( std::string{ "  " } + fake_key + "\r\n", fake_host ) == fake_key &&
			                  key_from_text( both, fake_host ) == fake_key;

			// another board's, SAR's token for a third site, and text that is no key.
			const bool passed_over = key_from_text( key_file_text( other_key, "lp.portal2.sr" ), fake_host ).empty( ) &&
			                         key_from_text( "hello there", fake_host ).empty( ) &&
			                         key_from_text( "", fake_host ).empty( ) && key_from_text( both, "" ).empty( );

			const bool hints = key_hint( fake_key ) == "\xE2\x80\xA6"
			                                           "0001" &&
			                   key_hint( "" ).empty( );

			return forms && read && passed_over && hints;
		}

		bool test_addresses( ) {
			const bool hosts = host_of( "https://Preview.Portal2.sr/api" ) == "preview.portal2.sr" &&
			                   host_of( fake_url ) == fake_host && host_of( "ftp://a.b" ).empty( ) &&
			                   host_of( "https://user@evil.test/" ).empty( ) && host_of( "https://" ).empty( );

			const bool pages = key_page_url( "https://board.portal2.sr/" ) == "https://board.portal2.sr/editprofile" &&
			                   key_page_url( "" ).empty( );

			// a test's fake board is on its own computer.
			const bool fake = fake_board( fake_url ) && fake_board( "http://localhost:1" ) &&
			                  !fake_board( "https://127.0.0.1:8080" ) && !fake_board( "http://127.0.0.1" ) &&
			                  !fake_board( "http://127.0.0.1:80.evil.test" ) && !fake_board( "http://127.0.0.1:1@evil.test" ) &&
			                  !fake_board( "http://preview.portal2.sr:80" ) && !fake_board( "" );

			return hosts && pages && fake;
		}

		bool test_key_files( ) {
			namespace fs = std::filesystem;

			TempFolder folder{ "board_submit_files" };
			const auto pressed = fs::file_time_type::clock::now( );

			// each file, and how many seconds after the press it was written.
			struct file_t {
				const char* m_name;
				int         m_after;
			};
			const file_t files[]{
			    { "autosubmit_beta.key", -60 },      // an old download
			    { "autosubmit_beta (1).key", 10 },   // Chrome's name for the second
			    { "autosubmit_beta(2).key", 20 },    // Firefox's for the third
			    { "autosubmit_beta copy.key", 30 },  // not a download's name
			    { "autosubmit_beta (x).key", 30 },   // nor this
			    { "autosubmit.key", 30 },            // the other board's
			    { "autosubmit_beta.key.crdownload", 30 },
			};

			for( const file_t& file : files ) {
				const std::string path = folder.file( file.m_name );
				write_file( path, key_file_text( fake_key ) );
				fs::last_write_time( fs::u8path( path ), pressed + std::chrono::seconds{ file.m_after } );
			}

			const std::string newest = newest_key_file( folder.path( ), key_file, pressed );
			if( base_name( newest ) != "autosubmit_beta(2).key" || read_key_file( newest, fake_host ) != fake_key )
				return false;

			// nothing newer, no folder, and which name each board has.
			return newest_key_file( folder.path( ), key_file, pressed + std::chrono::seconds{ 25 } ).empty( ) &&
			       newest_key_file( folder.file( "none" ), key_file, pressed ).empty( ) &&
			       same( key_file_name( "preview.portal2.sr" ), key_file ) &&
			       same( key_file_name( "board.portal2.sr" ), "autosubmit.key" );
		}

		bool test_form( ) {
			// a file that holds the first boundary gets another one.
			const std::string                clash = form_boundary( 7, { } );
			const std::string                key{ fake_key };
			const std::vector< form_part_t > parts{
			    form_field( "auth_hash", key ),
			    { "demoFile", "run.dem", clash.data( ), clash.size( ) },
			};

			const std::string boundary = form_boundary( 7, parts );
			if( boundary == clash )
				return false;

			const std::vector< field_t > fields = read_form( form_content_type( boundary ), form_body( boundary, parts ) );

			return fields.size( ) == 2 && value_of( fields, "auth_hash" ) == key && fields[ 0 ].m_file_name.empty( ) &&
			       value_of( fields, "demoFile" ) == clash && fields[ 1 ].m_file_name == "run.dem";
		}

		// one thing wrong, and why the run doesn't go then.
		struct refusal_t {
			bool run_check_t::* m_member;
			bool                m_value;
			const char*         m_why;
		};

		bool test_rules( ) {
			constexpr refusal_t refusals[]{
			    { &run_check_t::m_enabled, false, "submitting is off" },
			    { &run_check_t::m_linked, false, "no account is linked" },
			    { &run_check_t::m_finished, false, "it isn't your finished run" },
			    { &run_check_t::m_practice, true, "practice mode was on" },
			    { &run_check_t::m_verified, false, "something that isn't verified was on" },
			    { &run_check_t::m_saved, false, "it wasn't saved" },
			    { &run_check_t::m_has_demo, false, "no demo was recorded" },
			    { &run_check_t::m_board_map, false, "the boards don't list this chamber" },
			    { &run_check_t::m_coop, true, "coop runs aren't submitted yet" },
			    { &run_check_t::m_faster, false, "your time on the boards is as fast" },
			};

			run_check_t allowed = counting( );
			allowed.m_enabled   = true;
			allowed.m_linked    = true;
			allowed.m_has_demo  = true;
			if( refusal( allowed ) )
				return false;

			for( const refusal_t& each : refusals ) {
				run_check_t check     = allowed;
				check.*each.m_member  = each.m_value;
				const char* const why = refusal( check );

				if( !why || !same( why, each.m_why ) ) {
					std::printf( "\nrefused for \"%s\", not \"%s\"\n", why ? why : "nothing", each.m_why );
					return false;
				}
			}

			// a reason of run mode's.
			allowed.m_not_legal = 1u << 1;
			return same( refusal( allowed ), "cheats were on" );
		}

		bool test_queue_file( ) {
			queued_run_t waiting{ };
			waiting.m_id      = 1;
			waiting.m_map     = map;
			waiting.m_map_id  = "47458";
			waiting.m_ticks   = 565;
			waiting.m_score   = 941;
			waiting.m_demo    = "C:/Users/Runner \"q\"/demos/run.dem";
			waiting.m_profile = "76561190000000001";
			waiting.m_tries   = 2;

			queued_run_t done = waiting;
			done.m_id         = 2;
			done.m_state      = run_state_t::submitted;
			done.m_note       = "fine";

			// written and read back, without one that misses something.
			queued_run_t nobodys = waiting;
			nobodys.m_profile.clear( );

			std::vector< queued_run_t > read;
			if( !read_queue( write_queue( { waiting, nobodys, done } ), read ) || read.size( ) != 2 )
				return false;

			const bool whole = read[ 0 ].m_demo == waiting.m_demo && read[ 0 ].m_tries == 2 && read[ 0 ].m_score == 941 &&
			                   read[ 1 ].m_state == run_state_t::submitted && read[ 1 ].m_note == "fine";
			if( !whole || read_queue( "{ broken", read ) || !read.empty( ) )
				return false;

			// the oldest finished ones go; one that waits stays wherever it is.
			std::vector< queued_run_t > many{ waiting };
			for( std::uint64_t id = 10; id < 10 + max_kept + 5; ++id ) {
				many.push_back( done );
				many.back( ).m_id = id;
			}

			trim_queue( many );
			const bool trimmed = many.size( ) == max_kept + 1 && many[ 0 ].m_id == 1 && many[ 1 ].m_id == 15;

			return trimmed && retry_delay( 1 ) == 30 && retry_delay( 2 ) == 60 && retry_delay( 20 ) == 3600;
		}

		outcome_t outcome_of( os::http_status_t status, std::int32_t code ) {
			os::http_response_t response{ };
			response.m_status = status;
			response.m_code   = code;

			return outcome( response );
		}

		bool test_answers( ) {
			using status_t = os::http_status_t;

			const bool outcomes = outcome_of( status_t::ok, 200 ) == outcome_t::taken &&
			                      outcome_of( status_t::http_error, 400 ) == outcome_t::refused &&
			                      outcome_of( status_t::http_error, 429 ) == outcome_t::unreached &&
			                      outcome_of( status_t::http_error, 503 ) == outcome_t::unreached &&
			                      outcome_of( status_t::http_error, 302 ) == outcome_t::unreached &&
			                      outcome_of( status_t::timeout, 0 ) == outcome_t::unreached;

			std::int64_t score{ };
			const bool   scores = parse_current_pb( "{}", score ) && score == 0 &&
			                    parse_current_pb( "{\"score\": \"1234\"}", score ) && score == 1234 &&
			                    !parse_current_pb( "[]", score ) && !parse_current_pb( "{\"score\": null}", score );

			const account_t account{ fake_host, fake_key, "765" };
			const account_t read = read_account( write_account( account ) );
			const bool      kept = read.m_host == fake_host && read.m_key == fake_key && read.m_profile == "765" &&
			                  read_account( write_account( { fake_host, "bad key", {} } ) ).m_key.empty( );

			return outcomes && scores && kept && parse_user( "{\"userId\": \"765\"}" ) == "765" &&
			       parse_user( "<html>sign in to the wifi</html>" ).empty( );
		}

		// -- linking --

		// Link account opens the key page, and the file its Download button saves is all it takes.
		bool test_link_download( ) {
			rig_t rig{ "board_submit_download" };

			// a key file from before is there already.
			const std::string file = rig.m_folder.file( "downloads/autosubmit_beta.key" );
			put_file( file, key_file_text( other_key ) );
			if( !rig.start( ) || !same( rig.label( 0 ), "Link account" ) || !same( rig.label( 1 ), "Paste key" ) )
				return false;

			if( !rig.press( 0 ) || rig.key_page( ) != "http://127.0.0.1:5000/editprofile" )
				return false;

			// it waits, and takes no old file.
			const bool waits = rig.pass( 30 ) && rig.m_submit->state( ) == link_state_t::waiting &&
			                   rig.requests( ) == 0;
			if( !waits || !same( rig.label( 0 ), "Cancel" ) || !same( rig.label( 1 ), "Paste key" ) )
				return false;

			// the new one, as Chrome names it.
			const std::string fresh = rig.m_folder.file( "downloads/autosubmit_beta (1).key" );
			put_file( fresh, key_file_text( fake_key ) );
			for( int look = 0; look < 100 && rig.m_submit->state( ) != link_state_t::linked; ++look )
				rig.settle( );

			if( rig.m_submit->state( ) != link_state_t::linked || !same( rig.label( 0 ), "Unlink" ) ||
			    rig.m_submit->second_button( ) )
				return false;

			// the file stays, the clipboard wasn't touched, the board was asked once, and the key shows nowhere.
			const bool asked = rig.m_board.m_urls == std::vector< std::string >{ "http://127.0.0.1:5000/api-v2/validate-user" } &&
			                   rig.m_board.m_agents[ 0 ].rfind( "P2SR-Client/", 0 ) == 0;
			if( read_text( fresh ).empty( ) || rig.pastes( ) != 0 || !asked || rig.leaked( fake_key ) )
				return false;

			// the line says who it is, or the key's end when that isn't known.
			const bool notes = same( rig.m_submit->note( "76561190000000001", "Chell" ), "Linked as Chell" ) &&
			                   same( rig.m_submit->note( "1", "Wheatley" ), "Linked with the key \xE2\x80\xA6"
			                                                                "0001" );

			// linked at the next start too, without asking again.
			return notes && rig.restart( ) && rig.m_submit->state( ) == link_state_t::linked && rig.requests( ) == 1;
		}

		// nothing comes: it stops looking, and a file that comes later isn't taken.
		bool test_link_gives_up( ) {
			rig_t rig{ "board_submit_waits" };
			if( !rig.start( ) || !rig.press( 0 ) )
				return false;

			for( int look = 0; look < 100 && rig.m_submit->state( ) == link_state_t::waiting; ++look )
				rig.pass( BoardSubmit::wait_seconds );

			// and with nothing to wait for, no frame reaches it.
			rig.settle( );
			if( rig.m_submit->state( ) != link_state_t::unlinked || rig.hears_frames( ) )
				return false;

			// nor one after a Cancel.
			if( !rig.press( 0 ) || !rig.press( 0 ) || rig.m_submit->state( ) != link_state_t::unlinked )
				return false;

			put_file( rig.m_folder.file( "downloads/autosubmit_beta.key" ), key_file_text( fake_key ) );

			return rig.pass( 10 ) && rig.m_submit->state( ) == link_state_t::unlinked && rig.requests( ) == 0;
		}

		// the key a player has for SAR already, with one press.
		bool test_link_sar( ) {
			rig_t             rig{ "board_submit_sar" };
			const std::string file = rig.m_folder.file( "game/portal2/autosubmit_beta.key" );
			put_file( file, key_file_text( other_key, "lp.portal2.sr" ) + key_file_text( fake_key ) );

			// it isn't taken before they say so.
			const bool offered = rig.start( ) && rig.m_submit->state( ) == link_state_t::unlinked &&
			                     same( rig.label( 0 ), "Use SAR's key" ) &&
			                     same( rig.label( 1 ), "Link account" );
			if( !offered || rig.requests( ) != 0 || !rig.press( 0 ) || rig.m_submit->state( ) != link_state_t::linked )
				return false;

			// SAR's file stays as it is, and unlinking leaves it alone.
			const std::string kept = key_file_text( other_key, "lp.portal2.sr" ) + key_file_text( fake_key );
			if( read_text( file ) != kept || !rig.press( 0 ) || read_text( file ) != kept || rig.leaked( fake_key ) )
				return false;

			// the file went away since.
			remove_file( file );

			return rig.press( 0 ) && rig.m_submit->state( ) == link_state_t::unlinked &&
			       same( rig.label( 0 ), "Link account" );
		}

		// a copied key: the clipboard is read at the press only. and what the boards can say to one.
		bool test_link_paste( ) {
			rig_t rig{ "board_submit_paste" };
			if( !rig.start( ) || rig.pastes( ) != 0 )
				return false;

			// no key, then one the boards don't know, which isn't kept.
			if( !rig.press( 1 ) || rig.pastes( ) != 1 || !rig.paste( "not a key" ) || rig.pastes( ) != 2 ||
			    rig.m_submit->state( ) != link_state_t::unlinked || rig.requests( ) != 0 )
				return false;

			const bool refused = !rig.link( other_key ) && rig.m_submit->state( ) == link_state_t::refused &&
			                     rig.file( BoardSubmit::account_file ).empty( );
			if( !refused || !same( rig.label( 0 ), "Link account" ) || rig.leaked( other_key ) )
				return false;

			// the boards are away: the key is kept, and checked again when the player asks or at the next start.
			rig.m_board.m_down   = true;
			const bool unreached = !rig.link( ) && rig.m_submit->state( ) == link_state_t::unreached &&
			                       same( rig.label( 0 ), "Check again" ) && same( rig.label( 1 ), "Unlink" ) &&
			                       rig.file( BoardSubmit::account_file ).find( fake_key ) != std::string::npos;
			if( !unreached || !rig.press( 0 ) || rig.m_submit->state( ) != link_state_t::unreached )
				return false;

			// something in front of them refuses everybody: that says nothing about the key.
			rig.m_board.m_down    = false;
			rig.m_board.m_blocked = true;
			if( !rig.press( 0 ) || rig.m_submit->state( ) != link_state_t::unreached )
				return false;

			rig.m_board.m_blocked = false;
			if( !rig.restart( ) || rig.m_submit->state( ) != link_state_t::linked || rig.pastes( ) != 2 )
				return false;

			// unlinked, the key is gone from the disk, also when the client closes at once.
			rig.m_submit->press( 0 );
			rig.m_client->stop( );

			return rig.m_submit->state( ) == link_state_t::unlinked && rig.file( BoardSubmit::account_file ).empty( ) &&
			       !rig.leaked( fake_key );
		}

		// -- submitting --

		// a player's client while the boards haven't approved it: whatever the files say, no run goes and none waits.
		bool test_hold( ) {
			// once they have, there is nothing to hold back.
			if constexpr( submitting_approved )
				return true;

			// no run is sent to the real boards, whatever else goes wrong.
			for( const char* boards : { "https://preview.portal2.sr", "https://board.portal2.sr", "https://portal2.sr", "" } ) {
				if( runs_may_go_to( boards ) )
					return false;
			}

			rig_t rig{ "board_submit_hold" };

			// files edited by hand: submitting on, a fake board, an account, and a run that is due.
			queued_run_t due{ };
			due.m_id      = 1;
			due.m_map     = map;
			due.m_map_id  = "47458";
			due.m_ticks   = 565;
			due.m_score   = 941;
			due.m_demo    = rig.demo( );
			due.m_profile = rig.m_board.m_profile;

			const std::string queue = write_queue( { due } );
			put_file( rig.m_folder.file( BoardSubmit::queue_file ), queue );
			put_file( rig.m_folder.file( BoardSubmit::account_file ),
			          write_account( { "board.portal2.sr", fake_key, rig.m_board.m_profile } ) );
			put_file( rig.m_folder.file( "settings.ini" ),
			          std::string{ "version = 3\n\n[general]\nboard_submit = on\n\n[other]\nboard_submit.test_url = \"" } +
			              fake_url + "\"\n" );

			// the file really says it is on, and the account is linked.
			const bool ready = rig.start( false ) && rig.m_submit->state( ) == link_state_t::linked &&
			                   rig.config( ).toggle( rig.config( ).find( submit_setting ) );
			if( !ready || rig.m_submit->open( ) || rig.m_submit->enabled( ) )
				return false;

			// the row is locked and says why, and its switch does nothing.
			rig.m_submit->toggle( 0 );
			if( !same( rig.m_submit->row_lock( submit_setting ), approval_note ) || rig.m_submit->enabled( ) )
				return false;

			// a finished run goes nowhere and leaves no trace.
			rig.switch_on( );
			const char* why = rig.finish( 500 );
			rig.pass( 60 * 60 );

			const bool silent = same( why, approval_note ) && rig.m_submit->finish_line( )[ 0 ] == '\0' &&
			                    rig.m_submit->waiting_runs( ) == 0 && !rig.m_submit->history_label( map, 500 );

			return silent && rig.requests( ) == 0 && rig.file( BoardSubmit::queue_file ) == queue;
		}

		// only a scripted test has a fake board, and only on this computer.
		bool test_addresses_used( ) {
			rig_t rig{ "board_submit_addresses" };
			if( !rig.start( ) || !rig.m_submit->open( ) )
				return false;

			// a test that names the real boards has none, and no page to make a key on.
			rig.config( ).set_text( rig.config( ).find( BoardSubmit::test_url_setting ), "https://preview.portal2.sr" );
			if( !rig.restart( ) || rig.m_submit->open( ) != submitting_approved || !rig.press( 0 ) ||
			    !rig.key_page( ).empty( ) || rig.m_submit->state( ) != link_state_t::unlinked )
				return false;

			// a player's client opens the boards' own, whatever site a settings file names for reading them.
			rig.config( ).set_text( rig.config( ).find( "leaderboards.base_url" ), "https://evil.test" );

			return rig.restart( false ) && rig.requests( ) == 0 &&
			       rig.key_page( ) == "https://board.portal2.sr/editprofile";
		}

		// a run that counts goes to the boards with its demo; one that isn't faster than the time there doesn't.
		bool test_submit( ) {
			rig_t rig{ "board_submit_send" };
			if( !rig.start( ) || !same( rig.m_submit->row_lock( submit_setting ), "Link your account first" ) )
				return false;

			if( !rig.link( ) || rig.m_submit->row_lock( submit_setting ) )
				return false;

			// off, nothing is said and nothing goes.
			if( !same( rig.finish( 565 ), "submitting is off" ) || rig.m_submit->finish_line( )[ 0 ] )
				return false;

			// on, it waits for its demo to be in place, then goes.
			rig.m_submit->toggle( 0 );
			if( rig.finish( 565, "" ) || !same( rig.m_submit->finish_line( ), "Sending it to portal2.sr" ) ||
			    !same( rig.m_submit->history_label( map, 565 ), "sending" ) )
				return false;

			rig.pass( 60 );
			if( rig.submits( ) != 0 )
				return false;

			rig.m_submit->demo_filed( rig.m_attempts, rig.demo( ) );
			if( !rig.settle( ) || rig.submits( ) != 1 )
				return false;

			// with the chamber, the time in hundredths and the whole demo.
			const std::vector< field_t >& sent = rig.m_board.m_submitted;
			if( value_of( sent, "score" ) != "941" || value_of( sent, "mapId" ) != boards::board_map_id( map ) ||
			    value_of( sent, "demoFile" ) != read_text( rig.demo( ) ) || sent.back( ).m_file_name != "sp_a1_intro3_9-41.dem" )
				return false;

			if( !same( rig.m_submit->finish_line( ), "Submitted to portal2.sr" ) ||
			    !same( rig.m_submit->history_label( map, 565 ), "submitted" ) || rig.leaked( fake_key ) )
				return false;

			// the same time again isn't sent.
			if( rig.finish( 565 ) || !rig.pass( 2 ) || rig.submits( ) != 1 ||
			    !same( rig.m_submit->finish_line( ), "Not submitted to portal2.sr: your time there is as fast" ) )
				return false;

			// nor is one the boards refuse tried again.
			rig.m_board.m_submit_code = 400;
			const std::size_t before  = rig.requests( );
			if( rig.finish( 400 ) || !rig.pass( 2 ) || !rig.pass( 60 * 60 ) || rig.requests( ) != before + 2 )
				return false;

			return same( rig.m_submit->history_label( map, 400 ), "not sent" ) && rig.m_submit->waiting_runs( ) == 0;
		}

		// a run waits for its own demo only: neither another attempt's nor none at all sends it.
		bool test_wrong_demo( ) {
			rig_t rig{ "board_submit_wrong_demo" };
			if( !rig.start( ) || !rig.link( ) )
				return false;

			rig.switch_on( );
			checks_t check;

			// the second one's demo couldn't be saved, and a third attempt's is no help.
			check( !rig.finish( 565, "" ) && !rig.finish( 560, "" ) );
			rig.m_submit->demo_filed( 2, "" );
			rig.m_submit->demo_filed( 3, rig.demo( ) );
			rig.pass( 60 );

			check( same( rig.m_submit->history_label( map, 560 ), "not sent" ) );
			check( same( rig.m_submit->finish_line( ), "It couldn't be submitted to portal2.sr" ) );
			check( rig.m_submit->waiting_runs( ) == 1 && rig.submits( ) == 0 );

			// the next start knows nothing of the first: its attempts have the same numbers again.
			check( rig.file( BoardSubmit::queue_file ).empty( ) && rig.restart( ) );
			rig.m_submit->demo_filed( 1, rig.demo( ) );
			rig.pass( 60 );
			check( rig.m_submit->waiting_runs( ) == 0 && rig.submits( ) == 0 );

			return check.m_passed;
		}

		// an attempt from the level's start to its finish, as the client offers it.
		const char* finish_in_game( rig_t& rig, FakeRecorder& recorder, std::int32_t ticks ) {
			Events& events = rig.m_client->events( );
			recorder.full_update( );
			events.dispatch( level_start_event_t{ map, 100 } );
			events.dispatch( cm_timer_stop_event_t{ 100 + ticks, ticks, true } );

			const std::uint32_t attempt = rig.m_client->get< demos::Demos >( ).finished_attempt( );

			return rig.m_submit->submit( counting( ), { map, ticks, interval, attempt, "" } );
		}

		// another demo has the name an attempt's was meant to get: the attempt's own goes to the boards, under its own
		// name, or none when it couldn't be saved.
		bool test_name_taken( ) {
			rig_t    rig{ "board_submit_name_taken" };
			checks_t check;

			if( !rig.start( ) || !rig.link( ) )
				return false;

			rig.switch_on( );

			// the client records its attempts.
			TestClient&       client = *rig.m_client;
			FakeRecorder      recorder{ client.game( ) };
			demos::Demos&     demos  = client.get< demos::Demos >( );
			const std::string folder = rig.m_folder.file( "demos" );
			demos.set_clock( []( ) { return std::int64_t{ 1700000000 }; } );

			if( !client.store( ).open( rig.m_folder.path( ) ) || !client.start< demos::EngineDemoRecorder, demos::Demos >( ) )
				return false;

			// an older demo that is whole has the name.
			const std::string older = "HL2DEMO" + std::string( 2000, '\0' ) + "older";
			const std::string taken = folder + "/sp_a1_intro3_20231114-221320_9-41.dem";
			check( put_file( taken, older ) && !finish_in_game( rig, recorder, 565 ) );

			demos.flush( );
			rig.settle( );

			const std::string own = demos.finished_demo( );
			check( demos.finished_filed( ) && own != taken && rig.submits( ) == 1 );
			check( rig.m_board.m_submitted.back( ).m_file_name == "sp_a1_intro3_20231114-221320_9-41_2.dem" );
			check( value_of( rig.m_board.m_submitted, "demoFile" ) == read_text( own ) && read_text( taken ) == older );

			// the next one's can't be moved: something else has the demos folder's name, and the game records elsewhere.
			std::error_code error;
			std::filesystem::remove_all( std::filesystem::u8path( folder ), error );
			client.set_user_data( rig.m_folder.file( "elsewhere" ).c_str( ) );
			check( put_file( folder, "in the way" ) && !finish_in_game( rig, recorder, 500 ) );

			demos.flush( );
			rig.pass( 60 );
			check( rig.submits( ) == 1 && same( rig.m_submit->history_label( map, 500 ), "not sent" ) );

			return check.m_passed;
		}

		// the boards away: a run waits, is tried again later and later, survives a restart, and goes in the end.
		bool test_retry_and_restart( ) {
			rig_t rig{ "board_submit_retry" };
			if( !rig.start( ) || !rig.link( ) )
				return false;

			rig.switch_on( );
			rig.m_board.m_down = true;
			if( rig.finish( 600 ) || !rig.pass( 2 ) || rig.m_submit->waiting_runs( ) != 1 )
				return false;

			// not before its time.
			const std::size_t first = rig.requests( );
			if( !rig.pass( 10 ) || rig.requests( ) != first ||
			    rig.file( BoardSubmit::queue_file ).find( "\"queued\"" ) == std::string::npos )
				return false;

			// the next start reads it, and the boards are back.
			const bool read = rig.restart( ) && rig.m_submit->waiting_runs( ) == 1 &&
			                  same( rig.m_submit->history_label( map, 600 ), "sending" );
			rig.m_board.m_down = false;
			if( !read || !rig.pass( 30 ) || rig.submits( ) != 1 ||
			    !same( rig.m_submit->history_label( map, 600 ), "submitted" ) )
				return false;

			// with nothing left to wait for, no frame reaches it.
			rig.settle( );
			return !rig.hears_frames( );
		}

		// away for good: it fails after its last try. and what an unlinked account leaves never goes.
		bool test_give_up_and_unlink( ) {
			rig_t rig{ "board_submit_give_up" };
			if( !rig.start( ) || !rig.link( ) )
				return false;

			rig.switch_on( );
			rig.m_board.m_down = true;
			if( rig.finish( 700 ) )
				return false;

			for( std::uint32_t attempt = 0; attempt <= max_tries; ++attempt )
				rig.pass( 60 * 60 );

			if( rig.m_submit->waiting_runs( ) != 0 || !same( rig.m_submit->history_label( map, 700 ), "not sent" ) )
				return false;

			if( rig.finish( 650 ) || !rig.press( 0 ) || rig.m_submit->waiting_runs( ) != 0 )
				return false;

			rig.m_board.m_down = false;

			return rig.link( ) && rig.pass( 60 * 60 ) && rig.submits( ) == 0;
		}

		// the key stops working: the run waits for its player's next key, and never goes under somebody else's.
		bool test_key_replaced( ) {
			rig_t rig{ "board_submit_replaced" };
			if( !rig.start( ) || !rig.link( ) )
				return false;

			rig.switch_on( );
			rig.m_board.m_key = other_key;
			if( rig.finish( 620 ) || !rig.pass( 2 ) || rig.m_submit->state( ) != link_state_t::refused ||
			    rig.m_submit->waiting_runs( ) != 1 )
				return false;

			// another player links on this computer.
			const std::string player = rig.m_board.m_profile;
			rig.m_board.m_profile    = "76561190000000002";
			if( !rig.link( other_key ) || !rig.pass( 60 ) || rig.submits( ) != 0 || !rig.press( 0 ) )
				return false;

			// unlinking by hand gave the run up.
			rig.m_board.m_profile = player;
			if( !rig.link( other_key ) || !rig.pass( 60 ) || rig.submits( ) != 0 )
				return false;

			// one more, whose player only makes a new key.
			rig.m_board.m_key = fake_key;
			if( rig.finish( 610 ) || !rig.pass( 2 ) || rig.m_submit->state( ) != link_state_t::refused )
				return false;

			return rig.link( fake_key ) && rig.pass( 2 ) && rig.submits( ) == 1;
		}

		constexpr test_t tests[]{
		    { "board_submit_keys", test_keys },
		    { "board_submit_addresses", test_addresses },
		    { "board_submit_key_files", test_key_files },
		    { "board_submit_form", test_form },
		    { "board_submit_rules", test_rules },
		    { "board_submit_queue_file", test_queue_file },
		    { "board_submit_answers", test_answers },
		    { "board_submit_link_download", test_link_download },
		    { "board_submit_link_gives_up", test_link_gives_up },
		    { "board_submit_link_sar", test_link_sar },
		    { "board_submit_link_paste", test_link_paste },
		    { "board_submit_hold", test_hold },
		    { "board_submit_addresses_used", test_addresses_used },
		    { "board_submit_send", test_submit },
		    { "board_submit_wrong_demo", test_wrong_demo },
		    { "board_submit_name_taken", test_name_taken },
		    { "board_submit_retry_and_restart", test_retry_and_restart },
		    { "board_submit_give_up_and_unlink", test_give_up_and_unlink },
		    { "board_submit_key_replaced", test_key_replaced },
		};
	}

	const add_tests_t add{ tests };
}
