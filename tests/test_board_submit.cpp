#include "board_maps.h"
#include "board_submit/board_submit.h"
#include "config.h"
#include "events.h"
#include "leaderboard.h"
#include "store.h"
#include "test_support.h"
#include "tests.h"

#include <atomic>
#include <chrono>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

// submitting runs to the boards (#937): the key, the form, which runs go, the
// queue file, and the client's side against a fake board that answers the
// boards' /api-v2 the way the boards do. nothing here reaches a real board,
// and every key is made up.
namespace p2sr::tests {
	namespace {
		using namespace board_submit;

		// made-up keys in the boards' form: letters and digits.
		constexpr const char* fake_key{ "TestKey0123456789abcdefABCDEF0001" };
		constexpr const char* other_key{ "TestKey0123456789abcdefABCDEF0002" };
		constexpr const char* fake_base{ "https://boards.test" };
		constexpr const char* fake_host{ "boards.test" };

		// one form field or file the fake board was sent.
		struct field_t {
			std::string m_name;
			std::string m_file_name;
			std::string m_value;
		};

		// the fields of a multipart/form-data body, read back.
		std::vector< field_t > read_form( const std::string& content_type, const std::string& body ) {
			std::vector< field_t > fields;
			const std::size_t      at = content_type.find( "boundary=" );
			if( content_type.rfind( "multipart/form-data;", 0 ) != 0 || at == std::string::npos )
				return fields;

			const std::string delimiter = "--" + content_type.substr( at + 9 );
			std::size_t       part      = body.find( delimiter );
			while( part != std::string::npos ) {
				const std::size_t head = part + delimiter.size( );
				if( body.compare( head, 2, "--" ) == 0 )
					break;
				const std::size_t blank = body.find( "\r\n\r\n", head );
				const std::size_t next  = body.find( "\r\n" + delimiter, blank );
				if( blank == std::string::npos || next == std::string::npos )
					break;

				const std::string headers = body.substr( head, blank - head );
				field_t           field;
				const std::size_t name = headers.find( "name=\"" );
				if( name != std::string::npos )
					field.m_name = headers.substr( name + 6, headers.find( '"', name + 6 ) - name - 6 );
				const std::size_t file = headers.find( "filename=\"" );
				if( file != std::string::npos )
					field.m_file_name = headers.substr( file + 10, headers.find( '"', file + 10 ) - file - 10 );
				field.m_value = body.substr( blank + 4, next - blank - 4 );
				fields.push_back( field );
				part = next + 2;
			}

			return fields;
		}

		const field_t* find_field( const std::vector< field_t >& fields, const char* name ) {
			for( const field_t& field : fields ) {
				if( field.m_name == name )
					return &field;
			}

			return nullptr;
		}

		// the boards' /api-v2 as the boards answer it, in memory.
		struct fake_board_t {
			std::mutex                 m_mutex;
			std::string                m_key{ fake_key };  // the key that works
			std::int64_t               m_pb{ -1 };         // the player's PB in centiseconds; -1 for none
			bool                       m_down{ };          // no connection
			std::int32_t               m_submit_code{ };   // auto-submit answers this error when set
			std::vector< std::string > m_urls;
			std::vector< std::string > m_agents;
			std::vector< field_t >     m_submitted;  // the last auto-submit's form
			std::size_t                m_submits{ };
		};

		os::http_response_t answer( const os::http_post_t& post, std::int32_t code, const std::string& body ) {
			os::http_response_t response{ };
			response.m_code = code;
			if( code < 200 || code >= 300 ) {
				response.m_status = os::http_status_t::http_error;
				return response;
			}
			post.m_request.m_sink( post.m_request.m_sink_context, body.data( ), body.size( ) );
			response.m_status   = os::http_status_t::ok;
			response.m_received = body.size( );
			return response;
		}

