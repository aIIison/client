#include "../mods/livesplit/src/livesplit_os.h"
#include "../mods/livesplit/src/livesplit_protocol.h"
#include "config.h"
#include "events.h"
#include "mod_loader.h"
#include "test_support.h"
#include "tests.h"
#include "ticks.h"
#include "ui.h"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>
#include <system_error>
#include <vector>

// the LiveSplit bridge (mods/livesplit): its protocol byte for byte,
// and the built mod loaded through ModLoader against a local LiveSplit
// stand-in on 127.0.0.1, for both LiveSplit's TCP server and LiveSplit One.
namespace p2sr::tests {
	namespace {
		namespace fs = std::filesystem;

		bool time_is( std::int32_t ticks, const char* expected ) {
			char text[ 32 ]{ };
			return livesplit_format_time( ticks, default_interval_per_tick, text, sizeof( text ) ) == std::strlen( expected ) &&
			       std::strcmp( text, expected ) == 0;
		}

		bool message_is( livesplit_flavour_t flavour, livesplit_command_t command, std::int32_t ticks,
		                 const char* expected ) {
			char text[ 128 ]{ };
			return livesplit_message( flavour, command, ticks, default_interval_per_tick, text, sizeof( text ) ) ==
			           std::strlen( expected ) &&
			       std::strcmp( text, expected ) == 0;
		}

		// H:MM:SS.mmm, rounded to the millisecond, never negative; a whole
		// tick rate stays exact over hours, any other rate still works.
		bool test_times( ) {
			char small[ 8 ]{ };
			char odd[ 32 ]{ };

			// an odd tick rate, then whole ticks up to hours, and a buffer too small.
			return livesplit_format_time( 100, 0.015f, odd, sizeof( odd ) ) == 11 &&
			       std::strcmp( odd, "0:00:01.500" ) == 0 && time_is( 0, "0:00:00.000" ) &&
			       time_is( 60, "0:00:01.000" ) && time_is( 565, "0:00:09.417" ) && time_is( 3601, "0:01:00.017" ) &&
			       time_is( 223410, "1:02:03.500" ) && time_is( 6480000, "30:00:00.000" ) &&
			       time_is( -5, "0:00:00.000" ) && livesplit_format_time( 60, default_interval_per_tick, small, sizeof( small ) ) == 0 &&
			       small[ 0 ] == '\0';
		}

		// LiveSplit Server's text lines and LiveSplit One's JSON commands.
		bool test_messages( ) {
			char small[ 6 ]{ };

			// each command in each flavour; a small buffer and an unknown command write nothing.
			return message_is( LIVESPLIT_SERVER, LIVESPLIT_START, 0, "starttimer\r\n" ) &&
			       message_is( LIVESPLIT_SERVER, LIVESPLIT_SPLIT, 0, "split\r\n" ) &&
			       message_is( LIVESPLIT_SERVER, LIVESPLIT_RESET, 0, "reset\r\n" ) &&
			       message_is( LIVESPLIT_SERVER, LIVESPLIT_INIT_GAME_TIME, 0, "initgametime\r\n" ) &&
			       message_is( LIVESPLIT_SERVER, LIVESPLIT_PAUSE_GAME_TIME, 0, "pausegametime\r\n" ) &&
			       message_is( LIVESPLIT_SERVER, LIVESPLIT_SET_GAME_TIME, 90, "setgametime 0:00:01.500\r\n" ) &&
			       message_is( LIVESPLIT_ONE, LIVESPLIT_START, 0, "{\"command\":\"start\"}" ) &&
			       message_is( LIVESPLIT_ONE, LIVESPLIT_SPLIT, 0, "{\"command\":\"split\"}" ) &&
			       message_is( LIVESPLIT_ONE, LIVESPLIT_RESET, 0, "{\"command\":\"reset\"}" ) &&
			       message_is( LIVESPLIT_ONE, LIVESPLIT_INIT_GAME_TIME, 0, "{\"command\":\"initializeGameTime\"}" ) &&
			       message_is( LIVESPLIT_ONE, LIVESPLIT_PAUSE_GAME_TIME, 0, "{\"command\":\"pauseGameTime\"}" ) &&
			       message_is( LIVESPLIT_ONE, LIVESPLIT_SET_GAME_TIME, 90,
			                   "{\"command\":\"setGameTime\",\"time\":\"0:00:01.500\"}" ) &&
			       livesplit_message( LIVESPLIT_SERVER, LIVESPLIT_START, 0, default_interval_per_tick, small, sizeof( small ) ) == 0 &&
			       livesplit_message( LIVESPLIT_SERVER, 42, 0, default_interval_per_tick, small, sizeof( small ) ) == 0;
		}

