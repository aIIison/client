#include "demos/demo_positions.h"
#include "demos/demos.h"
#include "config.h"
#include "events.h"
#include "store.h"
#include "test_support.h"
#include "tests.h"
#include "text.h"

#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>
#include <system_error>
#include <vector>

namespace p2sr::tests {
	namespace {
		namespace fs = std::filesystem;

		// a demo file's first bytes, as the game writes them.
		std::vector< std::uint8_t > demo_bytes( const char* map, std::int32_t ticks ) {
			std::vector< std::uint8_t > bytes( demos::header_size, 0 );
			std::memcpy( bytes.data( ), "HL2DEMO", 8 );
			const std::int32_t protocols[]{ 4, 2001 };
			std::memcpy( bytes.data( ) + 8, protocols, sizeof( protocols ) );
			std::snprintf( reinterpret_cast< char* >( bytes.data( ) ) + 16, 260, "localhost:27015" );
			std::snprintf( reinterpret_cast< char* >( bytes.data( ) ) + 16 + 260, 260, "player" );
			std::snprintf( reinterpret_cast< char* >( bytes.data( ) ) + 16 + 520, 260, "%s", map );
			std::snprintf( reinterpret_cast< char* >( bytes.data( ) ) + 16 + 780, 260, "portal2" );
			const float        seconds = static_cast< float >( ticks ) / 60.0f;
			const std::int32_t counts[]{ ticks, ticks / 2, 12345 };
			std::memcpy( bytes.data( ) + 16 + 1040, &seconds, sizeof( seconds ) );
			std::memcpy( bytes.data( ) + 16 + 1044, counts, sizeof( counts ) );
			return bytes;
		}

		bool test_header( ) {
			const std::vector< std::uint8_t > bytes = demo_bytes( "sp_a1_intro2", 565 );
			demos::demo_header_t              header{ };
			const bool                        read = demos::parse_header( bytes.data( ), bytes.size( ), header ) && header.m_demo_protocol == 4 && header.m_network_protocol == 2001 &&
			                  std::strcmp( header.m_map, "sp_a1_intro2" ) == 0 && std::strcmp( header.m_game_directory, "portal2" ) == 0 && header.m_ticks == 565 && header.m_frames == 282 &&
			                  header.m_signon_length == 12345 && header.m_playback_time > 9.41f && header.m_playback_time < 9.42f;

			std::vector< std::uint8_t > wrong        = bytes;
			wrong[ 0 ]                               = 'X';
			std::vector< std::uint8_t > unterminated = bytes;
			std::memset( unterminated.data( ) + 16 + 520, 'a', 260 );

			return read && !demos::parse_header( wrong.data( ), wrong.size( ), header ) && !demos::parse_header( bytes.data( ), bytes.size( ) - 1, header ) &&
			       !demos::parse_header( unterminated.data( ), unterminated.size( ), header ) && !demos::parse_header( nullptr, 0, header );
		}

		// one frame: command, tick, slot.
		void add_frame( std::vector< std::uint8_t >& bytes, std::uint8_t command, std::int32_t tick ) {
			bytes.push_back( command );
			const auto* tick_bytes = reinterpret_cast< const std::uint8_t* >( &tick );
			bytes.insert( bytes.end( ), tick_bytes, tick_bytes + sizeof( tick ) );
			bytes.push_back( 0 );
		}

		void add_int( std::vector< std::uint8_t >& bytes, std::int32_t value ) {
			const auto* value_bytes = reinterpret_cast< const std::uint8_t* >( &value );
			bytes.insert( bytes.end( ), value_bytes, value_bytes + sizeof( value ) );
		}

		// a packet or sign-on frame: two command infos (the first's view
		// origin at +4), two sequence numbers, then a body of body_size bytes.
		void add_packet( std::vector< std::uint8_t >& bytes, std::uint8_t command, std::int32_t tick, const vector_t& eye, std::int32_t body_size ) {
			add_frame( bytes, command, tick );
			std::uint8_t info[ 2 * 76 ]{ };
			std::memcpy( info + 4, &eye, sizeof( eye ) );
			bytes.insert( bytes.end( ), info, info + sizeof( info ) );
			add_int( bytes, 1 );
			add_int( bytes, 2 );
			add_int( bytes, body_size );
			bytes.insert( bytes.end( ), static_cast< std::size_t >( body_size ), 0xAB );
		}