		os::http_response_t fake_post( void* context, const os::http_post_t& post ) {
			auto&                 board = *static_cast< fake_board_t* >( context );
			const std::lock_guard lock{ board.m_mutex };
			const std::string     url = post.m_request.m_url ? post.m_request.m_url : "";
			board.m_urls.push_back( url );
			board.m_agents.emplace_back( post.m_request.m_user_agent ? post.m_request.m_user_agent : "" );
			if( board.m_down ) {
				os::http_response_t response{ };
				response.m_status = os::http_status_t::network_error;
				return response;
			}

			const std::vector< field_t > fields = read_form( post.m_content_type ? post.m_content_type : "", std::string{ static_cast< const char* >( post.m_body ), post.m_body_size } );
			const field_t*               key    = find_field( fields, "auth_hash" );
			if( !key || key->m_value != board.m_key )
				return answer( post, 400, "User validation failed" );

			const std::string endpoint = url.substr( url.rfind( '/' ) + 1 );
			if( endpoint == "validate-user" )
				return answer( post, 200, R"({"userId": "76561190000000001"})" );
			if( endpoint == "current-pb" )
				return answer( post, 200, board.m_pb < 0 ? "{}" : R"({"id": "5", "score": ")" + std::to_string( board.m_pb ) + R"("})" );
			if( endpoint == "auto-submit" ) {
				if( board.m_submit_code )
					return answer( post, board.m_submit_code, "No valid score provided" );
				board.m_submitted = fields;
				++board.m_submits;
				const field_t* score = find_field( fields, "score" );
				if( score )
					board.m_pb = std::stoll( score->m_value );
				return answer( post, 200, R"({"id": 4242, "score": ")" + ( score ? score->m_value : "" ) + R"("})" );
			}

			return answer( post, 404, "" );
		}

		// the leaderboard's own GETs never leave the test either.
		os::http_response_t no_get( void*, const os::http_request_t& ) {
			os::http_response_t response{ };
			response.m_status = os::http_status_t::network_error;
			return response;
		}

		std::atomic< std::int64_t > g_now{ 1000000 };
		// a finished run's first try waits for its demo to move into the
		// demos folder.
		constexpr std::int64_t demo_wait{ 2 };

		std::int64_t fake_clock( void* ) {
			return g_now.load( );
		}

		bool same( const char* text, const char* expected ) {
			return text && expected && std::strcmp( text, expected ) == 0;
		}

		// what the submitter said and opened, from the game thread.
		struct seen_t {
			std::vector< std::string > m_toasts;
			std::vector< std::string > m_lines;
			std::vector< std::string > m_opened;
			std::string                m_clipboard;
			std::size_t                m_changes{ };
		};

		// a client's worth of services around one submitter.
		struct rig_t {
			explicit rig_t( const char* folder_name )
			    : m_folder{ folder_name } {
			}

			TempFolder   m_folder;
			Store        m_store;
			Config       m_config;
			Events       m_events;
			Leaderboard  m_board;
			fake_board_t m_fake;
			seen_t       m_seen;
			BoardSubmit  m_submit;

			bool start( bool test_mode = false ) {
				m_board.set_transport( &no_get, nullptr );
				if( !m_board.install( m_config, m_store, m_folder.path( ) ) )
					return false;
				m_config.set_text( m_config.find( BoardSubmit::base_url_setting ), fake_base );
				return restart( test_mode );
			}

			// a new submitter on the same user data, as at the next start.
			bool restart( bool test_mode = false ) {
				m_submit.remove( );
				BoardSubmit::sources_t sources{ };
				sources.m_leaderboard   = &m_board;
				sources.m_events        = &m_events;
				sources.m_config        = &m_config;
				sources.m_user_data     = m_folder.path( );
				sources.m_test_mode     = test_mode;
				sources.m_post          = &fake_post;
				sources.m_post_context  = &m_fake;
				sources.m_clock         = &fake_clock;
				sources.m_clock_context = nullptr;
				sources.m_context       = &m_seen;
				sources.m_toast         = []( void* context, const char* text ) {
                    static_cast< seen_t* >( context )->m_toasts.emplace_back( text );
				};
				sources.m_log = []( void* context, const char* line ) {
					static_cast< seen_t* >( context )->m_lines.emplace_back( line );
				};
				sources.m_changed = []( void* context ) {
					++static_cast< seen_t* >( context )->m_changes;
				};
				sources.m_open_url = []( void* context, const char* url ) {
					static_cast< seen_t* >( context )->m_opened.emplace_back( url );
					return true;
				};
				sources.m_paste = []( void* context, std::string& text ) {
					text = static_cast< seen_t* >( context )->m_clipboard;
					return !text.empty( );
				};
				return m_submit.install( sources ) && settle( );
			}