		// RFC 6455's own handshake and frame examples (sections 1.3 and 5.7).
		// the upgrade request's key is found, and answered as the RFC does.
		bool handshake_matches_rfc( ) {
			const std::string request =
			    "GET /chat HTTP/1.1\r\nHost: server.example.com\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
			    "sec-websocket-key:   dGhlIHNhbXBsZSBub25jZQ== \r\nSec-WebSocket-Version: 13\r\n\r\nextra";
			const char*       key    = nullptr;
			const std::size_t length = livesplit_ws_request_key( request.data( ), request.size( ), &key );
			char              answer[ 256 ]{ };
			const std::size_t written = length ? livesplit_ws_handshake( key, length, answer, sizeof( answer ) ) : 0;

			return livesplit_ws_request_length( request.data( ), request.size( ) ) == request.size( ) - 5 &&
			       livesplit_ws_request_length( request.data( ), 20 ) == 0 &&
			       std::string( key, length ) == "dGhlIHNhbXBsZSBub25jZQ==" && written == std::strlen( answer ) &&
			       std::string( answer ) == "HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: "
			                                "Upgrade\r\nSec-WebSocket-Accept: s3pPLMBiTxaQ9kYGzzhZRbK+xOo=\r\n\r\n" &&
			       livesplit_ws_request_key( "GET / HTTP/1.1\r\n\r\n", 18, &key ) == 0;
		}

		bool test_websocket( ) {
			const bool handshake = handshake_matches_rfc( );

			// the server's frames are unmasked: "Hello", and a 200-byte one with a 16-bit length.
			// frames are written into a buffer, or not at all when it is too small.
			std::uint8_t       frame[ 256 ]{ };
			const std::uint8_t hello[]{ 0x81, 0x05, 'H', 'e', 'l', 'l', 'o' };
			const std::string  long_text( 200, 'x' );

			const bool frames = livesplit_ws_frame( LIVESPLIT_WS_TEXT, "Hello", 5, frame, sizeof( frame ) ) == 7 &&
			                    std::memcmp( frame, hello, 7 ) == 0 &&
			                    livesplit_ws_frame( LIVESPLIT_WS_TEXT, long_text.data( ), 200, frame,
			                                        sizeof( frame ) ) == 204 &&
			                    frame[ 1 ] == 126 && frame[ 2 ] == 0 && frame[ 3 ] == 200 &&
			                    livesplit_ws_frame( LIVESPLIT_WS_TEXT, long_text.data( ), 200, frame, 100 ) == 0;

			// the client's are masked: RFC 6455's masked "Hello", in pieces and whole.
			const std::uint8_t masked[]{ 0x81, 0x85, 0x37, 0xfa, 0x21, 0x3d, 0x7f, 0x9f, 0x4d, 0x51, 0x58 };
			const std::uint8_t unmasked[]{ 0x81, 0x05, 'H', 'e', 'l', 'l', 'o' };
			std::int32_t       opcode{ };
			std::uint8_t       payload[ 16 ]{ };
			std::size_t        payload_length{ };
			const bool         partial = livesplit_ws_read_frame( masked, 6, &opcode, payload, sizeof( payload ),
			                                                      &payload_length ) == 0;

			const bool whole = livesplit_ws_read_frame( masked, sizeof( masked ), &opcode, payload, sizeof( payload ),
			                                            &payload_length ) == sizeof( masked ) &&
			                   opcode == LIVESPLIT_WS_TEXT && payload_length == 5 &&
			                   std::memcmp( payload, "Hello", 5 ) == 0;
			const bool refused = livesplit_ws_read_frame( unmasked, sizeof( unmasked ), &opcode, payload,
			                                              sizeof( payload ),
			                                              &payload_length ) == static_cast< std::size_t >( -1 );

			return handshake && frames && partial && whole && refused;
		}

		// the built mod in a temporary user data folder, with its settings
		// already in config.ini, loaded by a real ModLoader.
		struct rig_t {
			TempFolder           m_folder{ "livesplit" };
			Events               m_events;
			Config               m_config;
			Ui                   m_ui;
			std::string          m_log;
			mods::ModLoader      m_loader;
			game_state_t         m_state{ };
			std::uint64_t        m_frame{ };
			mods::mod_services_t m_services{ };