		// #256: each packet frame's eye position, in order, past every other
		// command; sign-on frames and negative ticks are left out; a cut file
		// or an unknown command fails after what came before.
		bool test_positions( ) {
			std::vector< std::uint8_t > bytes = demo_bytes( "sp_a1_intro2", 565 );
			add_packet( bytes, 1, -1, { 9.0f, 9.0f, 9.0f }, 40 );  // sign-on
			add_frame( bytes, 6, -1 );                             // data tables
			add_int( bytes, 3 );
			bytes.insert( bytes.end( ), 3, 0 );
			add_frame( bytes, 3, 0 );  // sync tick
			add_packet( bytes, 2, 0, { 1.0f, 2.0f, 64.0f }, 10 );
			add_frame( bytes, 5, 1 );  // user command
			add_int( bytes, 7 );
			add_int( bytes, 2 );
			bytes.insert( bytes.end( ), 2, 0 );
			add_frame( bytes, 4, 1 );  // console command
			add_int( bytes, 4 );
			bytes.insert( bytes.end( ), { 'j', 'u', 'm', 0 } );
			add_frame( bytes, 8, 1 );  // custom data
			add_int( bytes, 0 );
			add_int( bytes, 1 );
			bytes.push_back( 0 );
			add_frame( bytes, 9, 1 );  // string tables
			add_int( bytes, 0 );
			add_packet( bytes, 2, 1, { 3.0f, 4.0f, 128.0f }, 0 );
			add_packet( bytes, 2, -5, { 5.0f, 5.0f, 5.0f }, 0 );  // before the run: left out
			const std::vector< std::uint8_t > open = bytes;
			add_frame( bytes, 7, 2 );                            // stop
			add_packet( bytes, 2, 3, { 7.0f, 7.0f, 7.0f }, 0 );  // after the stop: never read

			std::vector< demos::demo_position_t > positions;
			const bool                            read = demos::read_positions( bytes.data( ), bytes.size( ), positions ) && positions.size( ) == 2 && positions[ 0 ].m_tick == 0 &&
			                  positions[ 0 ].m_eye.m_y == 2.0f && positions[ 0 ].m_eye.m_z == 64.0f && positions[ 1 ].m_tick == 1 && positions[ 1 ].m_eye.m_x == 3.0f;

			// without a stop the file just ends; cut inside a frame it fails.
			const bool ended = demos::read_positions( open.data( ), open.size( ), positions ) && positions.size( ) == 2;
			const bool cut   = !demos::read_positions( open.data( ), open.size( ) - 1, positions ) && positions.size( ) == 2;

			std::vector< std::uint8_t > unknown = demo_bytes( "sp_a1_intro2", 565 );
			add_packet( unknown, 2, 0, { 1.0f, 1.0f, 1.0f }, 0 );
			add_frame( unknown, 42, 1 );
			const bool refused = !demos::read_positions( unknown.data( ), unknown.size( ), positions ) && positions.size( ) == 1;

			std::vector< std::uint8_t > negative = demo_bytes( "sp_a1_intro2", 565 );
			add_frame( negative, 4, 0 );
			add_int( negative, -1 );
			const bool bad_length = !demos::read_positions( negative.data( ), negative.size( ), positions ) && positions.empty( );
			const bool not_demo   = !demos::read_positions( bytes.data( ) + 1, bytes.size( ) - 1, positions ) && !demos::read_positions( nullptr, 0, positions );

			if( !( read && ended && cut && refused && bad_length && not_demo ) )
				std::printf( "  read=%d ended=%d cut=%d refused=%d bad_length=%d not_demo=%d\n", read, ended, cut, refused, bad_length, not_demo );
			return read && ended && cut && refused && bad_length && not_demo;
		}

		bool test_names( ) {
			// 1700000000 is 2023-11-14 22:13:20 UTC.
			// no '.' but the extension's: playdemo would take ".41" as one (#282).
			return demos::file_name( "sp_a1_intro2", 1700000000, 565 ) == "sp_a1_intro2_20231114-221320_9-41.dem" &&
			       demos::file_name( "sp_a1_intro2", 1700000000, -1 ) == "sp_a1_intro2_20231114-221320_reset.dem" &&
			       demos::file_name( "mp_coop_doors", 0, 5708 ) == "mp_coop_doors_19700101-000000_1-35-13.dem" &&
			       demos::file_name( "sp_a1_intro1", 951782400, 0 ) == "sp_a1_intro1_20000229-000000_0-00.dem" &&
			       demos::reset_demo( demos::file_name( "sp_a1_intro2", 1700000000, -1 ).c_str( ) ) && !demos::reset_demo( demos::file_name( "sp_a1_intro2", 1700000000, 565 ).c_str( ) );
		}

		bool test_prune( ) {
			demo_t      index[ 5 ]{ };
			const char* files[]{ "e.dem", "d.dem", "c.dem", "b.dem", "a.dem" };  // newest first
			for( int entry = 0; entry < 5; ++entry )
				copy_text( index[ entry ].m_file, files[ entry ] );
			index[ 1 ].m_pb = true;
			index[ 4 ].m_pb = true;

			// keep two non-PB demos: e and c stay, b goes; PBs never go.
			const std::vector< std::string > prune = demos::to_prune( index, 5, 2 );
			return prune == std::vector< std::string >{ "b.dem" } && demos::to_prune( index, 5, 0 ).empty( ) && demos::to_prune( index, 5, 10 ).empty( );
		}

		// the game's side: "records" by writing a demo file into a fake game
		// folder when the recording stops.
		class FakeRecorder final : public demos::DemoRecorder {
		public:
			explicit FakeRecorder( fs::path folder )
			    : m_folder( std::move( folder ) ) {
			}