			// frames go by until the worker is done and every answer is taken.
			bool settle( ) {
				for( int frame = 0; frame < 500; ++frame ) {
					m_events.dispatch( frame_event_t{ static_cast< std::uint64_t >( frame ), 1.0f, nullptr } );
					if( m_submit.idle( ) && m_submit.state( ) != link_state_t::loading && m_submit.state( ) != link_state_t::checking )
						return true;
					std::this_thread::sleep_for( std::chrono::milliseconds{ 5 } );
				}

				return false;
			}

			// the fake clock moves on, then frames go by.
			bool pass( std::int64_t seconds ) {
				g_now += seconds;
				return settle( );
			}

			bool link( const char* key = fake_key ) {
				m_seen.m_clipboard = key;
				return m_submit.press( ) && m_submit.press( ) && settle( ) && m_submit.state( ) == link_state_t::linked;
			}

			bool enable( ) {
				return m_config.set_toggle( m_config.find( BoardSubmit::setting_name ), true );
			}

			std::string demo( const char* name ) {
				std::string bytes{ "HL2DEMO", 8 };
				bytes.resize( 2048, 'x' );
				const std::string path = m_folder.file( name );
				write_file( path, bytes );
				return path;
			}

			std::size_t requests( ) {
				const std::lock_guard lock{ m_fake.m_mutex };
				return m_fake.m_urls.size( );
			}
		};

		// a finished run that counts.
		run_check_t counting( ) {
			run_check_t check{ };
			check.m_run_mode  = true;
			check.m_allowed   = true;
			check.m_finished  = true;
			check.m_saved     = true;
			check.m_demo      = true;
			check.m_board_map = true;
			check.m_faster    = true;
			return check;
		}

		bool test_keys( ) {
			const bool valid = valid_key( fake_key ) && !valid_key( "short1234" ) && !valid_key( "TestKey0123456789-abc" ) && !valid_key( std::string( 129, 'a' ) ) &&
			                   valid_key( std::string( 128, 'a' ) );
			if( !valid )
				return false;

			// the key alone, with blanks around it, or SAR's key file for this board.
			std::string key;
			const bool  bare       = key_from_text( std::string{ "  " } + fake_key + "\r\n", fake_host, key ) && key == fake_key;
			const bool  file       = key_from_text( std::string{ "board.portal2.sr\n" } + other_key + "\nboards.test\n" + fake_key + "\n", "Boards.Test", key ) && key == fake_key;
			const bool  wrong_host = !key_from_text( std::string{ "board.portal2.sr\n" } + other_key + "\n", fake_host, key ) && key.empty( );
			const bool  junk       = !key_from_text( "hello there", fake_host, key ) && !key_from_text( "", fake_host, key ) && !key_from_text( "TestKey0123456789 abcdef", fake_host, key );
			if( !bare || !file || !wrong_host || !junk )
				return false;

			const bool hint = key_hint( fake_key ) == "\xE2\x80\xA6"
			                                          "0001" &&
			                  key_hint( "" ).empty( );
			const bool host = host_of( "https://Preview.Portal2.sr/api" ) == "preview.portal2.sr" && host_of( "http://127.0.0.1:8080" ) == "127.0.0.1:8080" &&
			                  host_of( "ftp://a.b" ).empty( ) && host_of( "https://user@evil.test/" ).empty( ) && host_of( "https://" ).empty( );
			const bool page = key_page_url( "https://preview.portal2.sr/" ) == "https://preview.portal2.sr/more/settings?tab=account" && key_page_url( "" ).empty( );
			const bool test = test_server( "http://127.0.0.1:8080" ) && test_server( "http://localhost:1/" ) && !test_server( "https://127.0.0.1:8080" ) &&
			                  !test_server( "http://127.0.0.1" ) && !test_server( "http://127.0.0.1.evil.test:80" ) && !test_server( "http://preview.portal2.sr:80" ) &&
			                  !test_server( nullptr );

			return hint && host && page && test;
		}