			bool start( bool one, std::int32_t port ) {
				// the built mod goes into the folder's mods.
				std::error_code error;
				const fs::path  mods = fs::u8path( m_folder.path( ) ) / "mods";
				fs::create_directories( mods, error );
				fs::copy( fs::u8path( P2SR_LIVESPLIT_FOLDER ), mods / "livesplit",
				          fs::copy_options::recursive | fs::copy_options::overwrite_existing, error );

				if( error )
					return false;

				// its settings: which flavour, and where.
				char ini[ 256 ];
				std::snprintf( ini, sizeof( ini ),
				               "version = 1\n[shared]\nlivesplit_enabled = 1\nlivesplit_one = %d\nlivesplit_host = "
				               "\"127.0.0.1\"\nlivesplit_port = %d\n",
				               one ? 1 : 0, static_cast< int >( port ) );
				write_file( ( fs::u8path( m_folder.path( ) ) / "config.ini" ).u8string( ), ini );

				if( !m_config.load( m_folder.path( ) ) )
					return false;

				// the loader's services, with the mod's log kept for failures.
				m_state.m_interval_per_tick = default_interval_per_tick;
				m_services.m_events         = &m_events;
				m_services.m_config         = &m_config;
				m_services.m_ui             = &m_ui;
				m_services.m_user_data      = m_folder.path( );
				m_services.m_mode           = run_mode_t::run;
				m_services.m_log_context    = &m_log;
				m_services.m_log            = &append_line;

				return m_loader.start( m_services );
			}

			// a frame, so the mod shows its connection state.
			void frame( ) {
				m_events.dispatch( frame_event_t{ ++m_frame, 1.0f / 60.0f, &m_state } );
			}

			std::string status( ) {
				std::string text;
				return m_loader.value_text( "livesplit", "status", text ) ? text : std::string( "(none)" );
			}

			// frames until the status reads text, for at most five seconds.
			bool wait_status( const char* text ) {
				for( int step = 0; step < 500; ++step ) {
					frame( );

					if( status( ) == text )
						return true;

					livesplit_os_sleep( 10 );
				}

				std::printf( "  status %s, not %s\n%s", status( ).c_str( ), text, m_log.c_str( ) );
				return false;
			}
		};

		// a connection waiting on listener, for at most five seconds.
		livesplit_socket_t accept_within( livesplit_socket_t listener ) {
			for( int step = 0; step < 500; ++step ) {
				const livesplit_socket_t connection = livesplit_os_accept( listener );
				if( connection != LIVESPLIT_NO_SOCKET )
					return connection;

				livesplit_os_sleep( 10 );
			}

			return LIVESPLIT_NO_SOCKET;
		}

		// bytes from socket until there are at least count, for at most five seconds.
		std::string read_bytes( livesplit_socket_t socket, std::size_t count ) {
			std::string text;

			for( int step = 0; step < 500 && text.size( ) < count; ++step ) {
				char          buffer[ 512 ];
				const int32_t received = livesplit_os_receive( socket, buffer, sizeof( buffer ) );
				if( received < 0 )
					break;

				if( received > 0 )
					text.append( buffer, static_cast< std::size_t >( received ) );
				else
					livesplit_os_sleep( 10 );
			}

			return text;
		}

		// a chamber with one trigger split arrives as LiveSplit's text lines.
		bool server_gets_run( rig_t& rig, livesplit_socket_t connection ) {
			// the end is LiveSplit's last split.
			rig.m_events.dispatch(
			    timer_start_event_t{ timer_kind_t::challenge_mode, "sp_a2_laser_intro", "cm", 100 } );
			rig.m_events.dispatch( timer_split_event_t{ timer_kind_t::challenge_mode, "door", 0, 300, 300, true } );

			// another timer's events don't touch this run.
			rig.m_events.dispatch( timer_reset_event_t{ timer_kind_t::fullgame, 5 } );
			rig.m_events.dispatch( timer_finish_event_t{ timer_kind_t::challenge_mode, 600, default_interval_per_tick, 10.0 } );

			const std::string expected = "reset\r\nstarttimer\r\ninitgametime\r\npausegametime\r\nsetgametime "
			                             "0:00:00.000\r\nsetgametime 0:00:05.000\r\nsplit\r\n"
			                             "setgametime 0:00:10.000\r\nsplit\r\n";

			const std::string sent = read_bytes( connection, expected.size( ) );
			if( sent == expected )
				return true;

			std::printf( "  sent [%s]\n", sent.c_str( ) );
			return false;
		}