			bool start( const char* name ) override {
				m_name = name;
				++m_starts;
				return true;
			}
			void stop( ) override {
				const std::vector< std::uint8_t > bytes = demo_bytes( "sp_a1_intro2", 565 );
				write_file( ( m_folder / ( m_name + ".dem" ) ).u8string( ), std::string( bytes.begin( ), bytes.end( ) ) );
				++m_stops;
			}
			std::string finished_path( const char* name ) override {
				return ( m_folder / ( std::string( name ) + ".dem" ) ).u8string( );
			}

			fs::path    m_folder;
			std::string m_name;
			int         m_starts{ };
			int         m_stops{ };
		};

		std::int64_t g_clock{ 1700000000 };

		bool test_recording( ) {
			const TempFolder folder{ "demos" };
			const fs::path   root = fs::u8path( folder.path( ) );
			std::error_code  error;
			fs::create_directories( root / "game", error );
			const std::string user = root.u8string( );

			Events       events;
			Store        store;
			FakeRecorder recorder( root / "game" );
			demos::Demos demos;
			game_state_t state{ };
			state.m_interval_per_tick = 1.0f / 60.0f;
			bool ok                   = store.open( user.c_str( ) ) && demos.install( { &events, &store, &recorder, user + "/demos", 2, []( ) {
                                                                         return g_clock;
                                                                     } } );

			// a finished attempt: recorded, moved out under its final name, a PB.
			events.dispatch( frame_event_t{ 1, 0.0f, &state } );
			events.dispatch( level_start_event_t{ "sp_a1_intro2", 100 } );
			const bool started = demos.recording( ) && recorder.m_starts == 1;
			events.dispatch( cm_timer_stop_event_t{ 665, 565, true } );
			events.dispatch( level_end_event_t{ "sp_a1_intro2", 700 } );
			demos.flush( );
			const fs::path       first = root / "demos" / "sp_a1_intro2_20231114-221320_9-41.dem";
			demos::demo_header_t header{ };
			ok = ok && started && !demos.recording( ) && fs::exists( first ) && !fs::exists( root / "game" / "p2sr_sp_a1_intro2.dem" ) && demos::read_header( first.u8string( ), header ) &&
			     header.m_ticks == 565;

			// three resets, a second apart: with two non-PB demos kept, the oldest reset goes.
			for( int attempt = 0; attempt < 3; ++attempt ) {
				++g_clock;
				events.dispatch( level_start_event_t{ "sp_a1_intro2", 100 } );
				events.dispatch( restart_event_t{ "sp_a1_intro2", 150 } );
				demos.flush( );
				store.close( );  // the store's writes land; then the next prune sees them
				store.open( user.c_str( ) );
			}
			const bool pruned = fs::exists( first ) && !fs::exists( root / "demos" / "sp_a1_intro2_20231114-221321_reset.dem" ) &&
			                    fs::exists( root / "demos" / "sp_a1_intro2_20231114-221322_reset.dem" ) && fs::exists( root / "demos" / "sp_a1_intro2_20231114-221323_reset.dem" );

			demo_t            index[ 8 ]{ };
			const std::size_t count   = store.demos( "sp_a1_intro2", index, 8 );
			bool              pb_kept = false;
			for( std::size_t entry = 0; entry < count; ++entry )
				pb_kept = pb_kept || ( index[ entry ].m_pb && index[ entry ].m_ticks == 565 );
			const bool indexed = count == 3 && pb_kept;

			// another tool (SAR) already records: no second recording.
			state.m_demo_recording = true;
			events.dispatch( frame_event_t{ 2, 0.0f, &state } );
			events.dispatch( level_start_event_t{ "sp_a1_intro2", 100 } );
			const bool coexist = !demos.recording( ) && recorder.m_starts == 4;

			// switched off (auto_demos 0): nothing starts.
			state.m_demo_recording = false;
			events.dispatch( frame_event_t{ 3, 0.0f, &state } );
			demos.set_enabled( false );
			events.dispatch( level_start_event_t{ "sp_a1_intro2", 100 } );
			const bool disabled = !demos.recording( ) && recorder.m_starts == 4;

			demos.remove( );
			store.close( );
			if( !( ok && pruned && indexed && coexist && disabled ) )
				std::printf( "  ok=%d pruned=%d indexed=%d (count %zu) coexist=%d disabled=%d\n", ok, pruned, indexed, count, coexist, disabled );
			return ok && pruned && indexed && coexist && disabled;
		}

		// the setting is added on first use, read as set, and rejects nothing it should keep.
		bool test_keep_setting( ) {
			Config             config;
			bool               ok      = demos::keep_setting( config ) == 100;
			const setting_id_t setting = config.find( "demos_keep" );
			ok                         = ok && setting != invalid_setting && config.set_integer( setting, 7 ) && demos::keep_setting( config ) == 7;
			return ok && config.set_integer( setting, 0 ) && demos::keep_setting( config ) == 0;
		}

		constexpr test_t tests[]{
		    { "demos header", test_header },
		    { "demos names", test_names },
		    { "demos positions", test_positions },
		    { "demos prune", test_prune },
		    { "demos recording", test_recording },
		    { "demos keep setting", test_keep_setting },
		};
	}

	// demos tests go here, in this file only.
	test_table_t demos_tests( ) noexcept {
		return make_table( tests );
	}
}