		bool test_form( ) {
			// a boundary the data holds is passed over.
			const std::string clash = form_boundary( 7, nullptr, 0 );
			const form_part_t parts[]{
			    { "auth_hash", nullptr, fake_key, std::strlen( fake_key ) },
			    { "mapId", nullptr, "47458", 5 },
			    { "demoFile", "run.dem", clash.c_str( ), clash.size( ) },
			};
			const std::string boundary = form_boundary( 7, parts, 3 );
			if( boundary == clash || boundary.rfind( "----p2sr", 0 ) != 0 )
				return false;

			const std::vector< field_t > fields = read_form( form_content_type( boundary ), form_body( boundary, parts, 3 ) );
			return fields.size( ) == 3 && fields[ 0 ].m_name == "auth_hash" && fields[ 0 ].m_value == fake_key && fields[ 1 ].m_value == "47458" &&
			       fields[ 2 ].m_name == "demoFile" && fields[ 2 ].m_file_name == "run.dem" && fields[ 2 ].m_value == clash && fields[ 0 ].m_file_name.empty( );
		}

		bool test_rules( ) {
			run_check_t allowed = counting( );
			allowed.m_enabled   = true;
			allowed.m_linked    = true;
			if( refusal( allowed ) )
				return false;

			struct case_t {
				void ( *m_change )( run_check_t& check );
				const char* m_why;
			};
			const case_t cases[]{
			    { []( run_check_t& check ) { check.m_enabled = false; }, "auto-submit is off" },
			    { []( run_check_t& check ) { check.m_test_mode = true; }, "a test run" },
			    { []( run_check_t& check ) { check.m_linked = false; }, "no account is linked" },
			    { []( run_check_t& check ) { check.m_finished = false; }, "the attempt didn't finish" },
			    { []( run_check_t& check ) { check.m_run_mode = false; }, "practice mode" },
			    { []( run_check_t& check ) { check.m_practice = true; }, "practice mode" },
			    { []( run_check_t& check ) { check.m_not_legal = 4; }, "the attempt didn't count" },
			    { []( run_check_t& check ) { check.m_allowed = false; }, "a feature awaits verifier approval" },
			    { []( run_check_t& check ) { check.m_saved = false; }, "it wasn't saved" },
			    { []( run_check_t& check ) { check.m_board_map = false; }, "the boards don't list this chamber" },
			    { []( run_check_t& check ) { check.m_coop = true; }, "coop runs aren't submitted yet" },
			    { []( run_check_t& check ) { check.m_demo = false; }, "no demo was recorded" },
			    { []( run_check_t& check ) { check.m_faster = false; }, "your time on the boards is as fast" },
			};
			for( const case_t& each : cases ) {
				run_check_t check = counting( );
				check.m_enabled   = true;
				check.m_linked    = true;
				each.m_change( check );
				const char* why = refusal( check );
				if( !why || std::strcmp( why, each.m_why ) != 0 ) {
					std::printf( "\nrefusal: %s, expected %s\n", why ? why : "none", each.m_why );
					return false;
				}
			}

			// a test run that pointed the client at its own fake server may go.
			run_check_t test = counting( );
			test.m_enabled = test.m_linked = test.m_test_mode = test.m_test_server = true;
			return refusal( test ) == nullptr;
		}