		// the mod's line in the loader's status list.
		std::string livesplit_status_line( rig_t& rig ) {
			for( const mods::mod_status_t& entry : rig.m_loader.status( ) ) {
				if( entry.m_id == "livesplit" )
					return entry.m_status_text;
			}

			return { };
		}

		// LiveSplit's TCP server: the mod connects, sends a CM run, notices the
		// server going away and reconnects on its own.
		bool test_server( ) {
			if( !livesplit_os_startup( ) )
				return false;

			// a stand-in server, and the mod pointed at it.
			const livesplit_socket_t listener = livesplit_os_listen( "127.0.0.1", 0 );
			const std::int32_t       port     = listener == LIVESPLIT_NO_SOCKET ? 0 : livesplit_os_bound_port( listener );
			rig_t                    rig;
			bool                     passed = port != 0 && rig.start( false, port );

			// the mod connects.
			livesplit_socket_t connection = passed ? accept_within( listener ) : LIVESPLIT_NO_SOCKET;

			passed = passed && connection != LIVESPLIT_NO_SOCKET && rig.wait_status( "LiveSplit connected" );
			// connected: the run's events are sent, and the status names the server.
			if( passed ) {
				passed = server_gets_run( rig, connection );
				passed = passed &&
				         livesplit_status_line( rig ) == "connected to LiveSplit at 127.0.0.1:" + std::to_string( port );
			}

			// the server goes away: the state says so, and the mod comes back by itself.
			livesplit_os_close( connection );
			passed     = passed && rig.wait_status( "LiveSplit not connected" );
			connection = passed ? accept_within( listener ) : LIVESPLIT_NO_SOCKET;
			passed     = passed && connection != LIVESPLIT_NO_SOCKET && rig.wait_status( "LiveSplit connected" );

			// switched off in the settings: it lets go.
			if( passed ) {
				const setting_id_t enabled = rig.m_config.find( "livesplit_enabled" );
				passed                     = enabled != invalid_setting && rig.m_config.set_toggle( enabled, false ) &&
				         rig.wait_status( "LiveSplit off" );
			}

			// stop the mod and close both ends.
			rig.m_loader.stop( );
			livesplit_os_close( connection );
			livesplit_os_close( listener );
			livesplit_os_cleanup( );

			return passed;
		}

		// one masked frame from the client side, as LiveSplit One sends it.
		std::string masked_frame( std::uint8_t opcode, const std::string& payload ) {
			const std::uint8_t mask[ 4 ]{ 1, 2, 3, 4 };
			std::string        frame;
			frame += static_cast< char >( 0x80 | opcode );
			frame += static_cast< char >( 0x80 | payload.size( ) );
			frame.append( reinterpret_cast< const char* >( mask ), 4 );

			for( std::size_t index = 0; index < payload.size( ); ++index )
				frame += static_cast< char >( payload[ index ] ^ mask[ index % 4 ] );

			return frame;
		}

		// the payloads of the server's text frames in bytes, joined by ';'.
		std::string frame_texts( const std::string& bytes ) {
			std::string texts;
			std::size_t at = 0;
			while( at + 2 <= bytes.size( ) ) {
				const std::size_t length = static_cast< std::uint8_t >( bytes[ at + 1 ] );
				if( length >= 126 || at + 2 + length > bytes.size( ) )
					break;

				texts += std::to_string( static_cast< std::uint8_t >( bytes[ at ] ) & 0x0F ) + ":" +
				         bytes.substr( at + 2, length ) + ";";
				at += 2 + length;
			}

			return texts;
		}