		bool test_files_and_answers( ) {
			entry_t queued;
			queued.m_id     = 1;
			queued.m_map    = "sp_a1_intro3";
			queued.m_map_id = "62761";
			queued.m_ticks  = 565;
			queued.m_score  = 941;
			queued.m_demo   = "C:/Users/Runner \"q\"/demos/sp_a1_intro3_x.dem";
			queued.m_tries  = 2;
			entry_t done    = queued;
			done.m_id       = 2;
			done.m_state    = entry_state_t::submitted;
			done.m_note     = "fine";

			std::vector< entry_t > read;
			if( !read_queue( write_queue( { queued, done } ), read ) || read.size( ) != 2 || read[ 0 ].m_demo != queued.m_demo || read[ 0 ].m_tries != 2 ||
			    read[ 1 ].m_state != entry_state_t::submitted || read[ 1 ].m_score != 941 || read[ 1 ].m_note != "fine" )
				return false;
			if( read_queue( "{ broken", read ) || !read_queue( write_queue( { } ), read ) || !read.empty( ) )
				return false;

			// the oldest finished entries go; a queued one stays wherever it is.
			std::vector< entry_t > many{ queued };
			for( std::uint64_t id = 10; id < 10 + max_kept + 5; ++id ) {
				entry_t entry = done;
				entry.m_id    = id;
				many.push_back( entry );
			}
			trim_queue( many );
			if( many.size( ) != max_kept + 1 || many[ 0 ].m_id != 1 || many[ 1 ].m_id != 15 )
				return false;

			const bool delays = retry_delay( 1 ) == 30 && retry_delay( 2 ) == 60 && retry_delay( 3 ) == 120 && retry_delay( 20 ) == 3600;

			account_t  account;
			const bool accounts = read_account( write_account( { fake_host, fake_key } ), account ) && account.m_host == fake_host && account.m_key == fake_key &&
			                      !read_account( write_account( { fake_host, "bad key" } ), account ) && account.m_key.empty( );

			os::http_response_t response{ };
			response.m_status    = os::http_status_t::ok;
			const bool ok        = outcome( response ) == outcome_t::ok;
			response.m_status    = os::http_status_t::timeout;
			const bool timed_out = outcome( response ) == outcome_t::retry;
			response.m_status    = os::http_status_t::http_error;
			response.m_code      = 503;
			const bool busy      = outcome( response ) == outcome_t::retry;
			response.m_code      = 400;
			const bool refused   = outcome( response ) == outcome_t::refused;

			std::int64_t pb{ };
			std::string  profile;
			const bool   answers = parse_current_pb( "{}", pb ) && pb == -1 && parse_current_pb( R"({"score": "1234"})", pb ) && pb == 1234 &&
			                     !parse_current_pb( "[]", pb ) && !parse_current_pb( R"({"score": null})", pb ) && parse_user( R"({"userId": "765"})", profile ) &&
			                     profile == "765" && !parse_user( "{}", profile ) && parse_submitted( R"({"id": 99})" ) == 99 && parse_submitted( "nope" ) == 0;

			return delays && accounts && ok && timed_out && busy && refused && answers;
		}

		// Link account opens the key page; Paste key takes the key from the
		// clipboard once and the boards check it; Unlink forgets it.
		bool test_linking( ) {
			rig_t rig{ "board_submit_link" };
			if( !rig.start( ) || rig.m_submit.state( ) != link_state_t::unlinked || !same( rig.m_submit.button_label( ), "Link account" ) )
				return false;

			char       note[ 128 ]{ };
			bool       locked{ };
			const auto setting = rig.m_config.find( BoardSubmit::setting_name );
			if( !rig.m_submit.row_state( setting, note, sizeof( note ), locked ) || !locked || std::strstr( note, "No account linked" ) != note || rig.m_config.toggle( setting ) )
				return false;

			// the key page, then text that isn't a key: nothing changes.
			rig.m_seen.m_clipboard = "not a key";
			if( !rig.m_submit.press( ) || rig.m_seen.m_opened.size( ) != 1 || rig.m_seen.m_opened[ 0 ] != "https://boards.test/more/settings?tab=account" ||
			    rig.m_submit.state( ) != link_state_t::waiting || !same( rig.m_submit.button_label( ), "Paste key" ) || rig.m_submit.press( ) ||
			    rig.m_submit.state( ) != link_state_t::waiting || rig.requests( ) != 0 )
				return false;

			// the key file's text works as well as the key.
			rig.m_seen.m_clipboard = std::string{ "boards.test\n" } + fake_key + "\n";
			if( !rig.m_submit.press( ) || !rig.settle( ) || rig.m_submit.state( ) != link_state_t::linked || !same( rig.m_submit.button_label( ), "Unlink" ) )
				return false;
			const std::string file = read_text( rig.m_folder.file( BoardSubmit::account_file ) );
			if( file.find( fake_key ) == std::string::npos || file.find( fake_host ) == std::string::npos || rig.m_fake.m_urls.back( ) != "https://boards.test/api-v2/validate-user" ||
			    rig.m_fake.m_agents.back( ).rfind( "P2SR-Client/", 0 ) != 0 )
				return false;
			if( !rig.m_submit.row_state( setting, note, sizeof( note ), locked ) || locked || std::strstr( note, "\xE2\x80\xA6"
			                                                                                                     "0001" ) == nullptr ||
			    std::strstr( note, fake_key ) )
				return false;

			// the key never shows whole: not in a toast, not in the log.
			for( const std::vector< std::string >* texts : { &rig.m_seen.m_toasts, &rig.m_seen.m_lines } ) {
				for( const std::string& text : *texts ) {
					if( text.find( fake_key ) != std::string::npos )
						return false;
				}
			}

			// linked at the next start without asking again.
			const std::size_t asked = rig.requests( );
			if( !rig.restart( ) || rig.m_submit.state( ) != link_state_t::linked || rig.m_submit.hint( ) != key_hint( fake_key ) || rig.requests( ) != asked )
				return false;

			// a key the boards don't know.
			if( !rig.m_submit.press( ) || rig.m_submit.state( ) != link_state_t::unlinked || rig.m_submit.press( ) != true )
				return false;
			rig.m_seen.m_clipboard = other_key;
			if( !rig.m_submit.press( ) || !rig.settle( ) || rig.m_submit.state( ) != link_state_t::refused || !same( rig.m_submit.button_label( ), "Link again" ) )
				return false;

			// unlinked, the key is gone from the user data folder.
			rig.m_submit.unlink( );
			rig.settle( );
			return rig.m_submit.state( ) == link_state_t::unlinked && read_text( rig.m_folder.file( BoardSubmit::account_file ) ).empty( ) && rig.m_submit.hint( ).empty( );
		}