		// a fullgame run arrives as JSON commands in text frames.
		bool one_gets_run( rig_t& rig, livesplit_socket_t connection ) {
			// its last split comes as a split, so the finish adds none.
			rig.m_events.dispatch( timer_start_event_t{ timer_kind_t::fullgame, "sp_a1_intro1", "fullgame:sp", 200 } );
			rig.m_events.dispatch(
			    timer_split_event_t{ timer_kind_t::fullgame, "Container Ride", 0, 120, 120, false } );
			rig.m_events.dispatch( timer_finish_event_t{ timer_kind_t::fullgame, 120, default_interval_per_tick, 2.0 } );

			const std::string expected =
			    "1:{\"command\":\"reset\"};1:{\"command\":\"start\"};1:{\"command\":\"initializeGameTime\"};1:{"
			    "\"command\":\"pauseGameTime\"};"
			    "1:{\"command\":\"setGameTime\",\"time\":\"0:00:00.000\"};1:{\"command\":\"setGameTime\",\"time\":"
			    "\"0:00:02.000\"};"
			    "1:{\"command\":\"split\"};1:{\"command\":\"setGameTime\",\"time\":\"0:00:02.000\"};";
			std::string bytes;

			for( int step = 0; step < 50 && frame_texts( bytes ) != expected; ++step )
				bytes += read_bytes( connection, 1 );

			if( frame_texts( bytes ) == expected )
				return true;

			std::printf( "  sent [%s]\n", frame_texts( bytes ).c_str( ) );
			return false;
		}

		// LiveSplit One's answers are dropped, a ping gets a pong, a close gets a close.
		bool one_answers_control( rig_t& rig, livesplit_socket_t connection ) {
			const std::string pings = masked_frame( 0x1, "{\"success\":null}" ) + masked_frame( 0x9, "hi" );

			if( !livesplit_os_send( connection, pings.data( ), pings.size( ), 500 ) ||
			    !( frame_texts( read_bytes( connection, 4 ) ) == "10:hi;" ) )
				return false;

			const std::string close = masked_frame( 0x8, "" );

			return livesplit_os_send( connection, close.data( ), close.size( ), 500 ) &&
			       frame_texts( read_bytes( connection, 2 ) ) == "8:;" &&
			       rig.wait_status( "Waiting for LiveSplit One" );
		}

		// LiveSplit One: the mod listens, upgrades the connection, sends JSON
		// commands, answers a ping and closes when asked.
		bool test_one( ) {
			if( !livesplit_os_startup( ) )
				return false;

			// a port that was free a moment ago.
			const livesplit_socket_t probe = livesplit_os_listen( "127.0.0.1", 0 );
			const std::int32_t       port  = probe == LIVESPLIT_NO_SOCKET ? 0 : livesplit_os_bound_port( probe );
			livesplit_os_close( probe );

			rig_t rig;
			bool  passed = port != 0 && rig.start( true, port ) && rig.wait_status( "Waiting for LiveSplit One" );

			// connect as LiveSplit One would, once the mod listens.
			livesplit_socket_t connection = LIVESPLIT_NO_SOCKET;
			for( int step = 0; passed && step < 500 && connection == LIVESPLIT_NO_SOCKET; ++step ) {
				connection = livesplit_os_connect( "127.0.0.1", port, 500 );
				if( connection == LIVESPLIT_NO_SOCKET )
					livesplit_os_sleep( 10 );
			}

			// the upgrade is answered and the status says connected.
			const std::string request = "GET / HTTP/1.1\r\nHost: localhost\r\nUpgrade: websocket\r\nConnection: "
			                            "Upgrade\r\nSec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\n"
			                            "Sec-WebSocket-Version: 13\r\n\r\n";
			const std::string upgrade = "HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: "
			                            "Upgrade\r\nSec-WebSocket-Accept: s3pPLMBiTxaQ9kYGzzhZRbK+xOo=\r\n\r\n";

			passed = passed && connection != LIVESPLIT_NO_SOCKET &&
			         livesplit_os_send( connection, request.data( ), request.size( ), 500 ) &&
			         read_bytes( connection, upgrade.size( ) ) == upgrade && rig.wait_status( "LiveSplit One connected" );
			// connected: the run is sent, then control frames are answered.
			if( passed ) {
				passed = one_gets_run( rig, connection );
				passed = passed && one_answers_control( rig, connection );
			}

			// stop the mod and close the connection.
			rig.m_loader.stop( );
			livesplit_os_close( connection );
			livesplit_os_cleanup( );

			return passed;
		}

		constexpr test_t tests[]{
		    { "livesplit times", test_times },
		    { "livesplit messages", test_messages },
		    { "livesplit websocket", test_websocket },
		    { "livesplit server", test_server },
		    { "livesplit one", test_one },
		};
	}

	// livesplit tests go here, in this file only.
	test_table_t livesplit_tests( ) noexcept {
		return make_table( tests );
	}
}