		// a run that counts goes to the boards with its demo; one the boards
		// have a faster time for doesn't.
		bool test_submit( ) {
			rig_t rig{ "board_submit_send" };
			if( !rig.start( ) || !rig.link( ) || !rig.enable( ) )
				return false;

			const char*       map    = "sp_a1_intro3";
			const char*       map_id = boards::board_map_id( map );
			const std::string demo   = rig.demo( "sp_a1_intro3_20261209-120000_9-42.dem" );
			const char*       why{ };
			if( !map_id || !rig.m_submit.submit( counting( ), { map, 565, 1.0f / 60.0f, demo.c_str( ) }, why ) || why ||
			    !same( rig.m_submit.finish_line( ), "Sending to the boards" ) || !same( rig.m_submit.history_label( map, 565 ), "sending" ) )
				return false;
			rig.settle( );
			if( rig.requests( ) != 1 )
				return false;
			rig.pass( demo_wait );

			std::vector< field_t > sent;
			{
				const std::lock_guard lock{ rig.m_fake.m_mutex };
				sent = rig.m_fake.m_submitted;
			}
			const field_t* score    = find_field( sent, "score" );
			const field_t* map_part = find_field( sent, "mapId" );
			const field_t* file     = find_field( sent, "demoFile" );
			if( !score || score->m_value != "941" || !map_part || map_part->m_value != map_id || !file || file->m_file_name != "sp_a1_intro3_20261209-120000_9-42.dem" ||
			    file->m_value != read_text( demo ) )
				return false;
			if( !same( rig.m_submit.finish_line( ), "Submitted to the boards" ) || rig.m_submit.finish_problem( ) ||
			    !same( rig.m_submit.history_label( map, 565 ), "submitted" ) || rig.m_seen.m_toasts.empty( ) ||
			    rig.m_seen.m_toasts.back( ) != "Submitted to the boards: Portal Gun 9.41" )
				return false;

			// the same time again: the boards' PB is as fast, so it isn't sent.
			const std::size_t submits = rig.m_fake.m_submits;
			if( !rig.m_submit.submit( counting( ), { map, 565, 1.0f / 60.0f, demo.c_str( ) }, why ) )
				return false;
			rig.pass( demo_wait );
			if( rig.m_fake.m_submits != submits || !same( rig.m_submit.finish_line( ), "Not submitted: your time on the boards is as fast" ) )
				return false;

			// a run that doesn't count is never queued.
			run_check_t practice    = counting( );
			practice.m_practice     = true;
			const std::size_t asked = rig.requests( );
			if( rig.m_submit.submit( practice, { map, 500, 1.0f / 60.0f, demo.c_str( ) }, why ) || !why || std::strcmp( why, "practice mode" ) != 0 ||
			    !same( rig.m_submit.finish_line( ), "Not submitted: practice mode" ) )
				return false;
			// with the setting off, nothing is sent and the panel says nothing.
			rig.m_config.set_toggle( rig.m_config.find( BoardSubmit::setting_name ), false );
			if( rig.m_submit.submit( counting( ), { map, 500, 1.0f / 60.0f, demo.c_str( ) }, why ) || rig.m_submit.finish_line( )[ 0 ] != '\0' )
				return false;
			rig.settle( );

			// the boards refusing a run: it isn't tried again.
			rig.enable( );
			rig.m_fake.m_submit_code = 400;
			if( !rig.m_submit.submit( counting( ), { map, 400, 1.0f / 60.0f, demo.c_str( ) }, why ) )
				return false;
			rig.pass( demo_wait );

			return rig.requests( ) == asked + 2 && same( rig.m_submit.history_label( map, 400 ), "not sent" ) && rig.m_submit.finish_problem( ) &&
			       same( rig.m_submit.finish_line( ), "The boards refused it" ) && rig.m_submit.waiting( ) == 0;
		}

		// the boards out of reach: the run waits, is tried again with backoff,
		// survives a restart, and goes once the boards answer.
		bool test_retry_and_restart( ) {
			rig_t rig{ "board_submit_retry" };
			if( !rig.start( ) || !rig.link( ) || !rig.enable( ) )
				return false;

			const std::string demo = rig.demo( "run.dem" );
			const char*       why{ };
			rig.m_fake.m_down = true;
			if( !rig.m_submit.submit( counting( ), { "sp_a1_intro3", 600, 1.0f / 60.0f, demo.c_str( ) }, why ) )
				return false;
			rig.pass( demo_wait );
			const std::size_t first = rig.requests( );
			if( rig.m_submit.waiting( ) != 1 || !same( rig.m_submit.finish_line( ), "Couldn't reach the boards yet; trying again" ) || !rig.m_submit.finish_problem( ) ||
			    rig.m_events.listener_count( event_t::frame ) != 1 )
				return false;

			// not before its time.
			g_now += 10;
			rig.settle( );
			if( rig.requests( ) != first )
				return false;

			// the queue is on disk; a new start reads it.
			if( read_text( rig.m_folder.file( BoardSubmit::queue_file ) ).find( "\"queued\"" ) == std::string::npos || !rig.restart( ) || rig.m_submit.waiting( ) != 1 ||
			    !same( rig.m_submit.history_label( "sp_a1_intro3", 600 ), "sending" ) )
				return false;

			// past the 30 s backoff the boards are back: it goes.
			rig.m_fake.m_down = false;
			g_now += 30;
			rig.settle( );

			return rig.m_fake.m_submits == 1 && rig.m_submit.waiting( ) == 0 && same( rig.m_submit.history_label( "sp_a1_intro3", 600 ), "submitted" ) &&
			       rig.m_events.listener_count( event_t::frame ) == 0 && read_text( rig.m_folder.file( BoardSubmit::queue_file ) ).find( "\"submitted\"" ) != std::string::npos;
		}

		// a run whose boards stay out of reach fails after max_tries; unlinking
		// drops the runs still waiting, so none goes under another account.
		bool test_give_up_and_unlink( ) {
			rig_t rig{ "board_submit_give_up" };
			if( !rig.start( ) || !rig.link( ) || !rig.enable( ) )
				return false;

			const std::string demo = rig.demo( "run.dem" );
			const char*       why{ };
			rig.m_fake.m_down = true;
			if( !rig.m_submit.submit( counting( ), { "sp_a1_intro3", 700, 1.0f / 60.0f, demo.c_str( ) }, why ) )
				return false;
			for( std::uint32_t attempt = 0; attempt < max_tries + 1; ++attempt ) {
				rig.settle( );
				g_now += 60 * 60;
			}
			rig.settle( );
			if( rig.m_submit.waiting( ) != 0 || !same( rig.m_submit.history_label( "sp_a1_intro3", 700 ), "not sent" ) ||
			    !same( rig.m_submit.finish_line( ), "Couldn't be submitted to the boards" ) )
				return false;

			if( !rig.m_submit.submit( counting( ), { "sp_a1_intro3", 650, 1.0f / 60.0f, demo.c_str( ) }, why ) )
				return false;
			rig.settle( );
			rig.m_submit.unlink( );
			rig.m_fake.m_down = false;
			g_now += 60 * 60;
			rig.settle( );

			return rig.m_fake.m_submits == 0 && rig.m_submit.waiting( ) == 0 && same( rig.m_submit.history_label( "sp_a1_intro3", 650 ), "not sent" );
		}

		// test mode submits only to a fake server on 127.0.0.1 that config.ini
		// names; without one, nothing goes anywhere.
		bool test_test_mode( ) {
			rig_t rig{ "board_submit_test_mode" };
			if( !rig.start( true ) || !rig.m_submit.base_url( ).empty( ) || rig.m_submit.press( ) || !rig.m_seen.m_opened.empty( ) )
				return false;

			const char* why{ };
			rig.enable( );
			const std::string demo = rig.demo( "run.dem" );
			if( rig.m_submit.submit( counting( ), { "sp_a1_intro3", 600, 1.0f / 60.0f, demo.c_str( ) }, why ) || !why || std::strcmp( why, "a test run" ) != 0 )
				return false;

			// config.ini's value, as a game test writes it; test mode added the row.
			const setting_id_t url = rig.m_config.find( BoardSubmit::test_url_setting );
			if( url == invalid_setting || !rig.m_config.set_text( url, "https://preview.portal2.sr" ) || !rig.restart( true ) || !rig.m_submit.base_url( ).empty( ) )
				return false;
			if( !rig.m_config.set_text( url, "http://127.0.0.1:9/" ) || !rig.restart( true ) || rig.m_submit.base_url( ) != "http://127.0.0.1:9/" )
				return false;

			// outside test mode the leaderboard's https address counts, never the test's.
			return rig.restart( false ) && rig.m_submit.base_url( ) == fake_base && rig.requests( ) == 0;
		}

		constexpr test_t tests[]{
		    { "board_submit_keys", test_keys },
		    { "board_submit_form", test_form },
		    { "board_submit_rules", test_rules },
		    { "board_submit_files_and_answers", test_files_and_answers },
		    { "board_submit_linking", test_linking },
		    { "board_submit_send", test_submit },
		    { "board_submit_retry_and_restart", test_retry_and_restart },
		    { "board_submit_give_up_and_unlink", test_give_up_and_unlink },
		    { "board_submit_test_mode", test_test_mode },
		};
	}

	test_table_t board_submit_tests( ) noexcept {
		return make_table( tests );
	}
}
