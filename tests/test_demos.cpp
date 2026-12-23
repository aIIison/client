#include "boards/board_runs.h"
#include "demo_files/demo_carried.h"
#include "demos/demo_commands.h"
#include "demo_files/demo_entities.h"
#include "demo_files/demo_lag.h"
#include "demo_files/demo_positions.h"
#include "demo_files/demo_reader.h"
#include "demo_files/demo_runner.h"
#include "demo_files/demo_signals.h"
#include "demos/demo_signature.h"
#include "demos/demo_timing.h"
#include "demo_files/demo_usercmds.h"
#include "demos/demo_values.h"
#include "demos/demo_stamps.h"
#include "demos/demo_start.h"
#include "demos/demos.h"
#include "demos/stamp_summary.h"
#include "demos/watched_run.h"
#include "blake3.h"
#include "config.h"
#include "events.h"
#include "os.h"
#include "run/rules.h"
#include "settings/settings_model.h"
#include "store.h"
#include "test_demo_files.h"
#include "test_support.h"
#include "tests.h"
#include "text.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>
#include <system_error>
#include <vector>

namespace p2sr::tests {
	namespace {
		namespace fs = std::filesystem;

		// sets the header's sign-on length to everything written so far.
		void end_signon( std::vector< std::uint8_t >& bytes ) {
			const std::int32_t length = static_cast< std::int32_t >( bytes.size( ) - demos::header_size );
			std::memcpy( bytes.data( ) + 16 + 1044 + 8, &length, sizeof( length ) );
		}

		// adds a console command frame.
		void add_console_command( std::vector< std::uint8_t >& bytes, std::int32_t tick, const char* line ) {
			add_frame( bytes, 4, tick );
			add_int( bytes, static_cast< std::int32_t >( std::strlen( line ) + 1 ) );
			bytes.insert( bytes.end( ), line, line + std::strlen( line ) + 1 );
		}

		// writes a demo's bytes to a file.
		bool write_demo( const std::string& path, const std::vector< std::uint8_t >& bytes ) {
			return write_file( path, std::string( bytes.begin( ), bytes.end( ) ) );
		}

		// a save's or coop transition's demo: only the frames after the sign-on (19388 on its clock) count.
		std::vector< std::uint8_t > saved_demo( ) {
			std::vector< std::uint8_t > saved = demo_bytes( "sp_a1_intro1", -19458 );
			add_packet( saved, 1, 19388, { }, 4 );
			add_frame( saved, 6, 19390 );
			saved.insert( saved.end( ), 4, 0 );
			end_signon( saved );
			add_frame( saved, 3, 0 );
			add_packet( saved, 2, 0, { }, 4 );
			add_packet( saved, 2, 1404, { }, 4 );
			add_console_command( saved, -19458, "setpause nomsg" );  // paused and unpaused: plays on
			add_console_command( saved, -19458, "unpause nomsg" );
			add_frame( saved, 7, -19458 );

			return saved;
		}

		// a coop level's: paused at 5024 for good, its stop at 5211.
		std::vector< std::uint8_t > paused_demo( ) {
			std::vector< std::uint8_t > coop = demo_bytes( "mp_coop_start", 5211 );
			end_signon( coop );
			add_frame( coop, 3, 0 );
			add_packet( coop, 2, 5020, { }, 4 );
			add_console_command( coop, 5024, "setpause nomsg" );
			add_packet( coop, 2, 5070, { }, 4 );
			add_frame( coop, 7, 5211 );

			return coop;
		}

		// a fullgame demo that ended on a map change: its header counts -552 ticks, its frames play 1750.
		// from a save or after a coop transition only the frames after the sign-on count; one that pauses
		// for good plays to its pause.
		bool test_playback_ticks( ) {
			const TempFolder folder{ "playback_ticks" };

			// a demo ended by a map change, and a whole one.
			std::vector< std::uint8_t > bytes = demo_bytes( "sp_a1_intro6", -552 );
			end_signon( bytes );
			add_frame( bytes, 3, 0 );
			add_packet( bytes, 2, 0, { }, 4 );
			add_packet( bytes, 2, 1750, { }, 4 );
			add_frame( bytes, 7, -552 );
			std::vector< std::uint8_t > whole = demo_bytes( "sp_a1_intro6", 556 );
			end_signon( whole );
			add_packet( whole, 2, 550, { }, 4 );
			add_frame( whole, 7, 556 );
			const std::string path      = folder.file( "fullgame_7.dem" );
			const std::string plain     = folder.file( "plain.dem" );
			const std::string from_save = folder.file( "fullgame.dem" );
			const std::string paused    = folder.file( "coop.dem" );

			// each plays the ticks its frames say; a missing file none.
			return write_demo( path, bytes ) && write_demo( plain, whole ) && write_demo( from_save, saved_demo( ) ) &&
			       demos::playback_ticks( path ) == 1750 && demos::playback_ticks( plain ) == 556 &&
			       demos::playback_ticks( from_save ) == 1404 && write_demo( paused, paused_demo( ) ) &&
			       demos::playback_ticks( paused ) == 5024 && demos::playback_ticks( folder.file( "none.dem" ) ) == 0;
		}

		bool test_header( ) {
			const std::vector< std::uint8_t > bytes = demo_bytes( "sp_a1_intro2", 565 );
			demos::demo_header_t              header{ };
			const bool                        read = demos::parse_header( bytes.data( ), bytes.size( ), header ) &&
			                  header.m_demo_protocol == 4 && header.m_network_protocol == 2001 &&
			                  std::strcmp( header.m_map, "sp_a1_intro2" ) == 0 &&
			                  std::strcmp( header.m_game_directory, "portal2" ) == 0 && header.m_ticks == 565 &&
			                  header.m_frames == 282 && header.m_signon_length == 12345 &&
			                  header.m_playback_time > 9.41f && header.m_playback_time < 9.42f;

			std::vector< std::uint8_t > wrong        = bytes;
			wrong[ 0 ]                               = 'X';
			std::vector< std::uint8_t > unterminated = bytes;
			std::memset( unterminated.data( ) + 16 + 520, 'a', 260 );

			return read && !demos::parse_header( wrong.data( ), wrong.size( ), header ) &&
			       !demos::parse_header( bytes.data( ), bytes.size( ) - 1, header ) &&
			       !demos::parse_header( unterminated.data( ), unterminated.size( ), header ) &&
			       !demos::parse_header( nullptr, 0, header );
		}

		// a demo with every kind of command around four packets, two of them left out.
		std::vector< std::uint8_t > every_command_demo( ) {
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

			return bytes;
		}

		// a cut file, an unknown command and a negative length fail after what came before.
		bool positions_refused( const std::vector< std::uint8_t >& bytes, const std::vector< std::uint8_t >& open ) {
			std::vector< demos::demo_position_t > positions;

			// without a stop the file just ends; cut inside a frame it fails.
			const bool ended = demos::read_positions( open.data( ), open.size( ), positions ) && positions.size( ) == 2;
			const bool cut   = !demos::read_positions( open.data( ), open.size( ) - 1, positions ) &&
			                 positions.size( ) == 2;

			// an unknown command.
			std::vector< std::uint8_t > unknown = demo_bytes( "sp_a1_intro2", 565 );
			add_packet( unknown, 2, 0, { 1.0f, 1.0f, 1.0f }, 0 );
			add_frame( unknown, 42, 1 );
			const bool refused = !demos::read_positions( unknown.data( ), unknown.size( ), positions ) &&
			                     positions.size( ) == 1;

			// a negative length, then bytes that aren't a demo.
			std::vector< std::uint8_t > negative = demo_bytes( "sp_a1_intro2", 565 );
			add_frame( negative, 4, 0 );
			add_int( negative, -1 );
			const bool bad_length = !demos::read_positions( negative.data( ), negative.size( ), positions ) &&
			                        positions.empty( );
			const bool not_demo = !demos::read_positions( bytes.data( ) + 1, bytes.size( ) - 1, positions ) &&
			                      !demos::read_positions( nullptr, 0, positions );

			if( !( ended && cut && refused && bad_length && not_demo ) )
				std::printf( "  ended=%d cut=%d refused=%d bad_length=%d not_demo=%d\n", ended, cut, refused,
				             bad_length, not_demo );

			return ended && cut && refused && bad_length && not_demo;
		}

		// each packet frame's origin (the feet), in order, past every other
		// command; sign-on frames and negative ticks are left out; a cut file
		// or an unknown command fails after what came before.
		bool test_positions( ) {
			std::vector< std::uint8_t > bytes = every_command_demo( );

			// one more packet after the stop is never read.
			const std::vector< std::uint8_t > open = bytes;
			add_frame( bytes, 7, 2 );                            // stop
			add_packet( bytes, 2, 3, { 7.0f, 7.0f, 7.0f }, 0 );  // after the stop: never read

			std::vector< demos::demo_position_t > positions;
			const bool read = demos::read_positions( bytes.data( ), bytes.size( ), positions ) &&
			                  positions.size( ) == 2 && positions[ 0 ].m_tick == 0 &&
			                  positions[ 0 ].m_origin.m_y == 2.0f && positions[ 0 ].m_origin.m_z == 64.0f &&
			                  positions[ 1 ].m_tick == 1 && positions[ 1 ].m_origin.m_x == 3.0f;

			if( !read )
				std::printf( "  read=%d\n", read );

			return read && positions_refused( bytes, open );
		}

		// a packet's tick and where its view was.
		struct view_t {
			std::int32_t m_tick;
			float        m_x;
		};

		// the views a demo plays.
		std::vector< view_t > played_views( const std::vector< std::uint8_t >& demo ) {
			std::vector< demos::demo_position_t > positions;
			std::vector< view_t >                 views;
			demos::read_positions( demo.data( ), demo.size( ), positions );

			for( const demos::demo_position_t& position : positions )
				views.push_back( { position.m_tick, position.m_origin.m_x } );

			return views;
		}

		// the packets the view's speed changes at; every one without a demo.
		std::size_t speed_changes( const std::vector< view_t >& views ) {
			std::size_t count{ views.empty( ) ? std::size_t{ 1000 } : 0 };

			for( std::size_t at = 2; at < views.size( ); ++at ) {
				const float moved = ( views[ at ].m_x - views[ at - 1 ].m_x ) *
				                    static_cast< float >( views[ at - 1 ].m_tick - views[ at - 2 ].m_tick );
				const float before = ( views[ at - 1 ].m_x - views[ at - 2 ].m_x ) *
				                     static_cast< float >( views[ at ].m_tick - views[ at - 1 ].m_tick );
				count += std::fabs( moved - before ) > 0.1f ? 1 : 0;
			}

			return count;
		}

		// a demo's start, recorded with this many players.
		std::vector< std::uint8_t > recorded_start( std::uint32_t players ) {
			std::vector< std::uint8_t > demo = demo_bytes( "mp_coop_doors", 200 );
			add_player( demo, 0, players );
			add_frame( demo, 3, 0 );

			return demo;
		}

		// two packets on a tick, then none; a user command with each.
		std::vector< std::uint8_t > clumped_demo( std::uint32_t players ) {
			std::vector< std::uint8_t > demo = recorded_start( players );

			for( std::int32_t tick = 1; tick <= 200; ++tick ) {
				add_server_packet( demo, tick + tick % 2, static_cast< std::uint32_t >( 5000 + tick ),
				                   { static_cast< float >( tick ) * 4.0f, 0.0f, 0.0f } );
				add_frame( demo, 5, tick + tick % 2 );
				add_int( demo, tick );
				add_int( demo, 0 );
			}

			add_frame( demo, 7, 201 );
			return demo;
		}

		// keeps the last tick, and clears ordered on a frame that goes back or past 202; walks on.
		bool note_frame_order( const demos::frame_t& frame, std::int32_t& last, bool& ordered ) {
			if( frame.m_tick > 0 ) {
				ordered = ordered && frame.m_tick >= last && frame.m_tick <= 202;
				last    = frame.m_tick;
			}

			return true;
		}

		// do the demo's frames after the start stay in tick order, none past tick 202?
		bool frames_in_order( const std::vector< std::uint8_t >& demo ) {
			std::int32_t last{ };
			bool         ordered{ true };
			const auto   check = [ & ]( const demos::frame_t& frame ) {
                return note_frame_order( frame, last, ordered );
			};
			demos::walk_frames( demo.data( ), demo.size( ), demos::header_size, false, check );

			return ordered;
		}

		// does a host's clumped demo play at the server's pace, its frames still in order?
		bool evens_clumps( ) {
			std::vector< std::uint8_t > host   = clumped_demo( 2 );
			const std::size_t           before = speed_changes( played_views( host ) );
			const bool                  evened = demos::even_playback( host.data( ), host.size( ) ) && before > 100 &&
			                    speed_changes( played_views( host ) ) <= 2;

			// every frame stays in order, and near where it was.
			const bool ordered = frames_in_order( host );

			if( !( evened && ordered ) )
				std::printf( "even playback: evened=%d ordered=%d\n", evened, ordered );

			return evened && ordered;
		}

		// does a guest's view that moves once per two ticks move evenly?
		bool evens_paired_ticks( ) {
			std::vector< std::uint8_t > guest = recorded_start( 2 );

			for( std::int32_t tick = 3; tick <= 300; tick += 3 )
				add_server_packet( guest, tick, static_cast< std::uint32_t >( 5000 + tick ),
				                   { static_cast< float >( tick / 2 ) * 8.0f, 0.0f, 0.0f } );

			const std::size_t stepped = speed_changes( played_views( guest ) );
			const bool        paired  = demos::even_playback( guest.data( ), guest.size( ) ) && stepped > 90 &&
			                    speed_changes( played_views( guest ) ) <= 2;

			if( !paired )
				std::printf( "even playback: paired=%d\n", paired );

			return paired;
		}

		// are a single player demo, one without packets and no demo left alone?
		bool leaves_others( ) {
			std::vector< std::uint8_t >       alone = clumped_demo( 1 );
			std::vector< std::uint8_t >       empty = recorded_start( 2 );
			const std::vector< std::uint8_t > same  = alone;

			const bool left = !demos::even_playback( alone.data( ), alone.size( ) ) && alone == same &&
			                  !demos::even_playback( empty.data( ), empty.size( ) ) &&
			                  !demos::even_playback( nullptr, 0 );

			if( !left )
				std::printf( "even playback: left=%d\n", left );

			return left;
		}

		// a coop demo whose packets came in clumps plays them at the
		// server's pace, and one whose view moves once per pair of the server's
		// ticks, with a packet every three, moves evenly too.
		bool test_even_playback( ) {
			return evens_clumps( ) && evens_paired_ticks( ) && leaves_others( );
		}

		// the file played: an even copy for a coop demo, by turns two of them,
		// and the demo itself for any other.
		bool test_even_demo( ) {
			const TempFolder folder{ "even_demo" };

			// a short coop demo and a single player one.
			std::vector< std::uint8_t > coop = demo_bytes( "mp_coop_doors", 2 );
			add_player( coop, 1, 2 );
			add_frame( coop, 3, 0 );
			add_server_packet( coop, 1, 100, { } );
			add_server_packet( coop, 2, 101, { } );
			add_frame( coop, 7, 2 );
			const std::string path  = folder.file( "coop.dem" );
			const std::string alone = folder.file( "alone.dem" );
			const bool        wrote = write_demo( path, coop ) && write_file( alone, walking_demo( "sp_a1_intro2" ) );

			// two copies of the coop one by turns.
			const std::string first  = demos::even_demo( path, folder.path( ) );
			const std::string second = demos::even_demo( path, folder.path( ) );
			std::error_code   error;
			const bool        copies = first != path && second != path && first != second &&
			                    fs::exists( fs::u8path( first ), error ) && fs::exists( fs::u8path( second ), error );

			// the single player one, or without a folder for copies: the demo itself.
			const bool plain = demos::even_demo( alone, folder.path( ) ) == alone &&
			                   demos::even_demo( path, folder.file( "none" ) ) == path;

			return wrote && copies && plain;
		}

		// is the run the last ticks of the positions, waiting at its start when it started late?
		bool keeps_run( ) {
			std::vector< demos::demo_position_t > positions;

			for( std::int32_t tick = 0; tick <= 30; tick += 3 )
				positions.push_back( { tick, { static_cast< float >( tick ), 0.0f, 0.0f } } );

			// the last 20 ticks.
			auto run = positions;
			demos::keep_run( run, 20 );
			const bool kept = run.size( ) == 8 && run[ 0 ].m_tick == 10 && run[ 0 ].m_origin.m_x == 9.0f &&
			                  run[ 1 ].m_tick == 12 && run.back( ).m_tick == 30;

			// without a time, or one far past the demo, everything.
			run = positions;
			demos::keep_run( run, no_time );
			demos::keep_run( run, 30 + demos::max_late_start + 1 );
			const bool whole = run.size( ) == positions.size( ) && run[ 0 ].m_tick == 0;

			// a demo that started 600 ticks into its run waits at its start.
			demos::keep_run( run, 630 );
			const bool late = run.size( ) == positions.size( ) + 1 && run[ 0 ].m_tick == -600 && run[ 1 ].m_tick == 0 &&
			                  run[ 0 ].m_origin.m_x == 0.0f;

			if( !( kept && whole && late ) )
				std::printf( "  coop: kept %d whole %d late %d\n", kept, whole, late );

			return kept && whole && late;
		}

		// are the server's ticks read from the packets, the last one behind a text too?
		bool reads_server_ticks( ) {
			// the server's ticks: the demo's own skip where its game waited.
			std::vector< std::uint8_t >         demo = demo_bytes( "mp_coop_doors", 30 );
			std::vector< demos::server_tick_t > ticks;
			demos::read_server_ticks( demo.data( ), demo.size( ), ticks );
			const bool silent = ticks.empty( ) && demos::demo_tick_at( ticks, 100 ) == -1;
			add_server_packet( demo, 0, 109, { } );
			add_server_packet( demo, 3, 112, { } );
			add_server_packet( demo, 60, 130, { } );
			demos::read_server_ticks( demo.data( ), demo.size( ), ticks );
			const bool told = ticks.size( ) == 3 && demos::demo_tick_at( ticks, 113 ) == 3 &&
			                  demos::demo_tick_at( ticks, 125 ) == 60 && demos::demo_tick_at( ticks, 1 ) == 0 &&
			                  ticks[ 0 ].m_acknowledged == 2;

			// the last packet's tick is read behind a text (16, "a") too.
			add_packet( demo, 2, 63, { }, 12 );
			bit_writer_t text;
			text.put( 16, 6 );
			text.put( 'a', 8 );
			text.put( 0, 8 );
			text.put( 4, 6 );
			text.put( 133, 32 );
			std::copy( text.m_bytes.begin( ), text.m_bytes.end( ), demo.end( ) - 12 );

			const bool behind = demos::last_server_tick( demo.data( ), demo.size( ) ) == 133 &&
			                    demos::last_server_tick( nullptr, 0 ) == -1;

			return silent && told && behind;
		}

		// which robot a demo recorded in this slot, with this many players, played.
		robot_t recorded_robot_of( std::uint32_t slot, std::uint32_t players ) {
			std::vector< std::uint8_t > bytes = demo_bytes( "mp_coop_doors", 10 );
			add_player( bytes, slot, players );
			add_frame( bytes, 7, 10 );

			return demos::recorded_robot( bytes.data( ), bytes.size( ) );
		}

		// a coop demo: the run is its last final_ticks, and the sign-on names
		// the recording player's slot after the server's text.
		bool test_coop_demo( ) {
			const bool run = keeps_run( );

			if( !reads_server_ticks( ) )
				return false;

			// the slot names the robot, and one player is none.
			const bool robots = recorded_robot_of( 0, 2 ) == robot_t::blue &&
			                    recorded_robot_of( 1, 2 ) == robot_t::orange &&
			                    recorded_robot_of( 0, 1 ) == robot_t::none &&
			                    demos::recorded_robot( nullptr, 0 ) == robot_t::none;

			return run && robots;
		}

		// a user command of a slot with its number and tick_count.
		demos::demo_usercmd_t lag_command( std::uint8_t slot, std::int32_t number, std::int32_t tick_count ) {
			demos::demo_usercmd_t made{ };
			made.m_slot             = slot;
			made.m_command.m_number = number;
			made.m_command.m_tick   = tick_count;

			return made;
		}

		// commands 1000 on, one a tick from tick_count 300; another slot's and one without a tick_count don't count.
		std::vector< demos::demo_usercmd_t > lag_commands( ) {
			std::vector< demos::demo_usercmd_t > commands;

			for( std::int32_t index = 0; index < 400; ++index )
				commands.push_back( lag_command( 0, 1000 + index, 300 + index ) );

			commands.push_back( lag_command( 1, 5000, 300 ) );
			commands.push_back( lag_command( 0, 6000, 0 ) );

			return commands;
		}

		// a host's: packet S says it had the command of tick S - 1.
		std::vector< demos::server_tick_t > host_ticks( ) {
			std::vector< demos::server_tick_t > host;

			for( std::int32_t server = 301; server < 700; ++server )
				host.push_back( { server, server, 1000 + server - 301 } );

			return host;
		}

		// a guest's: a packet every three ticks with the commands up to 4 back (5 or 6 when held), one second
		// only ever late, and packets naming no command of the demo (another slot's, one long gone).
		std::vector< demos::server_tick_t > guest_ticks( ) {
			std::vector< demos::server_tick_t > guest;

			for( std::int32_t server = 306; server < 700; server += 3 ) {
				const std::int32_t late = server >= 480 && server < 540 ? 7 : 4 + server / 3 % 3;
				guest.push_back( { server, server, 1000 + server - 1 - late - 300 } );
			}

			guest.push_back( { 700, 700, 5000 } );
			guest.push_back( { 701, 701, 6000 } );
			guest.push_back( { 702, 702, 12 } );

			return guest;
		}

		// the lag of host and guest, and -1 when no packet tells it.
		bool finds_command_lag( ) {
			const std::vector< demos::demo_usercmd_t > commands = lag_commands( );
			const std::vector< demos::server_tick_t >  host     = host_ticks( );
			const std::vector< demos::server_tick_t >  guest    = guest_ticks( );

			// a demo whose packets name none of its commands, or ran them
			// before they were made, or more than half a second after.
			const std::vector< demos::server_tick_t > none{
			    { 400, 400, 5000 }, { 401, 401, 1200 }, { 402, 402, 1001 } };

			const bool lag = demos::command_lag( commands, host ) == 0 && demos::command_lag( commands, guest ) == 4 &&
			                 demos::command_lag( commands, none ) == -1 && demos::command_lag( { }, host ) == -1 &&
			                 demos::command_lag( commands, { } ) == -1;
			if( !lag )
				std::printf( "    command lag: host %d guest %d none %d\n", demos::command_lag( commands, host ),
				             demos::command_lag( commands, guest ), demos::command_lag( commands, none ) );

			return lag;
		}

		// a guest's late packet: its client's clock ran off the server's,
		// and what ran in between is spread over its commands.
		bool spreads_late_packet( ) {
			// two moments around the late packet.
			const std::vector< demos::server_tick_t > spike{ { 1, 1010, 1002 }, { 2, 1013, 1006 } };
			std::vector< demos::demo_moment_t >       moments( 2 );
			moments[ 0 ].m_tick         = 1;
			moments[ 0 ].m_command_tick = 1009;
			moments[ 1 ].m_tick         = 2;
			moments[ 1 ].m_command_tick = 1017;
			demos::take_server_ticks( moments, spike );

			// where they and the shots between them ran.
			const bool ran = moments[ 0 ].m_command_tick == 1009 && moments[ 1 ].m_command_tick == 1012 &&
			                 demos::ran_tick( spike, 1004 ) == 1011 && demos::ran_tick( spike, 1006 ) == 1012 &&
			                 demos::ran_tick( spike, 1002 ) == -1 && demos::ran_tick( spike, 1007 ) == -1 &&
			                 demos::ran_tick( { }, 1004 ) == -1;
			if( !ran )
				std::printf( "    command lag: a late packet's moment at %d, its shot at %d\n",
				             moments[ 1 ].m_command_tick, demos::ran_tick( spike, 1004 ) );

			return ran;
		}

		// how late the run's server ran a demo's commands, from the
		// newest command each packet says it had.
		bool test_command_lag( ) {
			const bool lag = finds_command_lag( );
			const bool ran = spreads_late_packet( );

			return lag && ran;
		}

		// a packet at tick with the recording player's conditions and taunt.
		coop_packet_t signal_packet( std::int32_t tick, std::int32_t conditions, const char* taunt ) {
			coop_packet_t made{ };
			made.m_tick        = tick;
			made.m_server_tick = static_cast< std::uint32_t >( 1000 + tick );
			made.m_conditions  = conditions;
			made.m_taunt       = taunt;

			return made;
		}

		// a countdown everyone was sent, a ping only the other player was sent, a named taunt, the other's ping.
		std::vector< std::uint8_t > signals_demo( ) {
			std::vector< std::uint8_t > demo = demo_bytes( "mp_coop_doors", 400 );
			add_coop_start( demo, 1 );

			// enter, then the countdown.
			coop_packet_t start = signal_packet( 100, 0, "" );
			start.m_enters      = true;
			add_coop_packet( demo, start );
			coop_packet_t countdown = signal_packet( 110, 2, nullptr );
			countdown.m_ping        = "countdown";
			countdown.m_pinger      = 2;
			countdown.m_delay       = 3.0f;
			countdown.m_ping_at     = { -300.0f, 400.0f, 20.0f };
			add_coop_packet( demo, countdown );
			add_coop_packet( demo, signal_packet( 150, 0, nullptr ) );
			add_coop_packet( demo, signal_packet( 200, 2, nullptr ) );
			add_coop_packet( demo, signal_packet( 260, 1, "laugh" ) );
			coop_packet_t other = signal_packet( 300, -1, nullptr );
			other.m_ping        = "look";
			other.m_pinger      = 1;
			add_coop_packet( demo, other );
			add_frame( demo, 7, 400 );

			return demo;
		}

		// is a demo with a message the reader doesn't know, or a single player one, refused?
		bool signals_refused( const std::vector< std::uint8_t >& demo ) {
			std::vector< demos::demo_signal_t > signals;

			// a message the reader doesn't know, and a single player demo.
			std::vector< std::uint8_t > broken = demo;
			broken.pop_back( );
			broken.resize( broken.size( ) - 5 );
			bit_writer_t unknown;
			unknown.put( 60, 6 );
			unknown.put( 0, 26 );
			add_message_frame( broken, 2, 350, { }, unknown );
			add_frame( broken, 7, 400 );
			const bool refused = !demos::read_signals( broken.data( ), broken.size( ), signals ) && signals.empty( );
			std::vector< std::uint8_t > single = demo_bytes( "sp_a1_intro1", 10 );
			add_frame( single, 7, 10 );
			const bool alone = !demos::read_signals( single.data( ), single.size( ), signals ) && signals.empty( );

			if( !( refused && alone ) )
				std::printf( "    partner signals: refused %d alone %d\n", refused, alone );

			return refused && alone;
		}

		// which names a signal may have.
		bool signal_names( ) {
			const bool names = demos::signal_name( "robotDance" ) && demos::signal_name( "box_pickup" ) &&
			                   !demos::signal_name( "" ) && !demos::signal_name( "a b" ) &&
			                   !demos::signal_name( "a;quit" ) &&
			                   !demos::signal_name( std::string( 64, 'a' ).c_str( ) ) &&
			                   demos::signal_name( std::string( 63, 'a' ).c_str( ) );

			if( !names )
				std::printf( "    partner signals: names %d\n", names );

			return names;
		}

		// a coop demo's pings, countdowns and taunts; the other player's ping is left out, and a packet
		// that can't be read refuses the demo.
		bool test_partner_signals( ) {
			const std::vector< std::uint8_t > demo = signals_demo( );

			// the three signals of the recording player.
			std::vector< demos::demo_signal_t > signals;
			const bool read = demos::read_signals( demo.data( ), demo.size( ), signals ) && signals.size( ) == 3;
			const bool ping = read && signals[ 0 ].m_kind == demos::signal_kind_t::ping &&
			                  signals[ 0 ].m_tick == 1110 && std::strcmp( signals[ 0 ].m_name, "countdown" ) == 0 &&
			                  std::fabs( signals[ 0 ].m_delay - 3.0f ) < 0.01f &&
			                  signals[ 0 ].m_position.m_x == -300.0f && signals[ 0 ].m_position.m_y == 400.0f &&
			                  signals[ 0 ].m_position.m_z == 20.0f && signals[ 0 ].m_normal.m_z == 1.0f;
			const bool point = read && signals[ 1 ].m_kind == demos::signal_kind_t::point &&
			                   signals[ 1 ].m_tick == 1200 && std::strcmp( signals[ 1 ].m_name, "look" ) == 0;
			const bool taunt = read && signals[ 2 ].m_kind == demos::signal_kind_t::taunt &&
			                   signals[ 2 ].m_tick == 1260 && std::strcmp( signals[ 2 ].m_name, "laugh" ) == 0;

			if( !( ping && point && taunt ) )
				std::printf( "    partner signals: read %d (%zu) ping %d point %d taunt %d\n", read, signals.size( ),
				             ping, point, taunt );

			return ping && point && taunt && signals_refused( demo ) && signal_names( );
		}

		// the server's info: two players, the recording one in slot (1: entity 2, whose carrying the packets set).
		void add_carry_info( std::vector< std::uint8_t >& bytes, std::uint32_t slot ) {
			bit_writer_t info;
			info.put( 8, 6 );
			info.put( 0, 162 );
			info.put( slot, 8 );  // slot 1: entity 2, whose carrying the packets set
			info.put( 2, 8 );
			info.put_float( 1.0f / 60.0f );
			info.put( 'w', 8 );

			for( int text = 0; text < 4; ++text )
				info.put_string( "" );

			add_message_frame( bytes, 1, -1, { }, info );
		}

		// creates the two string tables with no entries yet.
		void add_empty_tables( std::vector< std::uint8_t >& bytes ) {
			bit_writer_t created;

			for( const char* name : { "downloadables", "instancebaseline" } ) {
				created.put( 12, 6 );
				created.put_string( name );
				created.put( 1024, 16 );
				created.put( 0, 11 );
				created.put( 0, 20 );
				created.put( 0, 1 );
				created.put( 0, 2 );
			}

			add_message_frame( bytes, 1, -1, { }, created );
		}

		// a send prop of this type, name, flags and bits.
		void add_carry_prop( bit_writer_t& tables, std::uint32_t type, const char* name, std::uint32_t flags,
		                     std::uint32_t bits ) {
			tables.put( type, 5 );
			tables.put_string( name );
			tables.put( flags, 19 );
			tables.put( 128, 8 );
			tables.put_float( 0.0f );
			tables.put_float( 1.0f );
			tables.put( bits, 7 );
		}

		// the start of a send table with this many props.
		void add_carry_table( bit_writer_t& tables, const char* name, std::uint32_t props ) {
			tables.put( 1, 1 );
			tables.put( 0, 1 );
			tables.put_string( name );
			tables.put( props, 10 );
		}

		// the world, the player and the cube's send tables and classes.
		void add_carry_classes( std::vector< std::uint8_t >& bytes ) {
			bit_writer_t tables;
			add_carry_table( tables, "DT_World", 1 );
			add_carry_prop( tables, 0, "m_nWorld", 1, 4 );
			add_carry_table( tables, "DT_Portal_Player", 1 );
			add_carry_prop( tables, 0, "m_hAttachedObject", 1, 21 );
			add_carry_table( tables, "DT_PropWeightedCube", 7 );
			add_carry_prop( tables, 0, "m_cellbits", 1, 5 );
			add_carry_prop( tables, 0, "m_cellX", 1, 10 );
			add_carry_prop( tables, 0, "m_cellY", 1, 10 );
			add_carry_prop( tables, 0, "m_cellZ", 1, 10 );
			add_carry_prop( tables, 2, "m_vecOrigin", 1u << 15, 5 );   // the offset in its cell
			add_carry_prop( tables, 2, "m_angRotation", 1u << 2, 0 );  // whole floats
			add_carry_prop( tables, 0, "m_bAwake", 1, 1 );
			tables.put( 0, 1 );
			tables.put( 3, 16 );
			const char* classes[][ 2 ]{ { "CWorld", "DT_World" },
			                            { "CPortal_Player", "DT_Portal_Player" },
			                            { "CPropWeightedCube", "DT_PropWeightedCube" } };

			for( std::uint32_t index = 0; index < 3; ++index ) {
				tables.put( index, 16 );
				tables.put_string( classes[ index ][ 0 ] );
				tables.put_string( classes[ index ][ 1 ] );
			}

			add_frame( bytes, 6, 0 );
			add_int( bytes, static_cast< std::int32_t >( tables.m_bytes.size( ) ) );
			bytes.insert( bytes.end( ), tables.m_bytes.begin( ), tables.m_bytes.end( ) );
		}

		// the cube class's baseline: 5 cell bits, every cell 512 (the world's middle).
		bit_writer_t cube_baseline( ) {
			bit_writer_t baseline;
			baseline.put( 1, 1 );

			for( std::uint32_t field = 0; field < 4; ++field ) {
				baseline.put( 1, 1 );
				const bool bits = field == 0;
				baseline.put( bits ? 5u : 512u, bits ? 5 : 10 );
			}

			baseline.put( 0, 2 );
			baseline.put( 127, 7 );
			baseline.put( 127, 7 );

			return baseline;
		}

		// the string tables' frame, with the baseline unless a packet brings it later.
		void add_carry_strings( std::vector< std::uint8_t >& bytes, const bit_writer_t& baseline,
		                        bool baseline_in_packet ) {
			bit_writer_t strings;
			strings.put( 2, 8 );
			strings.put_string( "downloadables" );
			strings.put( 0, 16 );
			strings.put( 0, 1 );
			strings.put_string( "instancebaseline" );
			strings.put( baseline_in_packet ? 0u : 1u, 16 );

			if( !baseline_in_packet ) {
				strings.put_string( "2" );
				strings.put( 1, 1 );
				strings.put( static_cast< std::uint32_t >( baseline.m_bytes.size( ) ), 16 );

				for( const std::uint8_t byte : baseline.m_bytes )
					strings.put( byte, 8 );
			}

			strings.put( 0, 1 );
			add_frame( bytes, 9, 0 );
			add_int( bytes, static_cast< std::int32_t >( strings.m_bytes.size( ) ) );
			bytes.insert( bytes.end( ), strings.m_bytes.begin( ), strings.m_bytes.end( ) );
		}

		// a packet's update of the table. no dictionary; entry 0 keyed "21" with no data, then entry 1 keyed by
		// the first letter of entry 0's key ("2") with the cube class's baseline.
		void add_baseline_update( std::vector< std::uint8_t >& bytes, const bit_writer_t& baseline ) {
			bit_writer_t entries;
			entries.put( 0, 1 );
			entries.put( 1, 1 );
			entries.put( 1, 1 );
			entries.put( 0, 1 );
			entries.put_string( "21" );
			entries.put( 0, 1 );
			entries.put( 1, 1 );
			entries.put( 1, 1 );
			entries.put( 1, 1 );
			entries.put( 0, 5 );
			entries.put( 1, 5 );
			entries.put_string( "" );
			entries.put( 1, 1 );
			entries.put( static_cast< std::uint32_t >( baseline.m_bytes.size( ) ), 14 );

			for( const std::uint8_t byte : baseline.m_bytes )
				entries.put( byte, 8 );

			bit_writer_t update;
			update.put( 13, 6 );
			update.put( 1, 5 );
			update.put( 1, 1 );
			update.put( 2, 16 );
			update.put( static_cast< std::uint32_t >( entries.m_bits ), 20 );
			update.append( entries );
			add_message_frame( bytes, 2, 50, { }, update );
		}

		// the recording player (entity 2) carries a cube (entity 5) and drops it. baseline_in_packet leaves the
		// baseline table empty at the start, as for a dropper's cube; a packet's table update adds it.
		void add_carry_start( std::vector< std::uint8_t >& bytes, std::uint32_t slot = 1,
		                      bool baseline_in_packet = false ) {
			add_carry_info( bytes, slot );

			if( baseline_in_packet )
				add_empty_tables( bytes );

			// the classes, then the cube's baseline now or in a packet.
			add_carry_classes( bytes );
			const bit_writer_t baseline = cube_baseline( );
			add_carry_strings( bytes, baseline, baseline_in_packet );

			if( baseline_in_packet )
				add_baseline_update( bytes, baseline );
		}

		struct carry_packet_t {
			std::uint32_t m_server_tick;
			std::int64_t  m_attached;  // the recording player's; -1 unchanged
			bool          m_enters;    // the cube enters, with only its offset
			std::int32_t  m_cell_x;    // -1 unchanged
			vector_t      m_offset;    // in its cell; x below 0 unchanged
			float         m_yaw;
			std::int32_t  m_awake;  // -1 unchanged
		};

		// a changed field's index, after the last one written.
		void add_carry_field( bit_writer_t& out, std::int32_t& last, std::int32_t index ) {
			if( index == last + 1 )
				out.put( 1, 1 );
			else {
				out.put( 0, 1 );
				out.put( 1, 1 );
				out.put( static_cast< std::uint32_t >( index - last - 1 ), 3 );
			}

			last = index;
		}

		// the end of an entity's fields.
		void end_carry_fields( bit_writer_t& out ) {
			out.put( 0, 2 );
			out.put( 127, 7 );
			out.put( 127, 7 );
		}

		// the player (entity 2), with what they hold.
		void add_holding_player( bit_writer_t& entities, std::int32_t entity, const carry_packet_t& packet ) {
			entities.put( static_cast< std::uint32_t >( 2 - entity - 1 ), 6 );
			entities.put( 0, 1 );
			entities.put( packet.m_enters ? 1u : 0u, 1 );

			if( packet.m_enters ) {
				entities.put( 1, 2 );
				entities.put( 0, 10 );
			}

			entities.put( 1, 1 );  // the new way of numbering fields
			std::int32_t last{ -1 };
			add_carry_field( entities, last, 0 );
			entities.put( static_cast< std::uint32_t >( packet.m_attached >= 0 ? packet.m_attached : 0x1fffff ), 21 );
			end_carry_fields( entities );
		}

		// the cube (entity 5): its cell, place and turn, and whether it is awake.
		void add_moved_cube( bit_writer_t& entities, std::int32_t entity, const carry_packet_t& packet ) {
			entities.put( static_cast< std::uint32_t >( 5 - entity - 1 ), 6 );
			entities.put( 0, 1 );
			entities.put( packet.m_enters ? 1u : 0u, 1 );

			if( packet.m_enters ) {
				entities.put( 2, 2 );
				entities.put( 0, 10 );
			}

			entities.put( 1, 1 );
			std::int32_t last{ -1 };
			if( packet.m_cell_x >= 0 ) {
				add_carry_field( entities, last, 1 );
				entities.put( static_cast< std::uint32_t >( packet.m_cell_x ), 10 );
			}

			if( packet.m_offset.m_x >= 0.0f ) {
				add_carry_field( entities, last, 4 );

				for( const float part : { packet.m_offset.m_x, packet.m_offset.m_y, packet.m_offset.m_z } ) {
					entities.put( static_cast< std::uint32_t >( part ), 5 );
					entities.put( static_cast< std::uint32_t >( ( part - std::floor( part ) ) * 32.0f ), 5 );
				}

				add_carry_field( entities, last, 5 );
				entities.put_float( 0.0f );
				entities.put_float( packet.m_yaw );
				entities.put_float( 0.0f );
			}

			if( packet.m_awake >= 0 ) {
				add_carry_field( entities, last, 6 );
				entities.put( static_cast< std::uint32_t >( packet.m_awake ), 1 );
			}

			end_carry_fields( entities );
		}

		// a packet with the player's and the cube's changes.
		void add_carry_packet( std::vector< std::uint8_t >& bytes, const carry_packet_t& packet ) {
			bit_writer_t  entities;
			std::uint32_t updated{ };
			std::int32_t  entity{ -1 };

			// the player enters with the cube, holding nothing.
			if( packet.m_attached >= 0 || packet.m_enters ) {
				++updated;
				add_holding_player( entities, entity, packet );
				entity = 2;
			}

			if( packet.m_enters || packet.m_cell_x >= 0 || packet.m_offset.m_x >= 0.0f || packet.m_awake >= 0 ) {
				++updated;
				add_moved_cube( entities, entity, packet );
			}

			// the server's tick and the entities.
			bit_writer_t body;
			body.put( 4, 6 );
			body.put( packet.m_server_tick, 32 );
			body.put( 0, 32 );
			body.put( 26, 6 );
			body.put( 0, 11 );
			body.put( 0, 2 );
			body.put( updated, 11 );
			body.put( static_cast< std::uint32_t >( entities.m_bits ), 20 );
			body.put( 0, 1 );
			body.append( entities );
			add_message_frame( bytes, 2, static_cast< std::int32_t >( packet.m_server_tick ) - 1000, { }, body );
		}

		// the cube's handle, and nothing held.
		constexpr std::int64_t carried_cube{ 7 << 11 | 5 };
		constexpr std::int64_t carried_none{ 0x1fffff };

		// is the carried thing's path there at this tick, place and yaw?
		bool path_has( const std::vector< demos::carried_t >& carried, std::size_t index, std::int32_t tick, float x,
		               float y, float z, float yaw ) {
			const std::vector< demos::demo_moment_t >& path = carried[ index ].m_path;
			return std::any_of( path.begin( ), path.end( ), [ & ]( const demos::demo_moment_t& point ) {
				return point.m_tick == tick && point.m_position.m_x == x && point.m_position.m_y == y &&
				       point.m_position.m_z == z && point.m_angles.m_y == yaw;
			} );
		}

		// the cube enters, is carried, dropped, sleeps and is held again to the demo's end.
		std::vector< std::uint8_t > carried_demo( ) {
			std::vector< std::uint8_t > demo = demo_bytes( "mp_coop_laser_2", 200 );
			add_carry_start( demo );
			constexpr std::int64_t cube = carried_cube;
			constexpr std::int64_t none = carried_none;
			add_carry_packet( demo, { 1100, -1, true, -1, { 1.0f, 2.0f, 3.0f }, 90.0f, -1 } );
			add_carry_packet( demo, { 1110, cube, false, -1, { -1.0f, 0.0f, 0.0f }, 0.0f, -1 } );
			add_carry_packet( demo, { 1113, -1, false, 513, { 4.5f, 2.0f, 3.0f }, 95.0f, -1 } );
			add_carry_packet( demo, { 1116, -1, false, -1, { 8.0f, 2.0f, 3.0f }, 100.0f, -1 } );
			add_carry_packet( demo, { 1119, none, false, -1, { 8.0f, 2.0f, 1.0f }, 100.0f, -1 } );
			add_carry_packet( demo, { 1122, -1, false, -1, { 8.0f, 2.0f, 0.0f }, 100.0f, 0 } );
			add_carry_packet( demo, { 1125, -1, false, -1, { 9.0f, 2.0f, 0.0f }, 100.0f, -1 } );
			add_carry_packet( demo, { 1130, cube, false, -1, { -1.0f, 0.0f, 0.0f }, 0.0f, -1 } );
			add_carry_packet( demo, { 1140, -1, false, -1, { 12.0f, 2.0f, 9.0f }, 100.0f, -1 } );
			add_frame( demo, 7, 200 );

			return demo;
		}

		// the recording player's two carries, and every place of the cube.
		bool carries_read( ) {
			const std::vector< std::uint8_t > demo = carried_demo( );

			std::vector< demos::carried_t >      carried;
			std::vector< demos::object_place_t > objects;
			const bool read = demos::read_carried( demo.data( ), demo.size( ), carried, nullptr, &objects ) &&
			                  carried.size( ) == 2;

			// every place of it, and whose hands it was in when.
			std::string went;

			for( const demos::object_place_t& one : objects )
				went += std::to_string( one.m_place.m_tick ) + "mhdg"[ static_cast< std::size_t >( one.m_event ) ] +
				        ' ';

			// the first carry ends at rest, the second at the demo's end.
			const bool first = read && carried[ 0 ].m_entity == 5 &&
			                   std::strcmp( carried[ 0 ].m_class, "CPropWeightedCube" ) == 0 &&
			                   carried[ 0 ].m_picked == 1110 && carried[ 0 ].m_held == 1116 &&
			                   carried[ 0 ].m_dropped == 1119 && carried[ 0 ].m_rest == 1122 &&
			                   carried[ 0 ].m_path.size( ) == 5 &&
			                   path_has( carried, 0, 1110, 1.0f, 2.0f, 3.0f, 90.0f ) &&
			                   path_has( carried, 0, 1113, 36.5f, 2.0f, 3.0f, 95.0f ) &&
			                   path_has( carried, 0, 1116, 40.0f, 2.0f, 3.0f, 100.0f ) &&
			                   path_has( carried, 0, 1122, 40.0f, 2.0f, 0.0f, 100.0f );
			const bool second = read && carried[ 1 ].m_picked == 1130 && carried[ 1 ].m_dropped == -1 &&
			                    carried[ 1 ].m_rest == 1140 && path_has( carried, 1, 1140, 44.0f, 2.0f, 9.0f, 100.0f );
			const bool cells = demos::cell_coordinate( 455, 5, 31.8125f ) == -1792.1875f &&
			                   demos::cell_coordinate( 512, 5, 0.0f ) == 0.0f;
			const bool every = went == "1100m 1110h 1113m 1116m 1119d 1119m 1122m 1125m 1130h 1140m " &&
			                   objects[ 2 ].m_place.m_position.m_x == 36.5f;

			if( !every )
				std::printf( "    partner carried: objects %s\n", went.c_str( ) );

			if( !( first && second && cells ) )
				std::printf( "    partner carried: read %d (%zu) first %d second %d cells %d\n", read, carried.size( ),
				             first, second, cells );

			return first && second && cells && every;
		}

		// what the other player carried is only reported as taken.
		bool others_carry_read( ) {
			constexpr std::int64_t cube = carried_cube;
			constexpr std::int64_t none = carried_none;

			// the same carried by the other player (the recording one is player 1 now).
			std::vector< std::uint8_t > other = demo_bytes( "mp_coop_laser_2", 200 );
			add_carry_start( other, 0 );
			add_carry_packet( other, { 1100, -1, true, -1, { 1.0f, 2.0f, 3.0f }, 90.0f, -1 } );
			add_carry_packet( other, { 1110, cube, false, -1, { -1.0f, 0.0f, 0.0f }, 0.0f, -1 } );
			add_carry_packet( other, { 1119, none, false, -1, { 8.0f, 2.0f, 1.0f }, 100.0f, -1 } );
			add_carry_packet( other, { 1130, cube, false, -1, { -1.0f, 0.0f, 0.0f }, 0.0f, -1 } );
			add_frame( other, 7, 200 );
			std::vector< demos::carried_t > carried;
			std::vector< demos::taken_t >   taken;
			const bool others = demos::read_carried( other.data( ), other.size( ), carried, &taken ) &&
			                    carried.empty( ) && taken.size( ) == 2 && taken[ 0 ].m_entity == 5 &&
			                    taken[ 0 ].m_tick == 1110 &&
			                    std::strcmp( taken[ 0 ].m_class, "CPropWeightedCube" ) == 0 &&
			                    !taken[ 0 ].m_name[ 0 ] && taken[ 1 ].m_tick == 1130;

			if( !others )
				std::printf( "    partner carried: others %d\n", others );

			return others;
		}

		// a baseline that comes late, and a cube coming back into view.
		bool later_cubes_read( ) {
			constexpr std::int64_t          cube = carried_cube;
			std::vector< demos::carried_t > carried;

			// the cube's class baseline comes in a packet's update of the table, as a
			// dropper's cube's does: its places are read all the same.
			std::vector< std::uint8_t > later = demo_bytes( "mp_coop_laser_2", 200 );
			add_carry_start( later, 1, true );
			add_carry_packet( later, { 1100, -1, true, -1, { 1.0f, 2.0f, 3.0f }, 90.0f, -1 } );
			add_carry_packet( later, { 1110, cube, false, -1, { -1.0f, 0.0f, 0.0f }, 0.0f, -1 } );
			add_carry_packet( later, { 1116, -1, false, -1, { 8.0f, 2.0f, 3.0f }, 100.0f, -1 } );
			add_frame( later, 7, 200 );
			const bool updated = demos::read_carried( later.data( ), later.size( ), carried ) && carried.size( ) == 1 &&
			                     path_has( carried, 0, 1110, 1.0f, 2.0f, 3.0f, 90.0f ) &&
			                     path_has( carried, 0, 1116, 8.0f, 2.0f, 3.0f, 100.0f );

			// a moved cube comes back into view with no props of its
			// own: it is where it was, not in its class baseline's cell.
			std::vector< std::uint8_t > back = demo_bytes( "mp_coop_laser_2", 200 );
			add_carry_start( back );
			add_carry_packet( back, { 1100, -1, true, 513, { 4.5f, 2.0f, 3.0f }, 90.0f, -1 } );
			add_carry_packet( back, { 1110, -1, true, -1, { -1.0f, 0.0f, 0.0f }, 0.0f, -1 } );
			add_carry_packet( back, { 1120, cube, false, -1, { -1.0f, 0.0f, 0.0f }, 0.0f, -1 } );
			add_frame( back, 7, 200 );
			const bool returned = demos::read_carried( back.data( ), back.size( ), carried ) && carried.size( ) == 1 &&
			                      path_has( carried, 0, 1120, 36.5f, 2.0f, 3.0f, 90.0f );

			// a single player demo has no partner.
			std::vector< std::uint8_t > single = demo_bytes( "sp_a1_intro1", 10 );
			add_frame( single, 7, 10 );
			const bool alone = !demos::read_carried( single.data( ), single.size( ), carried ) && carried.empty( );

			if( !( updated && returned && alone ) )
				std::printf( "    partner carried: updated %d returned %d alone %d\n", updated, returned, alone );

			return updated && returned && alone;
		}

		// the cube enters at (1, 2, 3), cells only from the baseline; the player carries it 39 units along x,
		// lets go, it falls 3 units and sleeps; then they hold it again to the demo's end.
		bool test_partner_carried( ) {
			return carries_read( ) && others_carry_read( ) && later_cubes_read( );
		}

		bool test_names( ) {
			// 1700000000 is 2023-11-14 22:13:20 UTC.
			// no '.' but the extension's: playdemo would take ".41" as one.
			return demos::file_name( "sp_a1_intro2", 1700000000, 565 ) == "sp_a1_intro2_20231114-221320_9-41.dem" &&
			       demos::file_name( "sp_a1_intro2", 1700000000, -1 ) == "sp_a1_intro2_20231114-221320_reset.dem" &&
			       demos::file_name( "mp_coop_doors", 0, 5708 ) == "mp_coop_doors_19700101-000000_1-35-13.dem" &&
			       demos::file_name( "sp_a1_intro1", 951782400, 0 ) == "sp_a1_intro1_20000229-000000_0-00.dem" &&
			       demos::reset_demo( demos::file_name( "sp_a1_intro2", 1700000000, -1 ).c_str( ) ) &&
			       !demos::reset_demo( demos::file_name( "sp_a1_intro2", 1700000000, 565 ).c_str( ) );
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
			return prune == std::vector< std::string >{ "b.dem" } && demos::to_prune( index, 5, 0 ).empty( ) &&
			       demos::to_prune( index, 5, 10 ).empty( );
		}

		// the engine's recorder: one file per level, "<name>.dem", "<name>_2.dem" and on. a level's sign-on
		// closes the file and the next full update opens another; each lands in a fake game folder as it closes.
		class FakeRecorder final : public demos::DemoRecorder {
		public:
			explicit FakeRecorder( fs::path folder ) : m_folder( std::move( folder ) ) {
			}

			bool start( const char* name ) override {
				m_name = name;
				m_names.push_back( name );
				m_file      = 1;
				m_recording = true;
				m_open      = true;  // the full update it asks for comes in a few ticks
				++m_starts;

				return true;
			}

			void stop( ) override {
				++m_stops;

				if( m_open )
					close( false );

				m_recording = false;
			}

			void set_closed_listener( closed_fn_t closed, void* context ) override {
				m_closed  = closed;
				m_context = context;
			}

			// SIGNONSTATE_NEW of the next level: the open file closes.
			void sign_on_new( ) {
				if( !m_open )
					return;

				close( true );
				++m_file;
				++m_continued;
			}

			// SIGNONSTATE_FULL: a recording going on opens its next file.
			void full_update( ) {
				m_open = m_recording;
			}

			// the engine stops the recording itself: a disconnect, `stop`.
			void engine_stop( ) {
				if( m_open )
					close( false );

				m_recording = false;
			}

			fs::path                   m_folder;
			std::string                m_name;
			std::vector< std::string > m_names;  // every recording's name, in order
			int                        m_starts{ };
			int                        m_stops{ };
			int                        m_continued{ };  // files closed with the recording going on
			bool                       m_recording{ };

		private:
			void close( bool continues ) {
				m_open                 = false;
				const std::string file = m_name + ( m_file > 1 ? "_" + std::to_string( m_file ) : "" ) + ".dem";
				const std::string path = ( m_folder / file ).u8string( );
				const std::vector< std::uint8_t > bytes = demo_bytes( "sp_a1_intro2", 565 );
				write_file( path, std::string( bytes.begin( ), bytes.end( ) ) );

				if( m_closed )
					m_closed( m_context, path.c_str( ), continues );
			}

			int         m_file{ };
			bool        m_open{ };
			closed_fn_t m_closed{ };
			void*       m_context{ };
		};

		std::int64_t g_clock{ 1700000000 };

		// the demos part over a fake recorder, a store and its own folder.
		struct recording_rig_t {
			explicit recording_rig_t( const char* name ) : m_folder( name ) {
				std::error_code error;
				fs::create_directories( m_root / "game", error );
			}

			// the store's writes land; then the next prune sees them.
			void reopen_store( ) {
				m_store.close( );
				m_store.open( m_user.c_str( ) );
			}

			TempFolder        m_folder;
			const fs::path    m_root{ fs::u8path( m_folder.path( ) ) };
			const std::string m_user{ m_root.u8string( ) };
			Events            m_events;
			Store             m_store;
			FakeRecorder      m_recorder{ m_root / "game" };
			demos::Demos      m_demos;
		};

		// a finished attempt: recorded, stopped at the finish, moved to its final name, a PB, and what Watch demo
		// plays; the level's end records nothing more and keeps it for Watch demo from the menu.
		bool records_finish( recording_rig_t& rig ) {
			const fs::path& root     = rig.m_root;
			Events&         events   = rig.m_events;
			FakeRecorder&   recorder = rig.m_recorder;
			demos::Demos&   demos    = rig.m_demos;
			game_state_t    state{ };
			state.m_interval_per_tick = default_interval_per_tick;

			// play the map to its finish.
			events.dispatch( frame_event_t{ 1, 0.0f, &state } );
			events.dispatch( level_start_event_t{ "sp_a1_intro2", 100 } );
			const bool started = demos.recording( ) && recorder.m_starts == 1 && demos.finished_demo( ).empty( );
			events.dispatch( cm_timer_stop_event_t{ 665, 565, true } );
			const fs::path first = root / "demos" / "sp_a1_intro2_20231114-221320_9-41.dem";
			demos.flush( );
			const std::string watched = demos.finished_demo( );
			const bool at_stop = !demos.recording( ) && recorder.m_stops == 1 && fs::u8path( watched ) == first &&
			                     fs::exists( first );

			// the file has the finish's time.
			demos::demo_header_t header{ };
			bool                 ok = started && at_stop && !fs::exists( root / "game" / "p2sr_sp_a1_intro2_1.dem" ) &&
			          demos::read_header( first.u8string( ), header ) && header.m_ticks == 565;

			// the level's end changes nothing.
			events.dispatch( level_end_event_t{ "sp_a1_intro2", 700 } );
			demos.flush( );
			ok = ok && recorder.m_stops == 1 && fs::exists( first ) && demos.finished_demo( ) == watched;

			if( !ok )
				std::printf( "  finish=%d\n", ok );

			return ok;
		}

		// with two non-PB demos kept, three resets drop the oldest and never the PB.
		bool prunes_resets( recording_rig_t& rig ) {
			const fs::path& root   = rig.m_root;
			Events&         events = rig.m_events;
			const fs::path  first  = root / "demos" / "sp_a1_intro2_20231114-221320_9-41.dem";

			// three resets, a second apart.
			for( int attempt = 0; attempt < 3; ++attempt ) {
				++g_clock;
				events.dispatch( level_start_event_t{ "sp_a1_intro2", 100 } );
				events.dispatch( restart_event_t{ "sp_a1_intro2", 150 } );
				rig.m_demos.flush( );
				rig.reopen_store( );
			}

			// the files that stayed.
			const bool pruned = fs::exists( first ) &&
			                    !fs::exists( root / "demos" / "sp_a1_intro2_20231114-221321_reset.dem" ) &&
			                    fs::exists( root / "demos" / "sp_a1_intro2_20231114-221322_reset.dem" ) &&
			                    fs::exists( root / "demos" / "sp_a1_intro2_20231114-221323_reset.dem" );

			// and their entries in the index.
			demo_t            index[ 8 ]{ };
			const std::size_t count   = rig.m_store.demos( "sp_a1_intro2", index, 8 );
			bool              pb_kept = false;

			for( std::size_t entry = 0; entry < count; ++entry )
				pb_kept = pb_kept || ( index[ entry ].m_pb && index[ entry ].m_ticks == 565 );

			const bool indexed = count == 3 && pb_kept;

			if( !( pruned && indexed ) )
				std::printf( "  pruned=%d indexed=%d (count %zu)\n", pruned, indexed, count );

			return pruned && indexed;
		}

		// nothing records beside another tool's recording, or when switched off.
		bool stays_off( recording_rig_t& rig ) {
			Events&       events   = rig.m_events;
			FakeRecorder& recorder = rig.m_recorder;
			demos::Demos& demos    = rig.m_demos;
			game_state_t  state{ };
			state.m_interval_per_tick = default_interval_per_tick;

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

			if( !( coexist && disabled ) )
				std::printf( "  coexist=%d disabled=%d\n", coexist, disabled );

			return coexist && disabled;
		}

		// attempts are recorded, named, indexed and pruned as they end.
		bool test_recording( ) {
			recording_rig_t rig{ "demos" };

			if( !rig.m_store.open( rig.m_user.c_str( ) ) ||
			    !rig.m_demos.install( { &rig.m_events, &rig.m_store, &rig.m_recorder, rig.m_user + "/demos", 2,
			                            []( ) { return g_clock; } } ) )
				return false;

			const bool passed = records_finish( rig ) && prunes_resets( rig ) && stays_off( rig );
			rig.m_demos.remove( );
			rig.m_store.close( );

			return passed;
		}

		std::int64_t g_finish_clock{ };

		// Watch demo plays the file filed at this attempt's finish, never an older one's, and nothing once a
		// restart or new map began another; a reset stopping the game's timer files nothing early.
		bool test_finished_demo( ) {
			const TempFolder folder{ "demos_finished" };
			const fs::path   root = fs::u8path( folder.path( ) );
			std::error_code  error;
			fs::create_directories( root / "game", error );
			const std::string user = root.u8string( );

			Events       events;
			FakeRecorder recorder( root / "game" );
			demos::Demos demos;
			g_finish_clock = 1700000000;
			bool ok =
			    demos.install( { &events, nullptr, &recorder, user + "/demos", 0, []( ) { return g_finish_clock; } } );

			// a reset: the game's timer stops unfinished, the demo keeps recording.
			events.dispatch( level_start_event_t{ "sp_a1_intro2", 100 } );
			events.dispatch( cm_timer_stop_event_t{ 300, 200, false } );
			ok = ok && demos.recording( ) && recorder.m_stops == 0 && demos.finished_demo( ).empty( );
			events.dispatch( restart_event_t{ "sp_a1_intro2", 310 } );

			// the next attempt starts while the worker may still be moving the reset's file: it records under its
			// own name, so neither is lost, and finishes under its own start time.
			++g_finish_clock;
			events.dispatch( level_start_event_t{ "sp_a1_intro2", 100 } );
			events.dispatch( cm_timer_stop_event_t{ 665, 565, true } );
			demos.flush( );
			const fs::path finished = root / "demos" / "sp_a1_intro2_20231114-221321_9-41.dem";
			const bool     names    = recorder.m_names.size( ) == 2 && recorder.m_names[ 0 ] != recorder.m_names[ 1 ];
			ok                      = ok && names && !demos.recording( ) && recorder.m_stops == 2 &&
			     fs::u8path( demos.finished_demo( ) ) == finished && fs::exists( finished ) &&
			     fs::exists( root / "demos" / "sp_a1_intro2_20231114-221320_reset.dem" );

			// Restart on the panel: a new attempt, nothing to watch until it finishes.
			events.dispatch( restart_event_t{ "sp_a1_intro2", 700 } );
			ok = ok && demos.finished_demo( ).empty( ) && recorder.m_stops == 2;
			++g_finish_clock;
			events.dispatch( level_start_event_t{ "sp_a1_intro2", 100 } );
			ok = ok && demos.recording( ) && demos.finished_demo( ).empty( );

			demos.remove( );

			if( !ok )
				std::printf( "  stops=%d starts=%d finished=%s\n", recorder.m_stops, recorder.m_starts,
				             demos.finished_demo( ).c_str( ) );

			return ok;
		}

		// a run's folder and its demos' names.
		bool test_run_names( ) {
			return demos::run_folder( "fullgame:sp", 1700000000, 565 ) == "fullgame/sp/20231114-221320_9-41" &&
			       demos::run_folder( "sp_ch2", 1700000000, -1 ) == "fullgame/sp_ch2/20231114-221320_reset" &&
			       demos::run_folder( "fullgame:../x y", 1700000000, -1 ) == "fullgame/___x_y/20231114-221320_reset" &&
			       demos::run_folder( nullptr, 1700000000, -1 ) == "fullgame/unknown/20231114-221320_reset" &&
			       demos::run_demo_name( 1, "sp_a1_intro1" ) == "01_sp_a1_intro1.dem" &&
			       demos::run_demo_name( 12, "sp_a2_intro" ) == "12_sp_a2_intro.dem";
		}

		// a run's folder is one attempt, pruned whole and never when
		// it holds a PB; loose demos count as before.
		bool test_run_prune( ) {
			demo_t      index[ 8 ]{ };
			const char* files[]{ "fullgame/sp/c_reset/02_b.dem",
			                     "fullgame/sp/c_reset/01_a.dem",
			                     "z.dem",
			                     "fullgame/sp/b_reset/02_b.dem",
			                     "fullgame/sp/a_9-41/02_b.dem",
			                     "fullgame/sp/b_reset/01_a.dem",
			                     "fullgame/sp/a_9-41/01_a.dem",
			                     "y.dem" };  // newest first

			for( int entry = 0; entry < 8; ++entry )
				copy_text( index[ entry ].m_file, files[ entry ] );

			index[ 6 ].m_pb = true;  // one PB demo keeps its whole folder

			// keep two: the newest folder and z stay; b's folder goes whole, y goes.
			const std::vector< std::string > prune    = demos::to_prune( index, 8, 2 );
			const std::vector< std::string > expected = { "fullgame/sp/b_reset/02_b.dem",
			                                              "fullgame/sp/b_reset/01_a.dem", "y.dem" };

			// keep one: z goes too.
			const std::vector< std::string > tighter = demos::to_prune( index, 8, 1 );

			const bool ok = prune == expected && tighter.size( ) == 4 && tighter[ 0 ] == "z.dem" &&
			                demos::to_prune( index, 8, 0 ).empty( );
			if( !ok ) {
				for( const std::string& file : prune )
					std::printf( "  pruned %s\n", file.c_str( ) );
			}

			return ok;
		}

		std::int64_t g_run_clock{ };

		// one level: its full update (a recording going on opens its file
		// for it), it starts, plays and ends, and the next level's sign-on
		// closes the file.
		void play_level( Events& events, FakeRecorder& recorder, const char* map, std::int32_t tick ) {
			++g_run_clock;
			recorder.full_update( );
			events.dispatch( level_start_event_t{ map, tick } );
			events.dispatch( level_end_event_t{ map, tick + 500 } );
			recorder.sign_on_new( );
		}

		// the run's folder holds exactly these demos, in this order.
		bool run_holds( const fs::path& folder, const std::vector< std::string >& names ) {
			std::vector< std::string > found;
			std::error_code            error;

			for( const auto& entry : fs::directory_iterator( folder, error ) )
				found.push_back( entry.path( ).filename( ).u8string( ) );

			std::sort( found.begin( ), found.end( ) );

			if( found != names ) {
				std::printf( "  %s holds %zu demos:", folder.u8string( ).c_str( ), found.size( ) );

				for( const std::string& name : found )
					std::printf( " %s", name.c_str( ) );

				std::printf( "\n" );
			}

			return found == names;
		}

		// the finished run: one recording through three maps, stopped at the finish, in one folder.
		bool records_finished_run( recording_rig_t& rig, const fs::path& finished ) {
			const fs::path& root     = rig.m_root;
			Events&         events   = rig.m_events;
			FakeRecorder&   recorder = rig.m_recorder;
			demos::Demos&   demos    = rig.m_demos;

			// started on the first map.
			events.dispatch( level_start_event_t{ "sp_a1_intro1", 100 } );
			events.dispatch( timer_start_event_t{ timer_kind_t::fullgame, "sp_a1_intro1", "fullgame:sp", 160 } );
			const bool in_run = demos.recording( ) && demos.in_run( );

			// through the second.
			events.dispatch( level_end_event_t{ "sp_a1_intro1", 600 } );
			recorder.sign_on_new( );
			play_level( events, recorder, "sp_a1_intro2", 700 );
			const bool rolled = demos.recording( ) && recorder.m_recording && recorder.m_starts == 1 &&
			                    recorder.m_stops == 0 && recorder.m_continued == 2;

			// finished in the third.
			++g_run_clock;
			recorder.full_update( );
			events.dispatch( level_start_event_t{ "sp_a1_intro3", 1300 } );
			events.dispatch( timer_finish_event_t{ timer_kind_t::fullgame, 1565, 1.0f / 60.0f, 1565.0 / 60.0 } );
			const bool stopped = !demos.recording( ) && !demos.in_run( ) && recorder.m_starts == 1 &&
			                     recorder.m_stops == 1 && recorder.m_continued == 2;
			events.dispatch( level_end_event_t{ "sp_a1_intro3", 1800 } );
			demos.flush( );

			// the folder is named by the finish's time.
			const bool ok = in_run && rolled && stopped && recorder.m_stops == 1 &&
			                run_holds( finished,
			                           { "01_sp_a1_intro1.dem", "02_sp_a1_intro2.dem", "03_sp_a1_intro3.dem" } ) &&
			                !fs::exists( root / "demos" / "fullgame" / "sp" / "20231114-221320_reset" );

			if( !ok )
				std::printf( "  finished run=%d\n", ok );

			return ok;
		}

		// with one attempt kept beside the PB, the older of two reset folders goes whole.
		bool prunes_reset_runs( recording_rig_t& rig, const fs::path& finished ) {
			const fs::path& root     = rig.m_root;
			Events&         events   = rig.m_events;
			FakeRecorder&   recorder = rig.m_recorder;

			// two runs reset on their second map.
			for( int attempt = 0; attempt < 2; ++attempt ) {
				++g_run_clock;
				events.dispatch( level_start_event_t{ "sp_a1_intro1", 100 } );
				events.dispatch( timer_start_event_t{ timer_kind_t::fullgame, "sp_a1_intro1", "fullgame:sp", 160 } );
				events.dispatch( level_end_event_t{ "sp_a1_intro1", 600 } );
				recorder.sign_on_new( );
				play_level( events, recorder, "sp_a1_intro2", 700 );
				events.dispatch( timer_reset_event_t{ timer_kind_t::fullgame, 1040 } );
				rig.m_demos.flush( );
				rig.reopen_store( );
			}

			// the folders left, and the index's entries.
			const fs::path older = root / "demos" / "fullgame" / "sp" / "20231114-221323_reset";
			const fs::path newer = root / "demos" / "fullgame" / "sp" / "20231114-221325_reset";
			const bool     reset = !fs::exists( older ) &&
			                   run_holds( newer, { "01_sp_a1_intro1.dem", "02_sp_a1_intro2.dem" } ) &&
			                   fs::exists( finished / "03_sp_a1_intro3.dem" );

			demo_t            index[ 16 ]{ };
			const std::size_t count = rig.m_store.demos( nullptr, index, 16 );
			std::size_t       pbs   = 0;

			for( std::size_t entry = 0; entry < count; ++entry )
				pbs += index[ entry ].m_pb && index[ entry ].m_ticks == 1565 &&
				               std::strncmp( index[ entry ].m_file, "fullgame/sp/20231114-221320_26-08/", 34 ) == 0
				           ? 1
				           : 0;

			const bool indexed = count == 5 && pbs == 3 &&
			                     std::strcmp( index[ 0 ].m_file,
			                                  "fullgame/sp/20231114-221325_reset/02_sp_a1_intro2.dem" ) == 0;

			if( !( reset && indexed ) )
				std::printf( "  reset=%d indexed=%d (count %zu, pbs %zu)\n", reset, indexed, count, pbs );

			return reset && indexed;
		}

		// a run's demos over three maps go into one folder in play order, named by the time (or reset); one
		// recording through its loads, stopped only at the finish. each run is one attempt: the PB kept, the
		// oldest reset pruned whole.
		bool test_run_recording( ) {
			recording_rig_t rig{ "demos_run" };
			g_run_clock = 1700000000;

			if( !rig.m_store.open( rig.m_user.c_str( ) ) ||
			    !rig.m_demos.install( { &rig.m_events, &rig.m_store, &rig.m_recorder, rig.m_user + "/demos", 1,
			                            []( ) { return g_run_clock; } } ) )
				return false;

			const fs::path finished = rig.m_root / "demos" / "fullgame" / "sp" / "20231114-221320_26-08";

			if( !records_finished_run( rig, finished ) )
				return false;

			rig.reopen_store( );
			const bool pruned = prunes_reset_runs( rig, finished );

			// a challenge mode timer's events are no run's.
			Events&       events = rig.m_events;
			demos::Demos& demos  = rig.m_demos;
			events.dispatch( level_start_event_t{ "sp_a1_intro2", 100 } );
			events.dispatch( timer_start_event_t{ timer_kind_t::challenge_mode, "sp_a1_intro2", "cm", 100 } );
			const bool chamber = demos.recording( ) && !demos.in_run( );

			rig.m_demos.remove( );
			rig.m_store.close( );

			if( !chamber )
				std::printf( "  chamber=%d\n", chamber );

			return pruned && chamber;
		}

		// a run's recording goes on through a reload of its level; one the engine stops itself (a disconnect)
		// is filed and the next level records again. a reset ends the chain.
		bool test_run_through_loads( ) {
			const TempFolder folder{ "demos_run_loads" };
			const fs::path   root = fs::u8path( folder.path( ) );
			std::error_code  error;
			fs::create_directories( root / "game", error );
			const std::string user = root.u8string( );

			Events       events;
			FakeRecorder recorder( root / "game" );
			demos::Demos demos;
			g_run_clock = 1700000000;
			bool ok =
			    demos.install( { &events, nullptr, &recorder, user + "/demos", 0, []( ) { return g_run_clock; } } );

			events.dispatch( level_start_event_t{ "sp_a1_intro1", 100 } );
			events.dispatch( timer_start_event_t{ timer_kind_t::fullgame, "sp_a1_intro1", "fullgame:sp", 160 } );

			// a reload: the level ends, the file rolls over, the level restarts.
			events.dispatch( level_end_event_t{ "sp_a1_intro1", 400 } );
			recorder.sign_on_new( );
			recorder.full_update( );
			events.dispatch( restart_event_t{ "sp_a1_intro1", 100 } );
			events.dispatch( level_start_event_t{ "sp_a1_intro1", 100 } );
			ok = ok && demos.recording( ) && recorder.m_starts == 1 && recorder.m_stops == 0 &&
			     recorder.m_continued == 1;

			// a disconnect: the engine stops the recording; the next level records again, in the run.
			recorder.engine_stop( );
			events.dispatch( level_end_event_t{ "sp_a1_intro1", 300 } );
			ok = ok && !demos.recording( ) && demos.in_run( ) && recorder.m_stops == 0;
			events.dispatch( level_start_event_t{ "sp_a1_intro2", 100 } );
			ok = ok && demos.recording( ) && recorder.m_starts == 2;

			// the reset ends the chain.
			events.dispatch( timer_reset_event_t{ timer_kind_t::fullgame, 900 } );
			ok = ok && !demos.in_run( ) && recorder.m_stops == 1;
			demos.flush( );
			const fs::path run = root / "demos" / "fullgame" / "sp" / "20231114-221320_reset";
			ok = ok && run_holds( run, { "01_sp_a1_intro1.dem", "02_sp_a1_intro1.dem", "03_sp_a1_intro2.dem" } );

			demos.remove( );

			if( !ok )
				std::printf( "  starts=%d stops=%d continued=%d\n", recorder.m_starts, recorder.m_stops,
				             recorder.m_continued );

			return ok;
		}

		// a chapter run's folder holds its maps only: the map before, ended before its start, stays a demo of
		// its own. a run in practice mode is no PB.
		bool test_chapter_run( ) {
			const TempFolder folder{ "demos_chapter" };
			const fs::path   root = fs::u8path( folder.path( ) );
			std::error_code  error;
			fs::create_directories( root / "game", error );
			const std::string user = root.u8string( );

			Events       events;
			Store        store;
			FakeRecorder recorder( root / "game" );
			demos::Demos demos;
			g_run_clock = 1700000000;
			bool ok = store.open( user.c_str( ) ) && demos.install( { &events, &store, &recorder, user + "/demos", 0,
			                                                          []( ) { return g_run_clock; } } );

			// the chapter before, then chapter 2 from its first map's load to
			// its last map's end, which the timer sees when the next map loads.
			play_level( events, recorder, "sp_a2_intro", 100 );
			++g_run_clock;
			events.dispatch( level_start_event_t{ "sp_a2_laser_intro", 100 } );
			events.dispatch(
			    timer_start_event_t{ timer_kind_t::fullgame, "sp_a2_laser_intro", "fullgame:sp_ch2", 100 } );
			events.dispatch( mode_changed_event_t{ run_mode_t::practice, run_mode_t::run } );
			events.dispatch( mode_changed_event_t{ run_mode_t::run, run_mode_t::practice } );
			events.dispatch( level_end_event_t{ "sp_a2_laser_intro", 600 } );
			recorder.sign_on_new( );
			play_level( events, recorder, "sp_a2_laser_stairs", 100 );
			events.dispatch( map_loaded_event_t{ "sp_a2_dual_lasers" } );
			events.dispatch( timer_finish_event_t{ timer_kind_t::fullgame, 1000, 1.0f / 60.0f, 1000.0 / 60.0 } );

			// the next map is no part of it.
			play_level( events, recorder, "sp_a2_dual_lasers", 100 );
			demos.flush( );

			const fs::path chapter = root / "demos" / "fullgame" / "sp_ch2" / "20231114-221322_16-66";
			ok = ok && run_holds( chapter, { "01_sp_a2_laser_intro.dem", "02_sp_a2_laser_stairs.dem" } ) &&
			     fs::exists( root / "demos" / "sp_a2_intro_20231114-221321_reset.dem" ) &&
			     fs::exists( root / "demos" / "sp_a2_dual_lasers_20231114-221324_reset.dem" );
			store.close( );
			store.open( user.c_str( ) );

			demo_t            index[ 8 ]{ };
			const std::size_t count = store.demos( "sp_a2_laser_intro", index, 8 );
			const bool        no_pb = count == 1 && !index[ 0 ].m_pb && index[ 0 ].m_ticks == 1000;

			demos.remove( );
			store.close( );

			if( !( ok && no_pb ) )
				std::printf( "  ok=%d no_pb=%d (count %zu)\n", ok, no_pb, count );

			return ok && no_pb;
		}

		// the setting is added on first use, read as set, and rejects nothing it should keep.
		bool test_keep_setting( ) {
			Config             config;
			bool               ok      = demos::keep_setting( config ) == 100;
			const setting_id_t setting = config.find( "demos_keep" );
			ok                         = ok && setting != invalid_setting && config.set_integer( setting, 7 ) &&
			     demos::keep_setting( config ) == 7;

			return ok && config.set_integer( setting, 0 ) && demos::keep_setting( config ) == 0;
		}

		// the engine side of playback: each call is a frame of the demo at a tick.
		struct demo_playback_t {
			Events&       m_events;
			game_state_t  m_state{ };
			std::uint64_t m_frame{ };

			void start( const char* map ) {
				m_state.m_interval_per_tick = default_interval_per_tick;
				m_state.m_demo_playback     = true;
				std::snprintf( m_state.m_map, sizeof( m_state.m_map ), "%s", map );
			}

			void play( std::int32_t tick ) {
				m_state.m_tick = tick;
				m_events.dispatch( frame_event_t{ ++m_frame, 0.016f, &m_state } );
			}
		};

		// indexes file as a sp_a1_intro3 attempt of 40 ticks, and opens the store again.
		bool index_walk_demo( Store& store, const std::string& user_data, const std::string& file ) {
			demo_t indexed{ };
			copy_text( indexed.m_file, file );
			copy_text( indexed.m_map, "sp_a1_intro3" );
			indexed.m_ticks = 40;
			store.record_demo( indexed );
			store.close( );

			return store.open( user_data.c_str( ) );
		}

		// which demos are challenge mode runs, their names in the index and the run's times.
		bool watched_run_kinds( ) {
			const bool names = demos::index_name( "/data/demos/sp_a1_intro3_x.dem", "/data/demos" ) ==
			                       "sp_a1_intro3_x.dem" &&
			                   demos::index_name( "C:\\data\\demos\\fullgame\\any\\01_sp_a1_intro3.dem",
			                                      "C:\\data\\demos" ) == "fullgame/any/01_sp_a1_intro3.dem" &&
			                   demos::index_name( "/data/cache/run.dem", "/data/demos" ).empty( ) &&
			                   demos::index_name( "/data/demosx/run.dem", "/data/demos" ).empty( );

			// a board run outside the folder is one; a fullgame run's demo
			// downloaded from speedrun.com, on a chamber's map, isn't.
			const bool kinds = demos::challenge_mode_demo( "sp_a1_intro3", "sp_a1_intro3_x.dem", false ) &&
			                   demos::challenge_mode_demo( "sp_a1_intro3", "", true ) &&
			                   !demos::challenge_mode_demo( "sp_a1_intro3", "", false ) &&
			                   !demos::challenge_mode_demo( "sp_a1_intro3", "fullgame/any/01_sp_a1_intro3.dem",
			                                                false ) &&
			                   !demos::challenge_mode_demo( "sp_a5_credits", "", true ) &&
			                   !demos::challenge_mode_demo( nullptr, "", true );
			const timer::watched_run_t own   = demos::run_times( 900, 880, false );
			const timer::watched_run_t board = demos::run_times( no_time, 880, false );
			const timer::watched_run_t reset = demos::run_times( 900, 880, true );
			const bool                 times = own.m_offset == 20 && own.m_ticks == 900 && board.m_offset == 0 &&
			                   board.m_ticks == 880 && reset.m_offset == 0 && reset.m_ticks == no_time;

			if( !( names && kinds && times ) )
				std::printf( "  names=%d kinds=%d times=%d\n", names, kinds, times );

			return names && kinds && times;
		}

		// a watched demo replays its splits to the timer, and stores nothing.
		bool watched_run_replays( ) {
			// one of the player's own demos: 30 ticks of walking through the
			// Door and Exit zones, from an attempt indexed at 40 ticks.
			const TempFolder  folder{ "demos_watched" };
			const std::string user_data = folder.path( );
			const std::string demos     = user_data + "/demos";
			const std::string file      = "sp_a1_intro3_20261202-120000_0-66.dem";
			std::error_code   error;
			fs::create_directories( fs::u8path( demos ), error );
			Store store;

			if( !write_file( demos + "/" + file, walking_demo( "sp_a1_intro3" ) ) ||
			    !write_file( demos + "/credits.dem", walking_demo( "sp_a5_credits" ) ) ||
			    !write_walk_set( user_data.c_str( ), "sp_a1_intro3" ) || !store.open( user_data.c_str( ) ) )
				return false;

			if( !index_walk_demo( store, user_data, file ) )
				return false;

			// a timer and the watcher on it.
			Events            events;
			timer::Timer      timer;
			demos::WatchedRun watched;

			if( !timer.install( { &events, &store, nullptr } ) ||
			    !watched.install( { &timer, &store, demos, user_data } ) )
				return false;

			// only a run's demo that exists is watched.
			const bool other = !watched.watch( ( demos + "/credits.dem" ).c_str( ) ) && !timer.watching( ) &&
			                   !watched.watch( ( demos + "/missing.dem" ).c_str( ) );
			const bool armed = watched.watch( ( demos + "/" + file ).c_str( ) ) && timer.watching( ) &&
			                   std::strcmp( timer.map( ), "sp_a1_intro3" ) == 0;
			watched.flush( );

			// playback: without the run's own timer in the demo, its time (40)
			// ends with the last position (29), so the first tick is the run's
			// 11th, as a board run's replay has it.
			demo_playback_t playback{ events };
			playback.start( "sp_a1_intro3" );
			playback.play( 500 );
			const bool started = timer.state( ) == timer::timer_state_t::running && timer.ticks( ) == 11 &&
			                     timer.split_count( ) == 0;
			playback.play( 515 );
			const bool door = timer.split_count( ) == 1 &&
			                  std::strcmp( timer.splits( )[ 0 ].m_split.m_name, "Door" ) == 0 &&
			                  timer.splits( )[ 0 ].m_split.m_ticks == 21;
			playback.play( 540 );
			const bool done = timer.state( ) == timer::timer_state_t::finished && timer.ticks( ) == 40 &&
			                  timer.split_count( ) == 2 &&
			                  std::strcmp( timer.splits( )[ 1 ].m_split.m_name, "Exit" ) == 0 &&
			                  timer.splits( )[ 1 ].m_split.m_ticks == 31;

			// nothing was stored.
			watched.remove( );
			timer.remove( );
			store.close( );
			chamber_stats_t stats{ };

			const bool untouched = store.open( user_data.c_str( ) ) && !store.chamber( "sp_a1_intro3", "cm", stats );

			const bool passed = other && armed && started && door && done && untouched;

			if( !passed )
				std::printf( "  other=%d armed=%d started=%d door=%d done=%d untouched=%d ticks=%d splits=%u\n", other,
				             armed, started, door, done, untouched, timer.ticks( ),
				             static_cast< unsigned >( timer.split_count( ) ) );

			return passed;
		}

		// a watched demo's run: which demos are challenge mode runs, the times from the index and the demo's
		// length, and splits replayed from the file to the timer. nothing is written to the store.
		bool test_watched_run( ) {
			return watched_run_kinds( ) && watched_run_replays( );
		}

		// where the run starts on a demo's ticks, from the run's timer and the server's ticks.
		bool run_start_tick_found( ) {
			// the timer, and the server's ticks beside the demo's.
			const float                                interval = 1.0f / 60.0f;
			const std::vector< demos::runner_state_t > timer{ { 100, 4.0f / 60.0f, false, true },
			                                                  { 102, 6.0f / 60.0f, false, true },
			                                                  { 129, 33.0f / 60.0f, false, true } };
			std::vector< demos::server_tick_t >        ticks;

			for( std::int32_t tick = 0; tick < 30; ++tick )
				ticks.push_back( { tick, tick + 100, 0 } );

			// the server's ticks start after the timer's (a single player demo's
			// first packets open with sounds), or before it; a restart counts
			// from the last start; without a timer or ticks after it, none.
			std::int32_t start{ };
			const bool   before = demos::run_start_tick( timer, ticks, interval, start ) && start == -4;
			const bool   later  = demos::run_start_tick( timer, { { 40, 150, 0 }, { 42, 152, 0 } }, interval, start ) &&
			                   start == -14;
			const bool inside = demos::run_start_tick( timer,
			                                           { { 0, 50, 0 }, { 2, 52, 0 }, { 46, 96, 0 }, { 48, 98, 0 } },
			                                           interval, start ) &&
			                    start == 46;
			const bool restart =
			    demos::run_start_tick( { { 100, 4.0f / 60.0f, false, true }, { 120, 1.0f / 60.0f, false, true } },
			                           ticks, interval, start ) &&
			    start == 19;
			const bool none = !demos::run_start_tick( { { 100, -1.0f, false, true } }, ticks, interval, start ) &&
			                  !demos::run_start_tick( timer, { { 0, 20, 0 } }, interval, start );

			if( !( before && later && inside && restart && none ) )
				std::printf( "    run start: before %d later %d inside %d restart %d none %d\n", before, later, inside,
				             restart, none );

			return before && later && inside && restart && none;
		}

		// the player walks 10 units a tick from x 5 for 30 ticks.
		std::vector< demos::demo_position_t > walked_positions( ) {
			std::vector< demos::demo_position_t > positions;

			for( std::int32_t tick = 0; tick < 30; ++tick )
				positions.push_back( { tick, { static_cast< float >( tick ) * 10.0f + 5.0f, 0.0f, 0.0f } } );

			return positions;
		}

		// positions placed from the run's start find its splits.
		bool run_positions_split( ) {
			// in the Door zone (x 90 to 110) from the demo's tick 9, Exit (190 to 210) from 19; the run starts at -4.
			const std::vector< demos::demo_position_t > positions = walked_positions( );
			std::vector< demos::demo_position_t >       placed    = positions;
			demos::keep_run_from( placed, -4 );
			const bool kept = placed.size( ) == 31 && placed.front( ).m_tick == -4 &&
			                  placed.front( ).m_origin.m_x == 5.0f && placed[ 1 ].m_tick == 0;

			// replay the zones over them.
			const TempFolder        folder{ "demos_run_start" };
			const std::string       root = folder.path( );
			triggers::trigger_set_t set;
			std::string             error;

			if( !write_walk_set( root.c_str( ), "sp_a1_intro3" ) ||
			    !triggers::load_for_map( root.c_str( ), "sp_a1_intro3", set, error ) )
				return false;

			std::vector< triggers::replay_point_t > points;

			for( const demos::demo_position_t& position : placed )
				points.push_back( { position.m_tick, position.m_origin } );

			split_t           splits[ 4 ]{ };
			const std::size_t count = triggers::replay_splits( set, timer::cm_category, points.data( ), points.size( ),
			                                                   splits, 4 );
			const bool        zones = count == 2 && std::strcmp( splits[ 0 ].m_name, "Door" ) == 0 &&
			                   splits[ 0 ].m_ticks == 13 && splits[ 1 ].m_ticks == 23;

			if( !( kept && zones ) )
				std::printf( "    run start: kept %d zones %d (%u: %d %d)\n", kept, zones,
				             static_cast< unsigned >( count ), splits[ 0 ].m_ticks, splits[ 1 ].m_ticks );

			return kept && zones;
		}

		// positions before the run's start are dropped, and a demo without the timer is placed by the run's time.
		bool run_positions_trimmed( ) {
			const std::vector< demos::demo_position_t > positions = walked_positions( );

			// one starting later than its run's start loses what came before.
			std::vector< demos::demo_position_t > trimmed = positions;
			demos::keep_run_from( trimmed, 5 );
			std::vector< demos::demo_position_t > after = positions;
			demos::keep_run_from( after, 40 );
			const bool cut = trimmed.size( ) == 25 && trimmed.front( ).m_tick == 5 && trimmed[ 1 ].m_tick == 6 &&
			                 after.size( ) == 30 && after.front( ).m_tick == 0;

			// a demo without the timer is placed by the run's time: walking_demo
			// ends at 29, so 40 ticks start 11 before its first.
			const TempFolder                      folder{ "demos_run_trim" };
			const std::string                     root = folder.path( );
			const std::string                     file = root + "/walk.dem";
			std::vector< demos::demo_position_t > read;
			const bool                            untimed = write_file( file, walking_demo( "sp_a1_intro3" ) ) &&
			                     demos::read_run_positions_file( file, true, 40, read ) && read.size( ) == 31 &&
			                     read.front( ).m_tick == -11 &&
			                     demos::read_run_positions_file( file, true, no_time, read ) && read.size( ) == 30 &&
			                     read.front( ).m_tick == 0 &&
			                     !demos::read_run_positions_file( root + "/missing.dem", true, 40, read ) &&
			                     read.empty( );

			if( !( cut && untimed ) )
				std::printf( "    run start: cut %d untimed %d\n", cut, untimed );

			return cut && untimed;
		}

		// a single player run's splits count from its timer's start, placed on the demo's ticks by server ticks.
		// the timer started 4 ticks before the first (as Propulsion Intro's #1 run), so a zone reached at demo
		// tick 9 is run tick 13.
		bool test_run_start( ) {
			return run_start_tick_found( ) && run_positions_split( ) && run_positions_trimmed( );
		}

		// the first packet after the sync tick whose tick is above 0;
		// sign-on frames, packets before the sync and tick 0 don't count.
		bool test_first_packet_tick( ) {
			std::vector< std::uint8_t > bytes = demo_bytes( "sp_a1_intro3", 30 );
			add_packet( bytes, 1, 0, { }, 8 );  // sign-on
			add_packet( bytes, 2, 4, { }, 0 );  // before the sync tick
			add_frame( bytes, 3, 0 );           // sync tick
			add_packet( bytes, 2, 0, { }, 0 );
			add_frame( bytes, 4, 1 );  // console command
			add_int( bytes, 4 );
			bytes.insert( bytes.end( ), { 'j', 'u', 'm', 0 } );
			add_packet( bytes, 2, 3, { }, 0 );
			add_packet( bytes, 2, 5, { }, 0 );

			std::int32_t tick{ };
			const bool   found = demos::first_packet_tick( bytes.data( ), bytes.size( ), tick ) && tick == 3;

			std::vector< std::uint8_t > none = demo_bytes( "sp_a1_intro3", 30 );
			add_frame( none, 3, 0 );
			add_packet( none, 2, 0, { }, 0 );
			const bool missing = !demos::first_packet_tick( none.data( ), none.size( ), tick ) && tick == -1 &&
			                     !demos::first_packet_tick( nullptr, 0, tick );

			return found && missing;
		}

		// one frame of the fix: playing (with the tick), or not.
		demos::start_action_t fix_frame( demos::start_fix_t& fix, bool playing, std::int32_t tick,
		                                 bool skipping = false, bool loading = false ) {
			return demos::start_fix_step( fix, { playing, loading, skipping, tick } );
		}

		// the demo loads, plays its first ticks, asks for the skip back at
		// first + 3, and reloads: the fix's way to its parity check.
		bool fix_to_check( demos::start_fix_t& fix, std::int32_t first ) {
			// load.
			using action_t = demos::start_action_t;
			demos::begin_start_fix( fix, first );
			bool ok = fix_frame( fix, false, 0, false, true ) == action_t::none &&
			          fix_frame( fix, false, 0 ) == action_t::none;

			// play up to first + 3, where it asks for the skip.

			for( std::int32_t tick = 0; tick < first + 3; ++tick )
				ok = ok && fix_frame( fix, true, tick ) == action_t::none;

			ok = ok && fix_frame( fix, true, first + 3 ) == action_t::skip &&
			     fix.m_phase == demos::start_phase_t::skipping;

			// the command runs next frame; then the reload.
			ok = ok && fix_frame( fix, true, first + 4 ) == action_t::none &&
			     fix_frame( fix, false, 0 ) == action_t::none &&
			     fix_frame( fix, false, 0, false, true ) == action_t::none &&
			     fix.m_phase == demos::start_phase_t::settling;

			// skipping to tick 1 holds the check.
			return ok && fix_frame( fix, true, 0, true ) == action_t::none &&
			       fix.m_phase == demos::start_phase_t::settling;
		}

		// do frames of a demo paused at tick 1 do nothing for one short of this count?
		bool stays_still( demos::start_fix_t& fix, std::uint32_t from, std::uint32_t to, std::int32_t tick ) {
			bool still = true;

			for( std::uint32_t frame = from; frame < to; ++frame )
				still = still && fix_frame( fix, true, tick ) == demos::start_action_t::none;

			return still;
		}

		// a start on either parity, and what a held tick does.
		bool fix_holds_parity( ) {
			using action_t = demos::start_action_t;
			demos::start_fix_t fix{ };
			const bool         off = fix_frame( fix, true, 5 ) == action_t::none;

			bool held = fix_to_check( fix, 2 ) && fix_frame( fix, true, 2 ) == action_t::hold &&
			            fix.m_phase == demos::start_phase_t::aligning;

			// two ticks a frame keep the parity; the held tick flips it.
			held = held && fix_frame( fix, true, 2 ) == action_t::none && fix_frame( fix, true, 4 ) == action_t::none &&
			       fix_frame( fix, true, 5 ) == action_t::finish && fix.m_phase == demos::start_phase_t::playing &&
			       fix_frame( fix, true, 6 ) == action_t::none;

			const bool aligned = fix_to_check( fix, 2 ) && fix_frame( fix, true, 3 ) == action_t::finish;
			const bool odd     = fix_to_check( fix, 7 ) && fix_frame( fix, true, 1 ) == action_t::hold &&
			                 fix_frame( fix, true, 2 ) == action_t::finish;
			const bool odd_ok = fix_to_check( fix, 7 ) && fix_frame( fix, true, 4 ) == action_t::finish;

			if( !( off && held && aligned && odd && odd_ok ) )
				std::printf( "  off=%d held=%d aligned=%d odd=%d odd_ok=%d\n", off, held, aligned, odd, odd_ok );

			return off && held && aligned && odd && odd_ok;
		}

		// a paused demo, and one that never shows the held tick.
		bool fix_gives_up( ) {
			using action_t = demos::start_action_t;
			demos::start_fix_t fix{ };

			// a demo paused before its third tick still gets its skip back;
			// one paused while held is left as it is.
			demos::begin_start_fix( fix, 1 );
			bool paused = stays_still( fix, 0, demos::start_still_frames, 1 );
			paused      = paused && fix_frame( fix, true, 1 ) == action_t::skip;
			bool still  = fix_to_check( fix, 1 ) && fix_frame( fix, true, 1 ) == action_t::hold;
			still       = still && stays_still( fix, 1, demos::start_still_frames, 1 );
			still       = still && fix_frame( fix, true, 1 ) == action_t::finish;

			// frames that each run an even number of ticks never show
			// the held tick: after start_hold_frames the fix lets go.
			bool even = fix_to_check( fix, 2 ) && fix_frame( fix, true, 20 ) == action_t::hold;

			for( std::uint32_t frame = 1; frame < demos::start_hold_frames; ++frame )
				even = even && fix_frame( fix, true, 20 + static_cast< std::int32_t >( frame ) * 12 ) == action_t::none;

			even = even &&
			       fix_frame( fix, true, 20 + static_cast< std::int32_t >( demos::start_hold_frames ) * 12 ) ==
			           action_t::unaligned &&
			       fix.m_phase == demos::start_phase_t::playing && fix_frame( fix, true, 1000 ) == action_t::none;

			if( !( paused && still && even ) )
				std::printf( "  paused=%d still=%d even=%d\n", paused, still, even );

			return paused && still && even;
		}

		// a start on the first packet's parity holds sv_alternateticks
		// for one tick; one on the other parity is aligned already. even and
		// odd first ticks alike.
		bool test_start_fix_parity( ) {
			return fix_holds_parity( ) && fix_gives_up( );
		}

		// a demo stopped during the fix: held, sv_alternateticks goes
		// back at once and the fix ends after the gap; a demo that never
		// plays ends it after the longer wait; loading frames don't count.
		bool test_start_fix_stop( ) {
			using action_t = demos::start_action_t;
			demos::start_fix_t fix{ };
			bool               held = fix_to_check( fix, 2 ) && fix_frame( fix, true, 2 ) == action_t::hold &&
			            fix_frame( fix, false, 0 ) == action_t::release;

			for( std::uint32_t frame = 1; frame < demos::start_gap_frames; ++frame )
				held = held && fix_frame( fix, false, 0 ) == action_t::none &&
				       fix_frame( fix, false, 0, false, true ) == action_t::none;

			held = held && fix_frame( fix, false, 0 ) == action_t::abandon && fix.m_phase == demos::start_phase_t::off;

			demos::begin_start_fix( fix, 2 );
			bool never = true;

			for( std::uint32_t frame = 0; frame < demos::start_wait_frames; ++frame )
				never = never && fix_frame( fix, false, 0 ) == action_t::none;

			never = never && fix_frame( fix, false, 0 ) == action_t::abandon;

			// stopped while waiting for its third tick.
			demos::begin_start_fix( fix, 2 );
			bool early = fix_frame( fix, true, 1 ) == action_t::none;

			for( std::uint32_t frame = 0; frame < demos::start_gap_frames; ++frame )
				early = early && fix_frame( fix, false, 0 ) == action_t::none;

			early = early && fix_frame( fix, false, 0 ) == action_t::abandon;

			if( !( held && never && early ) )
				std::printf( "  held=%d never=%d early=%d\n", held, never, early );

			return held && never && early;
		}

		// a seek before the skip back takes its place (a seek ahead skips, one back reloads).
		bool seek_replaces_skip( ) {
			using action_t = demos::start_action_t;
			demos::start_fix_t fix{ };
			demos::begin_start_fix( fix, 2 );
			const bool ahead = fix_frame( fix, true, 1 ) == action_t::none &&
			                   fix_frame( fix, true, 1, true ) == action_t::none &&
			                   fix.m_phase == demos::start_phase_t::settling &&
			                   fix_frame( fix, true, 400, true ) == action_t::none &&
			                   fix_frame( fix, true, 401 ) == action_t::finish;

			demos::begin_start_fix( fix, 2 );
			const bool back = fix_frame( fix, true, 1 ) == action_t::none &&
			                  fix_frame( fix, false, 0, false, true ) == action_t::none &&
			                  fix.m_phase == demos::start_phase_t::settling &&
			                  fix_frame( fix, true, 0, true ) == action_t::none &&
			                  fix_frame( fix, true, 0 ) == action_t::hold;

			if( !( ahead && back ) )
				std::printf( "  ahead=%d back=%d\n", ahead, back );

			return ahead && back;
		}

		// a seek while held releases, and the parity is checked again where it lands.
		bool seek_releases_hold( ) {
			using action_t = demos::start_action_t;
			demos::start_fix_t fix{ };

			// a seek ahead while held.
			bool held = fix_to_check( fix, 2 ) && fix_frame( fix, true, 2 ) == action_t::hold &&
			            fix_frame( fix, true, 2, true ) == action_t::release &&
			            fix.m_phase == demos::start_phase_t::settling &&
			            fix_frame( fix, true, 600, true ) == action_t::none &&
			            fix_frame( fix, true, 600 ) == action_t::hold &&
			            fix_frame( fix, true, 601 ) == action_t::finish;

			// a seek back while held: the reload releases.
			held = held && fix_to_check( fix, 2 ) && fix_frame( fix, true, 4 ) == action_t::hold &&
			       fix_frame( fix, false, 0, false, true ) == action_t::release &&
			       fix_frame( fix, true, 10 ) == action_t::hold;

			if( !held )
				std::printf( "  held=%d\n", held );

			return held;
		}

		// a fix whose demo has started: aligned at tick 3, playing.
		bool start_aligned( demos::start_fix_t& fix ) {
			using action_t = demos::start_action_t;

			return fix_to_check( fix, 2 ) && fix_frame( fix, true, 3 ) == action_t::finish &&
			       fix_frame( fix, true, 5 ) == action_t::none;
		}

		// seeks of a started demo: aligned landings hold nothing, others hold in pairs.
		bool seek_after_start( ) {
			using action_t = demos::start_action_t;
			demos::start_fix_t fix{ };

			// landing aligned holds nothing; landing on the other tick holds once the demo runs on.
			bool later = start_aligned( fix ) && fix_frame( fix, true, 5, true ) == action_t::none &&
			             fix_frame( fix, true, 301 ) == action_t::none && fix_frame( fix, true, 303 ) == action_t::none;
			later = later && fix_frame( fix, true, 600 ) == action_t::none &&
			        fix_frame( fix, true, 600 ) == action_t::none && fix_frame( fix, true, 602 ) == action_t::hold &&
			        fix_frame( fix, true, 604 ) == action_t::none && fix_frame( fix, true, 605 ) == action_t::release &&
			        fix_frame( fix, true, 607 ) == action_t::realigned;

			// back: the demo loads again. a hold that lasted two ticks changed
			// nothing, so the next one lets go after two frames.
			later = later && fix_frame( fix, false, 0, false, true ) == action_t::none &&
			        fix_frame( fix, true, 40 ) == action_t::none && fix_frame( fix, true, 42 ) == action_t::hold &&
			        fix_frame( fix, true, 43 ) == action_t::release && fix_frame( fix, true, 44 ) == action_t::none &&
			        fix_frame( fix, true, 46 ) == action_t::hold && fix_frame( fix, true, 46 ) == action_t::none &&
			        fix_frame( fix, true, 48 ) == action_t::release && fix_frame( fix, true, 49 ) == action_t::none &&
			        fix_frame( fix, true, 51 ) == action_t::realigned;

			// another seek while held lets go and checks again; one that never helps gives up.
			later = later && fix_frame( fix, true, 100 ) == action_t::none &&
			        fix_frame( fix, true, 102 ) == action_t::hold &&
			        fix_frame( fix, true, 102, true ) == action_t::release;
			std::size_t tries = 0;

			for( std::int32_t tick = 200; tick < 1600; tick += 2 )
				tries += fix_frame( fix, true, tick ) == action_t::hold ? 1 : 0;

			later = later && tries == demos::start_tries && fix.m_phase == demos::start_phase_t::playing;

			if( !later )
				std::printf( "  later=%d\n", later );

			return later;
		}

		// pausing or stopping a started demo.
		bool paused_or_stopped_after_start( ) {
			using action_t = demos::start_action_t;
			demos::start_fix_t fix{ };

			// paused: frame steps and any wait hold nothing until it runs on.
			bool paused = start_aligned( fix );
			for( std::int32_t step = 6; step < 11; ++step ) {
				for( std::uint32_t wait = 0; wait < 2 * demos::start_still_frames; ++wait )
					paused = paused && fix_frame( fix, true, step ) == action_t::none;
			}

			paused = paused && fix_frame( fix, true, 12 ) == action_t::hold;

			// paused while held: normal ticks until it runs on again.
			for( std::uint32_t wait = 1; wait < demos::start_still_frames; ++wait )
				paused = paused && fix_frame( fix, true, 12 ) == action_t::none;

			paused = paused && fix_frame( fix, true, 12 ) == action_t::release &&
			         fix_frame( fix, true, 12 ) == action_t::none && fix_frame( fix, true, 14 ) == action_t::hold;

			// stopped: nothing left to watch.
			bool stopped = start_aligned( fix );
			for( std::uint32_t frame = 0; frame <= demos::start_gap_frames; ++frame )
				stopped = stopped && fix_frame( fix, false, 0 ) == action_t::none;

			stopped = stopped && fix.m_phase == demos::start_phase_t::off;

			if( !( paused && stopped ) )
				std::printf( "  paused=%d stopped=%d\n", paused, stopped );

			return paused && stopped;
		}

		// a seek before the skip back takes its place, one while held releases, and a started
		// demo's seeks, pauses and stop are followed.
		bool test_start_fix_seek( ) {
			return seek_replaces_skip( ) && seek_releases_hold( ) && seek_after_start( ) &&
			       paused_or_stopped_after_start( );
		}

		// a jump in a demo that plays its ticks in pairs lands on the
		// first packet tick's parity, rounded in its direction and kept inside
		// the demo; without pairs only the demo's bounds count.
		bool test_aligned_tick( ) {
			const bool parity = demos::aligned_parity( 2 ) == 0 && demos::aligned_parity( 3 ) == 1 &&
			                    demos::aligned_parity( 0 ) == 0;

			// no pairs: the target, inside the demo (total 0: no end known).
			const bool any = demos::aligned_tick( 301, 1, -1, 600 ) == 301 &&
			                 demos::aligned_tick( 301, -1, -1, 600 ) == 301 &&
			                 demos::aligned_tick( -5, -1, -1, 600 ) == 0 &&
			                 demos::aligned_tick( 700, 1, -1, 600 ) == 600 &&
			                 demos::aligned_tick( 9000, 1, -1, 0 ) == 9000;

			// even ticks: forward up, back (or nowhere) down; one already on it stays.
			const bool even = demos::aligned_tick( 301, 1, 0, 600 ) == 302 &&
			                  demos::aligned_tick( 301, -1, 0, 600 ) == 300 &&
			                  demos::aligned_tick( 301, 0, 0, 600 ) == 300 &&
			                  demos::aligned_tick( 300, 1, 0, 600 ) == 300 &&
			                  demos::aligned_tick( 300, -1, 0, 600 ) == 300;

			// odd ticks the same way round.
			const bool odd = demos::aligned_tick( 300, 1, 1, 600 ) == 301 &&
			                 demos::aligned_tick( 300, -1, 1, 600 ) == 299 &&
			                 demos::aligned_tick( 301, 1, 1, 600 ) == 301;

			// the start: back to 0 on odd ticks is 1; before it, the same.
			const bool start = demos::aligned_tick( 0, -1, 0, 600 ) == 0 && demos::aligned_tick( 0, -1, 1, 600 ) == 1 &&
			                   demos::aligned_tick( -40, -1, 1, 600 ) == 1 &&
			                   demos::aligned_tick( -40, -1, 0, 600 ) == 0;

			// the end: forward past it is the last tick of the parity inside.
			const bool end = demos::aligned_tick( 600, 1, 1, 600 ) == 599 &&
			                 demos::aligned_tick( 900, 1, 1, 600 ) == 599 &&
			                 demos::aligned_tick( 601, 1, 0, 601 ) == 600 &&
			                 demos::aligned_tick( 600, 1, 0, 600 ) == 600 && demos::aligned_tick( 5, 1, 1, 0 ) == 5 &&
			                 demos::aligned_tick( 0, 1, 1, 0 ) == 1;
			if( !( parity && any && even && odd && start && end ) )
				std::printf( "  parity=%d any=%d even=%d odd=%d start=%d end=%d\n", parity, any, even, odd, start,
				             end );

			return parity && any && even && odd && start && end;
		}

		// the engine side of the fix, as the tests drive it.
		class FakeStartEngine final : public demos::StartFixEngine {
		public:
			bool ready( ) override {
				return true;
			}

			std::int32_t playback_tick( ) override {
				return m_tick;
			}

			bool skipping( ) override {
				return m_skipping;
			}

			void block_commands( bool held ) override {
				m_blocked = held;
			}

			std::string alternate_ticks( ) override {
				return m_alternate;
			}

			bool run( const char* command_line ) override {
				m_commands.emplace_back( command_line );

				if( std::strncmp( command_line, "sv_alternateticks ", 18 ) == 0 )
					m_alternate = command_line + 18;

				return true;
			}

			std::int32_t               m_tick{ };
			bool                       m_skipping{ };
			bool                       m_blocked{ };
			std::string                m_alternate{ "1" };
			std::vector< std::string > m_commands;
		};

		struct started_demo_t {
			std::string  m_path;
			std::int32_t m_tick{ -1 };
		};

		// what the fix calls once a demo has started.
		void note_started( void* context, const char* path, std::int32_t tick ) {
			auto* into   = static_cast< started_demo_t* >( context );
			into->m_path = path;
			into->m_tick = tick;
		}

		// a 30 tick demo of the map in the folder; its path, empty when it can't be written.
		std::string write_started_demo( const TempFolder& folder, const char* map ) {
			std::vector< std::uint8_t > bytes = demo_bytes( map, 30 );
			add_frame( bytes, 3, 0 );

			for( std::int32_t tick = 2; tick < 30; ++tick )
				add_packet( bytes, 2, tick, { }, 0 );

			const std::string path = std::string( folder.path( ) ) + "/" + map + ".dem";

			return write_file( path, std::string( bytes.begin( ), bytes.end( ) ) ) ? path : std::string( );
		}

		// the start fix installed over a fake engine, and the demos it plays.
		struct demo_start_rig_t {
			TempFolder       m_folder{ "demo_start" };
			std::string      m_single{ write_started_demo( m_folder, "sp_a1_intro3" ) };
			std::string      m_coop{ write_started_demo( m_folder, "mp_coop_doors" ) };
			started_demo_t   m_started;
			Events           m_events;
			FakeStartEngine  m_engine;
			demos::DemoStart m_start;
			game_state_t     m_state{ };
			std::uint64_t    m_frame{ };

			bool install( ) {
				return !m_single.empty( ) && !m_coop.empty( ) &&
				       m_start.install( { &m_events, &m_engine, &note_started, &m_started } );
			}

			// one frame: the demo playing at tick, not playing, or loading.
			void play( bool playing, std::int32_t tick, bool loading = false ) {
				m_state.m_demo_playback = playing;
				m_state.m_loading       = loading;
				m_engine.m_tick         = tick;
				m_events.dispatch( frame_event_t{ ++m_frame, 0.016f, &m_state } );
			}

			// plays the single player demo until the fix holds its tick at 2.
			void play_to_hold( ) {
				m_start.play( m_single.c_str( ) );
				play( true, 9 );
				play( false, 0, true );
				play( true, 2 );
			}
		};

		// a demo's start: commands held, the skip back, one tick without pairs, then started.
		bool start_aligns( demo_start_rig_t& rig ) {
			demos::DemoStart&  start   = rig.m_start;
			FakeStartEngine&   engine  = rig.m_engine;
			started_demo_t&    started = rig.m_started;
			const std::string& single  = rig.m_single;
			const auto         play    = [ & ]( bool playing, std::int32_t tick, bool loading = false ) {
                rig.play( playing, tick, loading );
			};

			// play: held until the demo runs, then the skip back.
			start.play( single.c_str( ) );
			bool aligned = start.starting( ) && engine.m_blocked && engine.m_commands.empty( ) && started.m_tick == -1;
			play( false, 0, true );
			play( true, 3 );
			play( true, 5 );
			aligned = aligned && engine.m_commands.size( ) == 1 &&
			          engine.m_commands[ 0 ] == "demo_resume; demo_gototick 1";

			// after the reload, sv_alternateticks 0 until the next tick.
			play( true, 7 );
			play( false, 0, true );
			engine.m_skipping = true;
			play( true, 0 );
			engine.m_skipping = false;
			play( true, 2 );
			aligned = aligned && engine.m_commands.size( ) == 2 && engine.m_commands[ 1 ] == "sv_alternateticks 0" &&
			          engine.m_blocked && start.starting( );
			play( true, 3 );
			aligned = aligned && engine.m_commands.size( ) == 3 && engine.m_commands[ 2 ] == "sv_alternateticks 1" &&
			          !engine.m_blocked && !start.starting( ) && started.m_path == single && started.m_tick == 3;

			// its jumps aim at the first packet tick's parity (2: even).
			aligned = aligned && start.seek_parity( ) == 0;

			if( !aligned )
				std::printf( "  aligned=%d\n", aligned );

			return aligned;
		}

		// a jump holds from the moment it's asked for until the demo
		// runs on from its target onto an aligned tick, a tick a frame.
		bool jumps_hold( demo_start_rig_t& rig ) {
			demos::DemoStart&     start   = rig.m_start;
			FakeStartEngine&      engine  = rig.m_engine;
			const started_demo_t& started = rig.m_started;
			const auto            play    = [ & ]( bool playing, std::int32_t tick, bool loading = false ) {
                rig.play( playing, tick, loading );
			};

			// a jump the engine reaches.
			start.jump( 300 );
			bool jumped = engine.m_alternate == "0" && engine.m_blocked && !start.starting( );
			play( true, 5 );    // the command acts a frame late
			play( true, 300 );  // there, by the skip
			play( true, 301 );  // one tick on: aligned, still held
			jumped = jumped && engine.m_alternate == "0";
			play( true, 302 );  // one more onto the wrong tick: the next is aligned
			jumped = jumped && engine.m_alternate == "1" && !engine.m_blocked && started.m_tick == 3;

			// landed on the wrong parity, then paused: held until it runs on.
			start.jump( 400 );
			play( true, 400 );
			play( true, 400 );
			play( true, 400 );
			jumped = jumped && engine.m_alternate == "0";
			play( true, 401 );
			play( true, 402 );
			jumped = jumped && engine.m_alternate == "1" && !engine.m_blocked;

			// a jump that never gets there lets go after start_hold_frames.
			start.jump( 900 );

			for( std::uint32_t index = 0; index <= demos::start_hold_frames; ++index )
				play( true, 405 + static_cast< std::int32_t >( index ) * 2 );

			jumped = jumped && engine.m_alternate == "1" && !engine.m_blocked && started.m_tick == 3;
			play( false, 0, true );

			if( !jumped )
				std::printf( "  jumped=%d\n", jumped );

			return jumped;
		}

		// seeks hold the same way, and a stop while held puts the value back.
		bool seeks_and_stops( demo_start_rig_t& rig ) {
			demos::DemoStart&  start   = rig.m_start;
			FakeStartEngine&   engine  = rig.m_engine;
			started_demo_t&    started = rig.m_started;
			const std::string& single  = rig.m_single;
			const auto         play    = [ & ]( bool playing, std::int32_t tick, bool loading = false ) {
                rig.play( playing, tick, loading );
			};

			// a seek lands on the other tick: the same hold, the demo's
			// commands with it, and it doesn't start again.
			started = { };
			play( true, 110 );
			play( true, 112 );
			bool sought = engine.m_alternate == "0" && engine.m_blocked && !start.starting( );
			play( true, 113 );
			sought = sought && engine.m_alternate == "1" && !engine.m_blocked && started.m_tick == -1;

			// stopped while held after a seek: back to the value it had.
			play( false, 0, true );
			play( true, 10 );
			play( true, 12 );
			sought = sought && engine.m_alternate == "0";
			play( false, 0 );
			sought = sought && engine.m_alternate == "1" && !engine.m_blocked;

			// stopped while held: back to the value it had.
			started            = { };
			engine.m_alternate = "2";
			start.play( single.c_str( ) );
			play( true, 9 );
			play( false, 0, true );
			play( true, 2 );
			bool stopped = engine.m_alternate == "0";

			for( std::uint32_t index = 0; index <= demos::start_gap_frames; ++index )
				play( false, 0 );

			stopped = stopped && engine.m_alternate == "2" && !engine.m_blocked && !start.starting( ) &&
			          started.m_tick == -1;

			if( !( sought && stopped ) )
				std::printf( "  sought=%d stopped=%d\n", sought, stopped );

			return sought && stopped;
		}

		// a fix that never aligns lets go; another demo, no tick pairs and removing end one too.
		bool fix_lets_go( demo_start_rig_t& rig ) {
			demos::DemoStart&  start   = rig.m_start;
			FakeStartEngine&   engine  = rig.m_engine;
			started_demo_t&    started = rig.m_started;
			const std::string& single  = rig.m_single;
			const std::string& coop    = rig.m_coop;
			const auto         play    = [ & ]( bool playing, std::int32_t tick, bool loading = false ) {
                rig.play( playing, tick, loading );
			};

			// held while every frame runs an even number of ticks: let
			// go after start_hold_frames, started unaligned at its tick.
			started            = { };
			engine.m_alternate = "1";
			start.play( single.c_str( ) );
			play( true, 9 );
			play( false, 0, true );
			play( true, 20 );
			bool unaligned = engine.m_alternate == "0" && start.starting( );

			for( std::uint32_t index = 1; index <= demos::start_hold_frames; ++index )
				play( true, 20 + static_cast< std::int32_t >( index ) * 12 );

			unaligned = unaligned && engine.m_alternate == "1" && !engine.m_blocked && !start.starting( ) &&
			            started.m_path == single &&
			            started.m_tick == 20 + static_cast< std::int32_t >( demos::start_hold_frames ) * 12;
			engine.m_alternate = "2";

			// another demo while held: the first one's fix ends first.
			start.play( single.c_str( ) );
			play( true, 9 );
			play( false, 0, true );
			play( true, 4 );
			bool replaced = engine.m_alternate == "0";
			start.play( coop.c_str( ) );
			replaced = replaced && engine.m_alternate == "2" && !engine.m_blocked && !start.starting( ) &&
			           started.m_path == coop && started.m_tick == 0;

			// no tick pairs: started at once. a removed fix lets go too.
			engine.m_alternate = "0";
			start.play( single.c_str( ) );
			const bool pairless = !start.starting( ) && started.m_path == single && started.m_tick == 0 &&
			                      start.seek_parity( ) == -1;
			engine.m_alternate = "1";
			start.play( single.c_str( ) );
			play( true, 9 );
			play( false, 0, true );
			play( true, 2 );
			start.remove( );
			const bool removed = engine.m_alternate == "1" && !engine.m_blocked;

			if( !( unaligned && replaced && pairless && removed ) )
				std::printf( "  unaligned=%d replaced=%d pairless=%d removed=%d commands=%u\n", unaligned, replaced,
				             pairless, removed, static_cast< unsigned >( engine.m_commands.size( ) ) );

			return unaligned && replaced && pairless && removed;
		}

		// the fix through frames: commands held, the skip back, sv_alternateticks 0 for a tick, then started
		// once aligned. stopped mid-fix it goes back; a coop demo or a game without tick pairs starts at once.
		bool test_demo_start( ) {
			demo_start_rig_t rig;

			if( !rig.install( ) )
				return false;

			// each part goes on from where the last left the fix.
			return start_aligns( rig ) && jumps_hold( rig ) && seeks_and_stops( rig ) && fix_lets_go( rig );
		}

		// which of a demo's commands are blocked. names match without
		// case, an entry matches every name it starts; input commands and
		// coop timing's always run; off blocks nothing and all everything else.
		bool test_command_matching( ) {
			using mode_t                             = demos::command_block_t;
			const std::vector< std::string > list    = demos::parse_command_list( demos::default_blocked_commands );
			const auto                       blocked = [ & ]( mode_t mode, const char* statement ) {
                return demos::command_blocked( mode, list, statement );
			};

			const bool prefixes = blocked( mode_t::list, "exec autoexec" ) &&
			                      blocked( mode_t::list, "  BIND mouse1 +attack" ) &&
			                      blocked( mode_t::list, "bindtoggle x" ) && blocked( mode_t::list, "unbindall" ) &&
			                      blocked( mode_t::list, "m_yaw 0.022" ) && blocked( mode_t::list, "sensitivity 2" ) &&
			                      blocked( mode_t::list, "p2sr_feature hud 0" ) &&
			                      blocked( mode_t::list, "sv_cheats 1" ) && blocked( mode_t::list, "disconnect" ) &&
			                      !blocked( mode_t::list, "echo hi" ) && !blocked( mode_t::list, "say exec" ) &&
			                      !blocked( mode_t::list, "mat_fullbright 1" ) && !blocked( mode_t::list, "ex" ) &&
			                      !blocked( mode_t::list, "" ) && !blocked( mode_t::list, "   " );

			// the default list never blocks input, nor does "all" or a list
			// that names it.
			const std::vector< std::string > named = demos::parse_command_list( "+jump, -jump +forward" );
			bool input = named.empty( ) && demos::input_command( "+forward" ) && demos::input_command( " -jump 32" ) &&
			             !demos::input_command( "-" ) && !demos::input_command( "forward" );

			for( const char* command : { "+forward", "-forward", "+jump", "-jump", "+attack 107", "-duck", "+use" } )
				input = input && !blocked( mode_t::list, command ) && !blocked( mode_t::all, command );

			bool kept = true;

			for( const char* command : demos::kept_commands )
				kept = kept && !blocked( mode_t::all, command ) &&
				       !demos::command_blocked( mode_t::list, { "playvideo", "stop_", "ss_" }, command );

			kept = kept && blocked( mode_t::all, "playvideo intro" );

			const bool modes = !blocked( mode_t::off, "exec autoexec" ) && blocked( mode_t::all, "echo hi" ) &&
			                   blocked( mode_t::all, "mat_fullbright 1" ) &&
			                   !demos::command_blocked( mode_t::list, { }, "exec autoexec" );

			// a line is filtered statement by statement; a ';' in quotes doesn't split it.
			char       out[ 64 ]{ };
			const bool lines =
			    demos::filter_command_line( mode_t::list, list, "echo a; exec x;+jump", out, sizeof( out ) ) == 1 &&
			    std::strcmp( out, "echo a;+jump" ) == 0 &&
			    demos::filter_command_line( mode_t::list, list, "echo \"a; exec x\"", out, sizeof( out ) ) == 0 &&
			    demos::filter_command_line( mode_t::list, list, "exec x; bind k y", out, sizeof( out ) ) == 2 &&
			    out[ 0 ] == '\0' &&
			    demos::filter_command_line( mode_t::off, list, "exec x", out, sizeof( out ) ) == 0 &&
			    demos::filter_command_line( mode_t::all, list, "echo a; ss_force_primary_fullscreen 0", out,
			                                sizeof( out ) ) == 1 &&
			    std::strcmp( out, " ss_force_primary_fullscreen 0" ) == 0 &&
			    demos::filter_command_line( mode_t::list, list, "exec x; echo aaaaaaaaaa", out, 8 ) == 2 &&
			    out[ 0 ] == '\0';

			if( !( prefixes && input && kept && modes && lines ) )
				std::printf( "  prefixes=%d input=%d kept=%d modes=%d lines=%d out=%s\n", prefixes, input, kept, modes,
				             lines, out );

			return prefixes && input && kept && modes && lines;
		}

		// the two settings' ids, and the block they steer.
		struct command_settings_t {
			Config              m_config;
			demos::CommandBlock m_block;
			setting_id_t        m_mode{ };
			setting_id_t        m_list{ };
		};

		// all by default, and a saved choice stays what it was.
		bool command_block_defaults( command_settings_t& settings, settings::SettingsModel& model ) {
			demos::CommandBlock& block     = settings.m_block;
			const bool           installed = block.mode( ) == demos::command_block_t::all &&
			                       block.list( ) == demos::parse_command_list( demos::default_blocked_commands ) &&
			                       !block.list( ).empty( );

			// all by default: only input and what coop timing needs run.
			const char* exec       = "exec autoexec";
			const char* timing     = "stop_transition_videos_fadeout 1";
			const bool  default_on = block.filter( exec )[ 0 ] == '\0' && block.filter( "echo hi" )[ 0 ] == '\0' &&
			                        std::strcmp( block.filter( "+jump" ), "+jump" ) == 0 &&
			                        block.filter( timing ) == timing;

			// a saved choice stays what it was.
			const bool listed = model.choose( settings.m_mode, 1 ) && block.mode( ) == demos::command_block_t::list &&
			                    std::strcmp( block.filter( "echo hi" ), "echo hi" ) == 0 &&
			                    block.install( settings.m_config ) && block.mode( ) == demos::command_block_t::list;

			if( !( installed && default_on && listed ) )
				std::printf( "  installed=%d default_on=%d listed=%d\n", installed, default_on, listed );

			return installed && default_on && listed;
		}

		// edits through the settings screen's model steer the block.
		bool command_block_edits( command_settings_t& settings, settings::SettingsModel& model ) {
			demos::CommandBlock& block = settings.m_block;
			const setting_id_t   mode  = settings.m_mode;
			const setting_id_t   list  = settings.m_list;
			const char*          exec  = "exec autoexec";

			// the player edits the list: an entry added, one taken out.
			const bool edited = model.set_value( list, "Echo, bind  ,+jump" ) &&
			                    block.list( ) == std::vector< std::string >{ "echo", "bind" } &&
			                    block.filter( exec ) == exec && block.filter( "echo hi" )[ 0 ] == '\0' &&
			                    std::strcmp( block.filter( "+jump" ), "+jump" ) == 0;

			// a long list shows whole in its row.
			model.rebuild( );
			bool shown = false;

			for( std::size_t row = 0; row < *model.row_count( ); ++row )
				shown = shown || ( model.rows( )[ row ].m_id == static_cast< std::int32_t >( list ) &&
				                   std::strcmp( model.rows( )[ row ].m_value, "Echo, bind  ,+jump" ) == 0 );

			// reset, the other modes, then the block is removed.
			const bool reset = model.reset( list ) &&
			                   block.list( ) == demos::parse_command_list( demos::default_blocked_commands );
			const bool modes = model.choose( mode, 2 ) && block.mode( ) == demos::command_block_t::all &&
			                   block.filter( "echo hi" )[ 0 ] == '\0' && model.choose( mode, 0 ) &&
			                   block.mode( ) == demos::command_block_t::off && block.filter( exec ) == exec;
			block.remove( );
			const bool removed = block.mode( ) == demos::command_block_t::off && block.filter( exec ) == exec;

			if( !( edited && shown && reset && modes && removed ) )
				std::printf( "  edited=%d shown=%d reset=%d modes=%d removed=%d\n", edited, shown, reset, modes,
				             removed );

			return edited && shown && reset && modes && removed;
		}

		// the Demos section's two settings, on with the default list,
		// and edits through the settings screen's model that the block follows.
		bool test_command_settings( ) {
			command_settings_t   settings;
			demos::CommandBlock& block = settings.m_block;

			if( !block.install( settings.m_config ) )
				return false;

			settings.m_mode = settings.m_config.find( demos::CommandBlock::mode_setting );
			settings.m_list = settings.m_config.find( demos::CommandBlock::list_setting );
			settings::SettingsModel model( settings.m_config );

			if( !command_block_defaults( settings, model ) || !command_block_edits( settings, model ) )
				return false;

			// a client started again finds its settings and their values.
			demos::CommandBlock again;
			const bool kept = again.install( settings.m_config ) && again.mode( ) == demos::command_block_t::off;

			return kept;
		}

		// ---- Plugin Demo Data -----------------------------------------

		// one custom data frame as the recorder writes it: a callback, the
		// cursor, then the message.
		void add_custom( std::vector< std::uint8_t >& bytes, std::int32_t tick, const std::uint8_t* data,
		                 std::size_t size, std::int32_t callback = 0 ) {
			add_frame( bytes, 8, tick );
			add_int( bytes, callback );
			add_int( bytes, static_cast< std::int32_t >( demos::stamp::cursor_bytes + size ) );
			bytes.insert( bytes.end( ), demos::stamp::cursor_bytes, 0 );

			if( size )
				bytes.insert( bytes.end( ), data, data + size );
		}

		void add_message( std::vector< std::uint8_t >& bytes, std::int32_t tick,
		                  const demos::stamp::MessageWriter& message ) {
			add_custom( bytes, tick, message.data( ), message.size( ) );
		}

		demos::stamp::plugin_entry_t test_entry( demos::stamp::kind_t kind, const char* name, const std::string& file,
		                                         std::uint8_t fill ) {
			demos::stamp::plugin_entry_t entry{ kind, name, file, {} };
			entry.m_hash.fill( fill );

			return entry;
		}

		// what the test demo's record lists: the client, a native mod named
		// Ghost and one of the game's binaries.
		std::vector< demos::stamp::plugin_entry_t > test_record( ) {
			namespace stamp = demos::stamp;
			return { test_entry( stamp::kind_registered, stamp::client_name, "p2sr_core.dll", 0x11 ),
			         test_entry( stamp::kind_registered, "Ghost", "ghost.dll", 0x22 ),
			         test_entry( stamp::kind_first_party, "", "bin/engine.dll", 0x33 ) };
		}

		// a demo with the client's data up to its stop: the record and the
		// snapshot at tick 5, changes at 40 and 50, the radial menu's own
		// cursor at 45 and a native mod's message at 50.
		std::vector< std::uint8_t > plugin_demo( ) {
			namespace stamp                    = demos::stamp;
			std::vector< std::uint8_t > bytes  = demo_bytes( "sp_a1_intro3", 60 );
			const stamp::segment_t      segs[] = { { "Door", 30 }, { "finish", 20 } };
			add_packet( bytes, 2, 1, { }, 4 );

			// the engine's own table of callback names, on callback -1.
			const char callbacks[] = "\x01\0\0\0RadialMenuMouseCallback";
			add_frame( bytes, 8, 0 );
			add_int( bytes, -1 );
			add_int( bytes, static_cast< std::int32_t >( sizeof( callbacks ) ) );
			bytes.insert( bytes.end( ), callbacks, callbacks + sizeof( callbacks ) );

			for( const stamp::MessageWriter& message : stamp::record( test_record( ) ) )
				add_message( bytes, 5, message );

			add_message( bytes, 5, stamp::timestamp( 1700000000 ) );
			add_message( bytes, 5, stamp::client( 0xc0ffee00u, "release", "test" ) );
			add_message( bytes, 5, stamp::text_message( stamp::message_mode, "run" ) );
			add_message( bytes, 5, stamp::variable( "sv_cheats", "0" ) );
			add_message( bytes, 5, stamp::file_checksum( 0x1234abcdu, "portal2/scripts/vscripts/a.nut" ) );
			add_message( bytes, 40, stamp::variable( "sv_cheats", "1" ) );
			add_message( bytes, 40, stamp::pause( 30, 0 ) );
			add_custom( bytes, 45, nullptr, 0 );
			add_message( bytes, 50,
			             stamp::text_message( stamp::message_timer, "finish 2023-11-14 22:13:20.000 UTC cm 50" ) );
			add_message( bytes, 50, stamp::speedrun( true, segs, 2 ) );
			stamp::MessageWriter ghost = stamp::plugin_data( "Ghost", 3 );
			ghost.bytes( "\x01\x02\x03", 3 );
			add_message( bytes, 50, ghost );
			add_frame( bytes, 7, 60 );

			return bytes;
		}

		std::vector< std::uint8_t > sealed( std::vector< std::uint8_t >                        bytes,
		                                    const std::vector< demos::stamp::plugin_entry_t >& summary,
		                                    const demos::signature::signing_key_t&             key ) {
			const std::vector< std::uint8_t > tail = demos::stamp::seal( bytes.data( ), bytes.size( ), summary, key,
			                                                             0xc0ffee00u );
			bytes.insert( bytes.end( ), tail.begin( ), tail.end( ) );

			return bytes;
		}

		// a release key of the test's own, which test_keys( ) trusts.
		demos::signature::signing_key_t test_release_key( ) {
			demos::signature::signing_key_t key{ { }, demos::signature::key_kind_t::release };
			for( std::size_t index = 0; index < key.m_seed.size( ); ++index )
				key.m_seed[ index ] = static_cast< std::uint8_t >( index * 7 + 1 );

			return key;
		}

		demos::signature::trusted_keys_t test_keys( ) {
			namespace signature = demos::signature;
			return { signature::public_key( test_release_key( ).m_seed ), true,
			         signature::public_key( signature::development_seed( ) ) };
		}

		// adds one entry to the report, as a change.
		void add_entry( demos::stamp::report_t& report, demos::stamp::message_t type, const char* text ) {
			report.m_entries.push_back( { 0, type, "", text, true } );
		}

		// the last run's challenge mode splits are taken from a report's timer entries.
		bool splits_parsed( ) {
			namespace stamp = demos::stamp;

			// names with spaces are kept; a restart begins them again, other timers
			// and messages and a malformed entry are left out.
			stamp::report_t report;
			const auto entry = [ & ]( stamp::message_t type, const char* text ) { add_entry( report, type, text ); };

			entry( stamp::message_timer, "start 2026-12-14 10:00:00.000 UTC cm 100 cm sp_a1_intro3" );
			entry( stamp::message_timer, "split 2026-12-14 10:00:01.000 UTC cm 0 50 50 Old" );
			entry( stamp::message_timer, "reset 2026-12-14 10:00:02.000 UTC cm 80" );
			entry( stamp::message_timer, "start 2026-12-14 10:00:03.000 UTC cm 300 cm sp_a1_intro3" );
			entry( stamp::message_timer, "split 2026-12-14 10:00:04.000 UTC cm 0 21 21 Door Trigger" );
			entry( stamp::message_timer, "split 2026-12-14 10:00:04.500 UTC fullgame 3 900 21 Chapter" );
			entry( stamp::message_variable, "split 2026-12-14 10:00:04.600 UTC cm 0 1 1 Variable" );
			entry( stamp::message_timer, "split 2026-12-14 10:00:05.000 UTC cm 1 31 10 Ground Blue" );
			entry( stamp::message_timer, "split 2026-12-14 10:00:05.000 UTC cm 2 bad" );

			split_t           splits[ 4 ]{ };
			const std::size_t count  = demos::recorded_splits( report, splits, 4 );
			const bool        parsed = count == 2 && std::strcmp( splits[ 0 ].m_name, "Door Trigger" ) == 0 &&
			                    splits[ 0 ].m_ticks == 21 && std::strcmp( splits[ 1 ].m_name, "Ground Blue" ) == 0 &&
			                    splits[ 1 ].m_ticks == 31;
			const bool bounds = demos::recorded_splits( report, splits, 1 ) == 1 &&
			                    demos::recorded_splits( stamp::report_t{ }, splits, 4 ) == 0 &&
			                    demos::recorded_splits( report, nullptr, 4 ) == 0;

			if( !( parsed && bounds ) )
				std::printf( "  parsed=%d bounds=%d\n", parsed, bounds );

			return parsed && bounds;
		}

		// walking_demo's walk with the client's timer entries: a start, then Door at 21 and Exit at 31.
		std::vector< std::uint8_t > timed_walk_demo( ) {
			namespace stamp                   = demos::stamp;
			std::vector< std::uint8_t > bytes = demo_bytes( "sp_a1_intro3", 30 );

			for( std::int32_t tick = 0; tick < 30; ++tick ) {
				add_packet( bytes, 2, tick, { static_cast< float >( tick ) * 10.0f, 0.0f, 0.0f }, 0 );

				if( tick == 0 )
					add_message( bytes, tick,
					             stamp::text_message( stamp::message_timer,
					                                  "start 2026-12-14 10:00:00.000 UTC cm 0 cm sp_a1_intro3" ) );

				if( tick == 10 )
					add_message( bytes, tick,
					             stamp::text_message( stamp::message_timer,
					                                  "split 2026-12-14 10:00:00.200 UTC cm 0 21 21 Door" ) );

				if( tick == 20 )
					add_message( bytes, tick,
					             stamp::text_message( stamp::message_timer,
					                                  "split 2026-12-14 10:00:00.400 UTC cm 1 31 10 Exit" ) );
			}

			add_frame( bytes, 7, 30 );

			return bytes;
		}

		// the demo, a split set on an entity, the index's attempt and a PB 4 ticks slower at each split.
		bool write_recorded_run( const std::string& user_data, const std::string& file ) {
			const std::string demos = user_data + "/demos";
			std::error_code   error;
			fs::create_directories( fs::u8path( demos ), error );
			const std::vector< std::uint8_t > bytes = timed_walk_demo( );

			// the files.
			const std::string set =
			    R"({ "version": 1, "name": "Entity", "maps": [ "sp_a1_intro3" ], "rules": [ { "name": "Start", "kind": "load", "action": "force_start" },)"
			    R"( { "name": "Door", "kind": "entity", "target_name": "door", "input": "Open" },)"
			    R"( { "name": "Exit", "kind": "zone", "center": [ 200, 0, 0 ], "size": [ 20, 200, 64 ], "angle": 0 } ] })";
			const std::string set_path = triggers::user_path( user_data.c_str( ), "sp_a1_intro3" );
			fs::create_directories( fs::u8path( set_path ).parent_path( ), error );
			Store store;

			if( !write_file( demos + "/" + file, std::string( bytes.begin( ), bytes.end( ) ) ) ||
			    !write_file( set_path, set ) || !store.open( user_data.c_str( ) ) )
				return false;

			// the attempt the demo is of, indexed at 40 ticks.
			demo_t indexed{ };
			copy_text( indexed.m_file, file );
			copy_text( indexed.m_map, "sp_a1_intro3" );
			indexed.m_ticks = 40;
			store.record_demo( indexed );

			// the PB.
			attempt_t pb{ };
			copy_text( pb.m_map, "sp_a1_intro3" );
			copy_text( pb.m_category, timer::cm_category );
			pb.m_result = attempt_result_t::finished;
			pb.m_ticks  = 48;
			const split_t pb_splits[]{ { "Door", 25 }, { "Exit", 35 } };
			store.record_attempt( pb, pb_splits, 2 );
			store.close( );

			return store.open( user_data.c_str( ) );
		}

		// the watched demo's splits come at the recorded times, back and ahead with a seek.
		bool recorded_splits_played( ) {
			// one of the player's own demos, from an attempt indexed at 40 ticks.
			const TempFolder  folder{ "demos_watched_recorded" };
			const std::string user_data = folder.path( );
			const std::string demos     = user_data + "/demos";
			const std::string file      = "sp_a1_intro3_20261214-100000_0-66.dem";

			if( !write_recorded_run( user_data, file ) )
				return false;

			Store store;

			if( !store.open( user_data.c_str( ) ) )
				return false;

			// a timer and the watcher on it.
			Events            events;
			timer::Timer      timer;
			demos::WatchedRun watched;

			if( !timer.install( { &events, &store, nullptr } ) ||
			    !watched.install( { &timer, &store, demos, user_data } ) )
				return false;

			const bool armed = watched.watch( ( demos + "/" + file ).c_str( ) ) && timer.watching( ) &&
			                   timer.pb_ticks( ) == 48;
			watched.flush( );

			// playback: the first tick is the run's 11th (test_watched_run); the
			// splits come at the recorded times with their deltas, a seek back
			// takes them back and one ahead again.
			demo_playback_t playback{ events };
			playback.start( "sp_a1_intro3" );
			playback.play( 500 );
			playback.play( 515 );
			const bool door = timer.split_count( ) == 1 &&
			                  std::strcmp( timer.splits( )[ 0 ].m_split.m_name, "Door" ) == 0 &&
			                  timer.splits( )[ 0 ].m_split.m_ticks == 21 && timer.splits( )[ 0 ].m_pb_delta == -4;
			playback.play( 503 );
			const bool back = timer.split_count( ) == 0;
			playback.play( 540 );
			const bool done = timer.state( ) == timer::timer_state_t::finished && timer.split_count( ) == 2 &&
			                  std::strcmp( timer.splits( )[ 1 ].m_split.m_name, "Exit" ) == 0 &&
			                  timer.splits( )[ 1 ].m_split.m_ticks == 31 && timer.splits( )[ 1 ].m_pb_delta == -4;
			watched.remove( );
			timer.remove( );

			if( !( armed && door && back && done ) )
				std::printf( "  armed=%d door=%d back=%d done=%d splits=%u\n", armed, door, back, done,
				             static_cast< unsigned >( timer.split_count( ) ) );

			return armed && door && back && done;
		}

		// a watched demo's splits are the ones written into it as it recorded, whatever the split set: here the
		// set splits on an entity no replay from positions can judge.
		bool test_watched_recorded_splits( ) {
			return splits_parsed( ) && recorded_splits_played( );
		}

		// a board run's demo without the client's stamps (a SAR demo) gets its splits from the boards' segments,
		// entity rules included, in single player and coop; a demo the board doesn't know still replays.
		struct board_run_t {
			std::string                           m_path;
			std::int32_t                          m_ticks;
			std::vector< leaderboard::segment_t > m_segments;
		};

		std::int32_t board_run( void* context, const char* path, std::vector< leaderboard::segment_t >& segments ) {
			const auto* run = static_cast< const board_run_t* >( context );
			segments.clear( );

			if( run->m_path != path )
				return no_time;

			segments = run->m_segments;
			return run->m_ticks;
		}

		// a board's split set for a map: a start on load, then these rules.
		bool write_board_set( const std::string& user_data, const char* map, const std::string& rules ) {
			const std::string path = triggers::user_path( user_data.c_str( ), map );
			std::error_code   error;
			fs::create_directories( fs::u8path( path ).parent_path( ), error );

			return write_file( path,
			                   std::string{ R"({ "version": 1, "name": "Board", "maps": [ ")" } + map +
			                       R"(" ], "rules": [ { "name": "Start", "kind": "load", "action": "force_start" }, )" +
			                       rules + " ] }" );
		}

		// the split sets the boards' segments are matched to, in single player and coop.
		bool write_board_sets( const std::string& user_data ) {
			const auto set = [ & ]( const char* map, const std::string& rules ) {
				return write_board_set( user_data, map, rules );
			};

			const bool sets =
			    set(
			        "sp_a1_intro3",
			        R"({ "name": "Door", "kind": "entity", "target_name": "door", "input": "Open" }, { "name": "Exit", "kind": "entity", "target_name": "exit", "input": "Trigger" })" ) &&
			    set(
			        "mp_coop_doors",
			        R"({ "name": "Ground Blue", "kind": "zone", "center": [ 0, 0, -1000 ], "size": [ 64, 64, 64 ], "angle": 0, "player": 0 },)"
			        R"( { "name": "Ground Orange", "kind": "zone", "center": [ 0, 0, -1000 ], "size": [ 64, 64, 64 ], "angle": 0, "player": 1 },)"
			        R"( { "name": "Portal", "kind": "entity", "target_name": "portal", "input": "Open" })" );

			return sets;
		}

		// a single player SAR demo of 30 ticks, and a coop one whose packets
		// carry the server's ticks 1000 to 1299: the run of 290 ends with it.
		bool write_board_demos( const std::string& solo_path, const std::string& unknown,
		                        const std::string& coop_path ) {
			std::vector< std::uint8_t > solo = demo_bytes( "sp_a1_intro3", 30 );

			for( std::int32_t tick = 0; tick < 30; ++tick )
				add_packet( solo, 2, tick, { static_cast< float >( tick ) * 10.0f, 0.0f, 0.0f }, 0 );

			add_frame( solo, 7, 30 );
			std::vector< std::uint8_t > coop = demo_bytes( "mp_coop_doors", 300 );
			add_player( coop, 0, 2 );

			for( std::int32_t tick = 0; tick < 300; ++tick )
				add_server_packet( coop, tick, static_cast< std::uint32_t >( 1000 + tick ), { 500.0f, 0.0f, 0.0f } );

			add_frame( coop, 7, 300 );

			return write_file( solo_path, std::string( solo.begin( ), solo.end( ) ) ) &&
			       write_file( unknown, std::string( solo.begin( ), solo.end( ) ) ) &&
			       write_file( coop_path, std::string( coop.begin( ), coop.end( ) ) );
		}

		// stores a finished challenge mode attempt with its splits.
		void record_pb( Store& store, const char* map, std::int32_t ticks, const split_t* splits, std::size_t count ) {
			attempt_t attempt{ };
			copy_text( attempt.m_map, map );
			copy_text( attempt.m_category, timer::cm_category );
			attempt.m_result = attempt_result_t::finished;
			attempt.m_ticks  = ticks;
			store.record_attempt( attempt, splits, count );
		}

		// the PBs the deltas are against.
		bool write_board_pbs( const std::string& user_data ) {
			Store store;

			if( !store.open( user_data.c_str( ) ) )
				return false;

			const split_t solo_pb[]{ { "Door", 25 }, { "Exit", 35 } };
			const split_t coop_pb[]{ { "Ground Blue", 141 }, { "Ground Orange", 149 }, { "Portal", 241 } };
			record_pb( store, "sp_a1_intro3", 48, solo_pb, 2 );
			record_pb( store, "mp_coop_doors", 300, coop_pb, 3 );
			store.close( );

			return true;
		}

		// single player: the run's 40 ticks end with the demo's 30, so its
		// first tick is the run's 11th; Door at 21, Exit at 31, both 4 ahead.
		bool board_solo_replayed( timer::Timer& timer, demos::WatchedRun& watched, demo_playback_t& playback,
		                          const std::string& solo_path, const std::string& unknown ) {
			playback.start( "sp_a1_intro3" );
			const bool solo_armed = watched.watch( solo_path.c_str( ) ) && timer.watching( );
			watched.flush( );
			playback.play( 500 );
			playback.play( 515 );
			const bool door = timer.split_count( ) == 1 &&
			                  std::strcmp( timer.splits( )[ 0 ].m_split.m_name, "Door" ) == 0 &&
			                  timer.splits( )[ 0 ].m_split.m_ticks == 21 && timer.splits( )[ 0 ].m_pb_delta == -4;
			playback.play( 540 );
			const bool exit = timer.split_count( ) == 2 &&
			                  std::strcmp( timer.splits( )[ 1 ].m_split.m_name, "Exit" ) == 0 &&
			                  timer.splits( )[ 1 ].m_split.m_ticks == 31 && timer.splits( )[ 1 ].m_pb_delta == -4;

			// a demo outside the demo folder the boards don't know (a fullgame
			// run's from speedrun.com): no challenge mode run is watched.
			const bool other = !watched.watch( unknown.c_str( ) ) && !timer.watching( );

			if( !( solo_armed && door && exit && other ) )
				std::printf( "  solo_armed=%d door=%d exit=%d other=%d splits=%u\n", solo_armed, door, exit, other,
				             static_cast< unsigned >( timer.split_count( ) ) );

			return solo_armed && door && exit && other;
		}

		// coop: each player's ground split under the segments' older names; Orange lands first, both ahead of the PB.
		bool board_coop_replayed( timer::Timer& timer, demos::WatchedRun& watched, demo_playback_t& playback,
		                          const std::string& coop_path ) {
			playback.start( "mp_coop_doors" );
			const bool coop_armed = watched.watch( coop_path.c_str( ) ) && timer.watching( );
			watched.flush( );
			playback.play( 1009 );
			playback.play( 1009 + 130 );
			timer::row_players_t ground{ };
			timer.players( "Ground", ground );
			const bool half = timer.split_count( ) == 1 &&
			                  std::strcmp( ground.m_players[ 1 ].m_split, "Ground Orange" ) == 0 &&
			                  ground.m_players[ 1 ].m_ticks == 120 && ground.m_players[ 1 ].m_compare == 149 &&
			                  ground.m_players[ 0 ].m_ticks == no_time;
			playback.play( 1009 + 240 );
			timer.players( "Ground", ground );
			const bool portal = timer.split_count( ) == 3 &&
			                    std::strcmp( timer.splits( )[ 2 ].m_split.m_name, "Portal" ) == 0 &&
			                    timer.splits( )[ 2 ].m_split.m_ticks == 230 && timer.splits( )[ 2 ].m_pb_delta == -11 &&
			                    ground.m_players[ 0 ].m_ticks == 139 && ground.m_players[ 0 ].m_compare == 141;

			// p2sr_compare's line of them: each player's time and delta.
			char       rows[ 256 ];
			const bool printed = timer::format_player_rows( timer, rows, sizeof( rows ) ) > 0 &&
			                     std::strstr( rows, "players Ground: Blue 2.31 (-0.04) Orange 2.00 (-0.48)" ) !=
			                         nullptr;

			if( !( coop_armed && half && portal && printed ) )
				std::printf( "  coop_armed=%d half=%d portal=%d printed=%d (%s) splits=%u\n", coop_armed, half, portal,
				             printed, rows, static_cast< unsigned >( timer.split_count( ) ) );

			return coop_armed && half && portal && printed;
		}

		// a board run's demo without the client's stamps gets its splits from the boards' segments.
		bool test_watched_board_segments( ) {
			// the folders the demos are in.
			const TempFolder  folder{ "demos_watched_board" };
			const std::string user_data = folder.path( );
			const std::string demos     = user_data + "/demos";
			const std::string cache     = user_data + "/demo_cache";
			std::error_code   error;
			fs::create_directories( fs::u8path( demos ), error );
			fs::create_directories( fs::u8path( cache ), error );

			// split sets, demos and PBs.
			const std::string solo_path = cache + "/board_1.dem";
			const std::string coop_path = cache + "/board_2.dem";
			const std::string unknown   = cache + "/board_3.dem";

			if( !write_board_sets( user_data ) || !write_board_demos( solo_path, unknown, coop_path ) ||
			    !write_board_pbs( user_data ) )
				return false;

			Store store;

			if( !store.open( user_data.c_str( ) ) )
				return false;

			// the watcher asks the board about the single player run first.
			board_run_t  run{ solo_path, 40, { { "Board - Door", 21 }, { "Board - Exit", 10 }, { "Board - End", 9 } } };
			Events       events;
			timer::Timer timer;
			demos::WatchedRun watched;

			if( !timer.install( { &events, &store, nullptr } ) ||
			    !watched.install( { &timer, &store, demos, user_data, nullptr, &board_run, &run } ) )
				return false;

			demo_playback_t playback{ events };
			const bool      solo = board_solo_replayed( timer, watched, playback, solo_path, unknown );

			// then the board holds the coop run.
			run             = { coop_path,
			                    290,
			                    { { "Doors - Ground O", 120 },
			                      { "Doors - Ground B", 19 },
			                      { "Doors - Portal", 91 },
			                      { "Doors - End", 60 } } };
			const bool coop = board_coop_replayed( timer, watched, playback, coop_path );
			watched.remove( );
			timer.remove( );

			return solo && coop;
		}

		// is the message exactly these bytes?
		bool message_is( const demos::stamp::MessageWriter& message, const std::uint8_t* bytes, std::size_t size ) {
			return message.size( ) == size && std::memcmp( message.data( ), bytes, size ) == 0;
		}

		// do messages have the envelope and SAR's layouts, and refuse what doesn't fit?
		bool stamp_layouts( ) {
			namespace stamp = demos::stamp;

			// the envelope (0x15, the name, the format version), then the
			// client's type and SAR's layouts: little-endian fields and
			// terminated text.
			const auto         variable = stamp::variable( "a", "1" );
			const std::uint8_t variable_bytes[]{ 0x15, 4, 'P', '2', 'S', 'R', 1, 0x02, 'a', 0, '1', 0 };
			const auto         time = stamp::timestamp( 1700000000 );  // 2023-11-14 22:13:20
			const std::uint8_t time_bytes[]{ 0x15, 4, 'P', '2', 'S', 'R', 1, 0x0b, 0xe7, 0x07, 10, 14, 22, 13, 20 };
			const auto         sum = stamp::file_checksum( 0x01020304u, "x" );
			const std::uint8_t sum_bytes[]{ 0x15, 4, 'P', '2', 'S', 'R', 1, 0x0c, 4, 3, 2, 1, 'x', 0 };
			const auto         mod = stamp::plugin_data( "Ghost", 7 );
			const std::uint8_t mod_bytes[]{ 0x15, 5, 'G', 'h', 'o', 's', 't', 7 };

			const bool layouts = message_is( variable, variable_bytes, sizeof( variable_bytes ) ) &&
			                     message_is( time, time_bytes, sizeof( time_bytes ) ) &&
			                     message_is( sum, sum_bytes, sizeof( sum_bytes ) ) &&
			                     message_is( mod, mod_bytes, sizeof( mod_bytes ) );

			// a message that doesn't fit isn't written.
			const std::string long_value( stamp::max_message, 'x' );
			const bool        overflow = !stamp::variable( "a", long_value.c_str( ) ).ok( ) && variable.ok( );

			// names: 1 to 16 printable ASCII bytes.
			const bool names = stamp::valid_name( "P2SR" ) && stamp::valid_name( "0123456789abcdef" ) &&
			                   !stamp::valid_name( "" ) && !stamp::valid_name( "0123456789abcdefg" ) &&
			                   !stamp::valid_name( "a b" ) && !stamp::valid_name( "a\x7f" ) &&
			                   !stamp::valid_name( nullptr );

			if( !( layouts && overflow && names ) )
				std::printf( "  layouts=%d overflow=%d names=%d\n", layouts, overflow, names );

			return layouts && overflow && names;
		}

		// does a long record split into messages that read back as one?
		bool stamp_record_splits( ) {
			namespace stamp = demos::stamp;

			// a record too long for one message goes on in more, each within
			// the limit, the first a record and the rest its continuation.
			std::vector< stamp::plugin_entry_t > many;

			for( int index = 0; index < 60; ++index )
				many.push_back( test_entry( stamp::kind_first_party, "",
				                            "bin/" + std::string( 40, 'm' ) + std::to_string( index ) + ".dll",
				                            static_cast< std::uint8_t >( index ) ) );

			const std::vector< stamp::MessageWriter > split = stamp::record( many );
			bool                                      fits  = split.size( ) > 1;

			for( std::size_t index = 0; index < split.size( ); ++index )
				fits = fits && split[ index ].ok( ) && split[ index ].size( ) <= stamp::max_message &&
				       split[ index ].data( )[ 7 ] == ( index == 0 ? 0x00 : 0x01 );

			std::vector< std::uint8_t > demo = demo_bytes( "sp_a1_intro3", 10 );

			for( const stamp::MessageWriter& message : split )
				add_message( demo, 2, message );

			add_frame( demo, 7, 10 );
			stamp::report_t report;
			stamp::read( demo.data( ), demo.size( ), report );
			const bool joined = report.m_records.size( ) == 1 && report.m_records[ 0 ].m_entries == many;

			if( !( fits && joined ) )
				std::printf( "  fits=%d (%u) joined=%d\n", fits, static_cast< unsigned >( split.size( ) ), joined );

			return fits && joined;
		}

		// message layouts, names, a record over several messages and the timer's text.
		bool test_stamp_messages( ) {
			namespace stamp = demos::stamp;

			if( !stamp_layouts( ) || !stamp_record_splits( ) )
				return false;

			char text[ 96 ]{ };
			stamp::timer_text( text, sizeof( text ), "split", 1700000000123, "cm 0 30 30 Door" );
			const bool timer = text_is( text, "split 2023-11-14 22:13:20.123 UTC cm 0 30 30 Door" );

			return timer;
		}

		// flips the case of the first letter of text where it is in bytes.
		void flip_text( std::vector< std::uint8_t >& bytes, const char* text ) {
			const auto found = std::search( bytes.begin( ), bytes.end( ), text, text + std::strlen( text ) );

			if( found != bytes.end( ) )
				*found ^= 0x20;
		}

		// a report's lines, each kept in the list context points at.
		void collect_line( void* context, const char* line ) {
			static_cast< std::vector< std::string >* >( context )->push_back( line );
		}

		// a report's lines, joined into the text context points at.
		void append_line( void* context, const char* line ) {
			*static_cast< std::string* >( context ) += std::string( line ) + "\n";
		}

		// does the demo, stamped and then changed, fail the format's checks?
		bool breaks_format( const std::vector< std::uint8_t >& bytes ) {
			demos::stamp::report_t broken;
			demos::stamp::read( bytes.data( ), bytes.size( ), broken, test_keys( ) );

			return !demos::stamp::valid( broken ) && !broken.m_problems.empty( );
		}

		// the plugin demo with one more message before its stop, sealed again.
		std::vector< std::uint8_t > with_message( std::int32_t tick, const std::uint8_t* bytes, std::size_t size,
		                                          std::int32_t callback ) {
			std::vector< std::uint8_t > edited = plugin_demo( );
			edited.resize( edited.size( ) - 6 );  // the stop
			add_custom( edited, tick, bytes, size, callback );
			add_frame( edited, 7, 60 );

			return sealed( edited, test_record( ), test_release_key( ) );
		}

		// does everything the plugin demo holds read back from its sealed copy?
		bool sealed_entries_read( const demos::stamp::report_t& report, bool read ) {
			namespace stamp    = demos::stamp;
			const auto* cheats = stamp::find( report, stamp::message_variable, "sv_cheats" );

			const bool entries = read && stamp::valid( report ) && report.m_signed == stamp::signed_t::release &&
			                     report.m_client_crc == 0xc0ffee00u && report.m_summary == test_record( ) &&
			                     report.m_records.size( ) == 1 && report.m_records[ 0 ].m_tick == 5 &&
			                     report.m_entries.size( ) == 9 && report.m_legacy == 0 && cheats &&
			                     cheats->m_value == "1" && cheats->m_change && !report.m_entries[ 3 ].m_change &&
			                     report.m_entries[ 0 ].m_value == "2023-11-14 22:13:20 UTC" &&
			                     report.m_entries[ 1 ].m_value == "test (release build), binaries c0ffee00" &&
			                     report.m_entries[ 4 ].m_name == "portal2/scripts/vscripts/a.nut" &&
			                     report.m_entries[ 4 ].m_value == "1234abcd" &&
			                     report.m_entries.back( ).m_value == "Door 30, finish 20; total 50 ticks" &&
			                     report.m_plugin_data.size( ) == 1 && report.m_plugin_data[ 0 ].m_name == "Ghost" &&
			                     report.m_plugin_data[ 0 ].m_version == 3 &&
			                     report.m_plugin_data[ 0 ].m_data.size( ) == 3;
			if( !entries )
				std::printf( "  entries: %u, %u problems %s\n", static_cast< unsigned >( report.m_entries.size( ) ),
				             static_cast< unsigned >( report.m_problems.size( ) ),
				             report.m_problems.empty( ) ? "" : report.m_problems[ 0 ].c_str( ) );

			return entries;
		}

		// is a development signature told apart, and an untrusted release one refused?
		bool development_signatures( const std::vector< std::uint8_t >& release ) {
			namespace stamp                        = demos::stamp;
			namespace signature                    = demos::signature;
			const auto                        keys = test_keys( );
			const std::vector< std::uint8_t > demo = plugin_demo( );

			// a development key's signature is a development build's, under
			// the build's own keys too; a release one the keys don't trust isn't valid.
			const std::vector< std::uint8_t > development =
			    sealed( demo, test_record( ), { signature::development_seed( ), signature::key_kind_t::development } );
			stamp::report_t developed, developed_here, untrusted;
			stamp::read( development.data( ), development.size( ), developed, keys );
			stamp::read( development.data( ), development.size( ), developed_here );
			stamp::read( release.data( ), release.size( ), untrusted, { { }, false, keys.m_development } );
			const bool dev = developed.m_signed == stamp::signed_t::development &&
			                 developed_here.m_signed == stamp::signed_t::development && stamp::valid( developed ) &&
			                 untrusted.m_signed == stamp::signed_t::invalid && !stamp::valid( untrusted );

			if( !dev )
				std::printf( "  dev=%d\n", dev );

			return dev;
		}

		// does one changed byte anywhere fail the signature?
		bool every_byte_signed( const std::vector< std::uint8_t >& release ) {
			namespace stamp = demos::stamp;
			const auto keys = test_keys( );

			// flip one byte at a time, in the header, frames, block and signature.
			std::size_t passed = 0;

			for( std::size_t at = 0; at < release.size( ); ++at ) {
				std::vector< std::uint8_t > edited = release;
				edited[ at ] ^= 0x20;
				stamp::report_t changed;
				stamp::read( edited.data( ), edited.size( ), changed, keys );
				passed += changed.m_signed == stamp::signed_t::release || stamp::valid( changed ) ? 1 : 0;
			}

			if( passed != 0 )
				std::printf( "  passed=%u\n", static_cast< unsigned >( passed ) );

			return passed == 0;
		}

		// is each way of breaking the format reported, and nothing else?
		bool format_breaks_refused( const std::vector< std::uint8_t >& release ) {
			namespace stamp                        = demos::stamp;
			const auto                        keys = test_keys( );
			const std::vector< std::uint8_t > demo = plugin_demo( );

			// what breaks the format: bytes after the signature, a second or no signature, a record the summary
			// leaves out, data no record lists, SAR's older messages, another callback, data at a negative tick.
			std::vector< std::uint8_t > appended = release;
			appended.push_back( 0 );
			const std::vector< stamp::plugin_entry_t > record   = test_record( );
			stamp::MessageWriter                       stranger = stamp::plugin_data( "Stranger", 1 );
			stranger.byte( 9 );
			const auto         ours = stamp::variable( "a", "1" );
			const std::uint8_t legacy[]{ 0x02, 'a', 0, '1', 0 };
			const auto         sar_demo = with_message( 50, legacy, sizeof( legacy ), 0 );
			stamp::report_t    sar;
			stamp::read( sar_demo.data( ), sar_demo.size( ), sar, keys );
			const bool breaks = breaks_format( appended ) &&
			                    breaks_format( sealed( release, record, test_release_key( ) ) ) &&
			                    breaks_format( demo ) &&
			                    breaks_format( sealed( demo, { record[ 0 ], record[ 2 ] }, test_release_key( ) ) ) &&
			                    breaks_format( with_message( 50, stranger.data( ), stranger.size( ), 0 ) ) &&
			                    breaks_format( sar_demo ) && sar.m_legacy == 1 &&
			                    breaks_format( with_message( 50, ours.data( ), ours.size( ), 1 ) ) &&
			                    breaks_format( with_message( -1, ours.data( ), ours.size( ), 0 ) ) &&
			                    !breaks_format( with_message( 55, ours.data( ), ours.size( ), 0 ) );

			if( !breaks )
				std::printf( "  breaks=%d\n", breaks );

			return breaks;
		}

		// does sealing a file on disk sign it with the build's key, once?
		bool seals_a_file( const demos::stamp::report_t& report ) {
			namespace stamp                                   = demos::stamp;
			namespace signature                               = demos::signature;
			const std::vector< std::uint8_t >          demo   = plugin_demo( );
			const std::vector< stamp::plugin_entry_t > record = test_record( );

			// seal the file, try again, and read it back.
			const TempFolder  folder{ "stamps" };
			const std::string path = folder.file( "run.dem" );
			stamp::report_t   from_file;
			const auto        build_signed = signature::release_build( ) ? stamp::signed_t::release
			                                                             : stamp::signed_t::development;
			const bool        file         = write_file( path, std::string( demo.begin( ), demo.end( ) ) ) &&
			                  stamp::seal_file( path, record, 0xc0ffee00u ) &&
			                  !stamp::seal_file( path, record, 0xc0ffee00u ) && stamp::read_file( path, from_file ) &&
			                  stamp::valid( from_file ) && from_file.m_signed == build_signed &&
			                  from_file.m_entries.size( ) == report.m_entries.size( );

			if( !file )
				std::printf( "  file=%d\n", file );

			return file;
		}

		// do the card and p2sr_demo_verify say what each demo is?
		bool shows_stamps( const std::vector< std::uint8_t >& release, const demos::stamp::report_t& report ) {
			namespace stamp                        = demos::stamp;
			const auto                        keys = test_keys( );
			const std::vector< std::uint8_t > demo = plugin_demo( );
			const std::vector< std::uint8_t > development =
			    sealed( demo, test_record( ),
			            { demos::signature::development_seed( ), demos::signature::key_kind_t::development } );
			stamp::report_t developed;
			stamp::read( development.data( ), development.size( ), developed, keys );

			// summaries of a development, a release and an unsigned demo.
			demos::stamp_summary_t summary{ }, release_summary{ }, unsigned_summary{ };
			demos::summarize( developed, summary, 1.0f / 60.0f );
			demos::summarize( report, release_summary, 1.0f / 60.0f );
			stamp::report_t unsigned_report;
			stamp::read( demo.data( ), demo.size( ), unsigned_report, keys );
			demos::summarize( unsigned_report, unsigned_summary, 1.0f / 60.0f );

			// the lines for one edited after signing.
			std::vector< std::uint8_t > edited = release;
			flip_text( edited, "sv_cheats" );
			stamp::report_t edited_report;
			stamp::read( edited.data( ), edited.size( ), edited_report, keys );
			std::vector< std::string > lines;
			demos::print_report( edited_report, &collect_line, &lines );

			const bool shown =
			    text_is( summary.m_signature, "Development build" ) && summary.m_signed == 2 &&
			    text_is( release_summary.m_signature, "Valid (release build)" ) && release_summary.m_signed == 3 &&
			    release_summary.m_verdict == static_cast< std::int32_t >( demos::stamp_verdict_t::valid ) &&
			    text_is( release_summary.m_plugins, "3 recorded" ) &&
			    text_is( release_summary.m_client, "test \xC2\xB7 Run mode \xC2\xB7 Allowed" ) &&
			    text_is( release_summary.m_settings, "1 at the start \xC2\xB7 1 changes" ) &&
			    text_is( release_summary.m_files, "1 checked" ) &&
			    text_is( release_summary.m_timer, "Finished 0.83 \xC2\xB7 0 splits \xC2\xB7 1 pauses" ) &&
			    unsigned_summary.m_verdict == static_cast< std::int32_t >( demos::stamp_verdict_t::modified ) &&
			    text_is( unsigned_summary.m_plugins, "Not signed" ) && !lines.empty( ) &&
			    lines[ 0 ] == "signature: invalid (edited after signing), client binaries c0ffee00" &&
			    text_is( demos::signature_text( stamp::signed_t::missing ), "Missing" );

			if( !shown )
				std::printf( "  shown=%d (%s | %s | %s)\n", shown, release_summary.m_client, release_summary.m_settings,
				             lines.empty( ) ? "" : lines[ 0 ].c_str( ) );

			return shown;
		}

		// a sealed demo reads back whole, any change to it shows, and each report says so.
		bool test_stamp_reading( ) {
			const std::vector< std::uint8_t > release = sealed( plugin_demo( ), test_record( ), test_release_key( ) );

			// read the sealed demo as a verifier does.
			demos::stamp::report_t report;
			const bool             read = demos::stamp::read( release.data( ), release.size( ), report, test_keys( ) );

			// everything is there, whoever signed, and no change gets past.
			return sealed_entries_read( report, read ) && development_signatures( release ) &&
			       every_byte_signed( release ) && format_breaks_refused( release ) && seals_a_file( report ) &&
			       shows_stamps( release, report );
		}

		// a library the client couldn't hash stays in the record and the
		// summary with a zero hash, its reason beside it; the signature holds
		// and the demo follows the format, and every report lists each one.
		bool test_stamp_missing_hashes( ) {
			namespace stamp                             = demos::stamp;
			std::vector< stamp::plugin_entry_t > record = test_record( );
			record[ 2 ].m_hash                          = { };
			record.push_back( test_entry( stamp::kind_registered, "", "dxvk/dxvk_d3d9.dll", 0 ) );

			// a demo with that record and why one hash is missing, sealed.
			std::vector< std::uint8_t > bytes = demo_bytes( "sp_a1_intro3", 20 );
			add_packet( bytes, 2, 1, { }, 4 );

			for( const stamp::MessageWriter& message : stamp::record( record ) )
				add_message( bytes, 5, message );

			add_message( bytes, 5, stamp::hash_missing( "bin/engine.dll", "the file couldn't be read" ) );
			add_frame( bytes, 7, 20 );
			const std::vector< std::uint8_t > demo = sealed( bytes, record, test_release_key( ) );

			// read it: valid, with both listed.
			stamp::report_t report;
			stamp::read( demo.data( ), demo.size( ), report, test_keys( ) );
			const std::vector< stamp::missing_hash_t > missing = stamp::missing_hashes( report );
			const bool read = stamp::valid( report ) && report.m_signed == stamp::signed_t::release &&
			                  missing.size( ) == 2 && missing[ 0 ].m_entry.m_file == "bin/engine.dll" &&
			                  missing[ 0 ].m_reason == "the file couldn't be read" &&
			                  missing[ 1 ].m_entry.m_file == "dxvk/dxvk_d3d9.dll" &&
			                  missing[ 1 ].m_reason == "no reason recorded" && stamp::hash_available( record[ 0 ] );

			// the card and the report say which.
			demos::stamp_summary_t summary{ };
			demos::summarize( report, summary, 1.0f / 60.0f );
			std::vector< std::string > lines;
			demos::print_report( report, &collect_line, &lines );
			const auto has = [ & ]( const char* line ) {
				return std::find( lines.begin( ), lines.end( ), line ) != lines.end( );
			};

			const bool shown = text_is( summary.m_plugins, "4 recorded \xC2\xB7 2 without a hash" ) &&
			                   has( "library verification: INCOMPLETE" ) &&
			                   has( "signed library: first-party bin/engine.dll hash unavailable" ) &&
			                   has( "hash unavailable: first-party bin/engine.dll: the file couldn't be read" ) &&
			                   has( "hash unavailable: registered dxvk/dxvk_d3d9.dll: no reason recorded" );

			// every hash there: complete.
			stamp::report_t whole;
			const auto      release = sealed( plugin_demo( ), test_record( ), test_release_key( ) );
			stamp::read( release.data( ), release.size( ), whole, test_keys( ) );
			lines.clear( );
			demos::print_report( whole, &collect_line, &lines );
			const bool complete = stamp::missing_hashes( whole ).empty( ) && has( "library verification: complete" );

			if( !( read && shown && complete ) )
				std::printf( "  read=%d (%u missing, %u problems) shown=%d (%s) complete=%d\n", read,
				             static_cast< unsigned >( missing.size( ) ),
				             static_cast< unsigned >( report.m_problems.size( ) ), shown, summary.m_plugins, complete );

			return read && shown && complete;
		}

		bool test_stamp_signature_keys( ) {
			namespace signature = demos::signature;

			// the build's release key, when it has one, is the committed one.
			// RFC 8032's second Ed25519 test: the keys openssl makes, which
			// docs/releasing.md has the maintainer make, are the same.
			signature::seed_t       rfc_seed{ };
			signature::public_key_t rfc_public{ };
			signature::signature_t  rfc_signature{ };
			const std::uint8_t      rfc_message = 0x72;
			const bool rfc = parse_hex( "4ccd089b28ff96da9db6c346ec114e0f5b8a319f35aba624da8cf6ed4fb8a6fb", 64,
			                            rfc_seed.data( ), 32 ) &&
			                 parse_hex( "3d4017c3e843895a92b70aa74d1b7ebc9c982ccf2ec4968cc0cd55f12af4660c", 64,
			                            rfc_public.data( ), 32 ) &&
			                 parse_hex( "92a009a9f0d4cab8720e820b5f642540a2b27b5416503f8fb3762223ebdb69da085ac1e43e1599"
			                            "6e458f3613d0f11d8c387b2eaeb4302aeeb00d291612bb0c00",
			                            128, rfc_signature.data( ), 64 ) &&
			                 signature::public_key( rfc_seed ) == rfc_public &&
			                 signature::sign( rfc_seed, &rfc_message, 1 ) == rfc_signature;
			const bool matches = signature::release_key_matches( ) && rfc &&
			                     signature::release_build( ) ==
			                         ( signature::build_key( ).m_kind == signature::key_kind_t::release );

			if( !matches )
				std::printf( "  matches=%d rfc=%d\n", matches, rfc );

			return matches;
		}

		// which of the game's files a run records.
		bool run_files_picked( ) {
			const bool picked = demos::run_file( "C:/P2/portal2/scripts/vscripts/mapspawn.nut" ) &&
			                    demos::run_file( "C:/P2/portal2/scripts/talker/glados.txt" ) &&
			                    demos::run_file( "C:/P2/portal2/pak01_dir.vpk" ) &&
			                    demos::run_file( "C:/P2/portal2_dlc2/pak01_dir.vpk" ) &&
			                    demos::run_file( "C:/P2/portal2_dlc3/pak01_dir.vpk" ) &&
			                    demos::run_file( "C:/P2/portal2_dlc3/pak01_000.vpk" );
			const bool left = !demos::run_file( "C:/P2/portal2/pak01_000.vpk" ) &&
			                  !demos::run_file( "C:/P2/portal2_dlc1/pak01_000.vpk" ) &&
			                  !demos::run_file( "C:/P2/portal2/maps/sp_a1_intro1.bsp" ) &&
			                  !demos::run_file( "C:/P2/portal2/cfg/config.cfg" );

			// found under the game folder's portal2* folders, relative to it, with '/'.
			const TempFolder folder{ "run_files" };
			std::error_code  error;
			fs::create_directories( fs::u8path( folder.file( "portal2/scripts/vscripts" ) ), error );
			fs::create_directories( fs::u8path( folder.file( "bin" ) ), error );
			const bool written = write_file( folder.file( "portal2/scripts/vscripts/a.nut" ), "x" ) &&
			                     write_file( folder.file( "portal2/pak01_dir.vpk" ), "x" ) &&
			                     write_file( folder.file( "bin/b.nut" ), "x" ) &&
			                     write_file( folder.file( "portal2/readme.txt" ), "x" );
			const std::vector< std::string > files = demos::run_files( folder.path( ) );
			const bool found = written && files.size( ) == 2 && files[ 0 ] == "portal2/pak01_dir.vpk" &&
			                   files[ 1 ] == "portal2/scripts/vscripts/a.nut";

			if( !( picked && left && found ) )
				std::printf( "  picked=%d left=%d found=%d (%u)\n", picked, left, found,
				             static_cast< unsigned >( files.size( ) ) );

			return picked && left && found;
		}

		// where a loaded library goes in the record.
		bool libraries_classified( ) {
			namespace stamp = demos::stamp;
			demos::classify_t where;
			where.m_client_library                 = demos::fold_path( "C:\\P2SR\\p2sr_core.dll" );
			where.m_game_root                      = demos::fold_path( "C:/Games/Portal 2" );
			where.m_mods                           = { demos::fold_path( "C:/Users/a/P2SR/mods/ghost/ghost.dll" ) };
			where.m_names[ where.m_mods.front( ) ] = "Ghost";
			demos::stamp_module_t client{ }, mod{ }, game{ }, plugin{ }, other{ }, dxvk{ };
			const bool            classified =
			    demos::classify( where, "c:/p2sr/P2SR_core.dll", false, client ) &&
			    client.m_kind == stamp::kind_registered && client.m_name == stamp::client_name &&
			    client.m_file == "P2SR_core.dll" &&
			    demos::classify( where, "C:\\Users\\a\\P2SR\\mods\\ghost\\ghost.dll", false, mod ) &&
			    mod.m_kind == stamp::kind_registered && mod.m_name == "Ghost" &&
			    demos::classify( where, "C:\\Games\\Portal 2\\portal2\\bin\\server.dll", false, game ) &&
			    game.m_kind == stamp::kind_first_party && game.m_file == "portal2/bin/server.dll" &&
			    game.m_name.empty( ) &&
			    demos::classify( where, "C:\\Games\\Portal 2\\portal2\\addons\\sar.dll", true, plugin ) &&
			    plugin.m_kind == stamp::kind_server_plugin && plugin.m_file == "sar.dll" &&
			    !demos::classify( where, "C:\\Windows\\System32\\kernel32.dll", false, other ) &&
			    !demos::classify( where, "C:/Games/Portal 2 Other/bin/engine.dll", false, other ) &&
			    demos::classify( where, "C:\\P2SR\\dxvk\\dxvk_d3d9.dll", false, dxvk ) &&
			    dxvk.m_kind == stamp::kind_registered && dxvk.m_name.empty( ) && dxvk.m_file == "dxvk/dxvk_d3d9.dll" &&
			    !demos::classify( where, "C:/P2SR Other/dxvk_d3d9.dll", false, other ) &&
			    !demos::classify( where, "C:\\Windows\\System32\\vulkan-1.dll", false, other );

			if( !classified )
				std::printf( "  classified=%d\n", classified );

			return classified;
		}

		// the files and loaded libraries a demo's record lists.
		bool test_stamp_files( ) {
			return run_files_picked( ) && libraries_classified( );
		}

		// what the stamps write, kept as the frames of one demo file at a time.
		class FakeSink final : public demos::StampSink {
		public:
			bool ready( ) override {
				return m_takes;
			}

			bool write( const void* data, std::size_t size ) override {
				add_custom( m_bytes, m_tick, static_cast< const std::uint8_t* >( data ), size );
				++m_writes;

				return true;
			}

			void visit_variables( variable_fn_t visit, void* context ) override {
				visit( context, "sv_cheats", "0" );
				visit( context, "fps_max", "300" );
			}

			void set_variable_listener( variable_fn_t listener, void* context ) override {
				m_listener = listener;
				m_context  = context;
			}

			void set_file_listener( const file_listener_t& listener ) override {
				m_files = listener;
			}

			// the engine opens a file for the level.
			void open( ) {
				m_bytes = demo_bytes( "sp_a1_intro3", 60 );
				m_files.m_ready( m_files.m_context );
			}

			// the engine writes its stop and closes the file at path.
			void close( const std::string& path, bool continues ) {
				add_frame( m_bytes, 7, m_tick );
				write_file( path, std::string( m_bytes.begin( ), m_bytes.end( ) ) );
				m_files.m_closed( m_files.m_context, path.c_str( ), continues );
			}

			std::vector< std::uint8_t > m_bytes;
			std::int32_t                m_tick{ };
			bool                        m_takes{ true };  // false: a level change winds the file down
			std::size_t                 m_writes{ };
			variable_fn_t               m_listener{ };
			void*                       m_context{ };
			file_listener_t             m_files{ };
		};

		std::int64_t g_stamp_clock{ 1700000000000 };
		bool         g_stamp_test_mode{ };
		std::int32_t g_stamp_timed_pauses{ };  // the timer's paused ticks on Wakeup
		std::string  g_stamp_mod_library;      // a library loaded in the test, as a native mod's
		run_mode_t   g_stamp_mode{ run_mode_t::run };

		// what every stamp test installs with: its events, the sink, and Run mode.
		demos::stamps_sources_t stamp_sources( Events& events, FakeSink& sink ) {
			demos::stamps_sources_t sources{ };
			sources.m_events         = &events;
			sources.m_sink           = &sink;
			sources.m_version        = "test";
			sources.m_client_library = os::executable_path( );
			sources.m_state          = []( void*, demos::stamp_state_t& state ) { state.m_mode = run_mode_t::run; };

			return sources;
		}

		// stops at the first loaded library with a file to hash (not the test itself, not Linux's vDSO).
		bool find_mod_library( const os::module_info_t& module, void* ) {
			std::error_code error;

			if( demos::fold_path( module.m_path ) != demos::fold_path( os::executable_path( ) ) &&
			    std::filesystem::is_regular_file( std::filesystem::u8path( module.m_path ), error ) )
				g_stamp_mod_library = module.m_path;

			return g_stamp_mod_library.empty( );
		}

		// the client's state as the stamps ask for it, following g_stamp_mode.
		void fill_stamp_state( void*, demos::stamp_state_t& state ) {
			const bool practice = g_stamp_mode == run_mode_t::practice;
			state.m_mode        = g_stamp_mode;
			state.m_run_status  = practice ? run_status_t::practice_only : run_status_t::allowed;
			state.m_badge = { practice ? run_mode::badge_level_t::practice : run_mode::badge_level_t::legal, "Run",
			                  practice ? 1u << static_cast< std::uint32_t >( run_mode::reason_t::practice ) : 0u };

			for( std::size_t index = 0; index < feature_count; ++index )
				state.m_features[ index ] = { feature_table[ index ].m_default, true,
				                              feature_table[ index ].m_default != 0 };
		}

		// one stamped recording across two files: what is set up, and what each check leaves for the next.
		struct stamped_run_t {
			Events            m_events;
			FakeSink          m_sink;
			demos::DemoStamps m_stamps;
			game_state_t      m_state{ };
			TempFolder        m_folder{ "stamped" };
			std::string       m_first{ m_folder.file( "demo.dem" ) };
			std::string       m_second{ m_folder.file( "demo_2.dem" ) };
		};

		// the stamps install with a native mod, and take its name once.
		bool stamps_install( stamped_run_t& run ) {
			demos::DemoStamps& stamps = run.m_stamps;
			FakeSink&          sink   = run.m_sink;
			g_stamp_mode              = run_mode_t::run;

			// a library the test process has loaded stands in for a native mod's.
			g_stamp_mod_library.clear( );
			os::for_each_module( &find_mod_library, nullptr );

			// install with the mod, test mode on and 100 timed pause ticks.
			demos::stamps_sources_t sources = stamp_sources( run.m_events, sink );
			sources.m_unix_milliseconds     = []( ) { return g_stamp_clock; };
			sources.m_state                 = &fill_stamp_state;
			sources.m_native_mods           = []( void*, std::vector< demos::stamp_mod_t >& mods ) {
                mods.push_back( { "ghost", g_stamp_mod_library } );
			};

			sources.m_test_mode         = []( void* ) { return g_stamp_test_mode; };
			sources.m_timed_pause_ticks = []( void* ) { return g_stamp_timed_pauses; };
			g_stamp_test_mode           = true;
			g_stamp_timed_pauses        = 100;
			const bool installed = stamps.install( sources ) && sink.m_files.m_ready && !g_stamp_mod_library.empty( );
			stamps.flush_hashes( );

			// names: one per library, never SAR's or the client's, in any case.
			const char* library = g_stamp_mod_library.c_str( );
			const bool  named   = !stamps.register_name( library, "SAR", 1 ) &&
			                   !stamps.register_name( library, "p2sr", 1 ) && !stamps.register_name( library, "", 1 ) &&
			                   stamps.register_name( library, "Ghost", 2 ) &&
			                   !stamps.register_name( library, "Other", 1 ) &&
			                   !stamps.register_name( "elsewhere.dll", "ghost", 1 ) &&
			                   !stamps.write( library, "x", 1 ) && !stamps.recording( );
			stamps.set_start_listener(
			    []( void* context ) {
				    static_cast< demos::DemoStamps* >( context )->write( g_stamp_mod_library.c_str( ), "start", 5 );
			    },
			    &stamps );

			if( !( installed && named ) )
				std::printf( "  installed=%d named=%d\n", installed, named );

			return installed && named;
		}

		// the first file opens with the record and snapshot, then takes each change.
		bool stamps_record( stamped_run_t& run ) {
			demos::DemoStamps& stamps = run.m_stamps;
			FakeSink&          sink   = run.m_sink;
			Events&            events = run.m_events;
			game_state_t&      state  = run.m_state;

			// the timer starts before the recording takes data: its entry waits.
			state.m_interval_per_tick = default_interval_per_tick;
			events.dispatch( timer_start_event_t{ timer_kind_t::challenge_mode, "sp_a1_intro3", "cm", 100 } );
			const bool waited = sink.m_writes == 0;

			// the file opens: the record, the snapshot (time, client, mode,
			// status, badge, features, test mode, variables, modpacks: none),
			// the timer entry that waited and the mod's start.
			sink.m_tick = 2;
			sink.open( );
			const bool snapshot = stamps.stamping( ) && stamps.recording( ) && sink.m_listener &&
			                      sink.m_writes == 1 + 1 + 1 + 3 + feature_count + 1 + 2 + 1 + 1 + 1;

			// a frame that changes nothing writes nothing.
			sink.m_tick              = 3;
			const std::size_t before = sink.m_writes;
			events.dispatch( frame_event_t{ 1, 0.016f, &state } );
			const bool quiet = sink.m_writes == before;

			// changes: a variable, practice mode, a split, a pause.
			sink.m_tick = 20;
			sink.m_listener( sink.m_context, "sv_cheats", "1" );
			g_stamp_mode = run_mode_t::practice;
			events.dispatch( frame_event_t{ 2, 0.016f, &state } );
			events.dispatch( timer_split_event_t{ timer_kind_t::challenge_mode, "Door", 0, 30, 30, true } );

			// an ordinary pause the timer adds nothing for is untimed;
			// one on Wakeup for which it adds 45 ticks says so, apart from
			// how long it lasted.
			sink.m_tick    = 25;
			state.m_paused = true;
			events.dispatch( frame_event_t{ 3, 0.016f, &state } );
			g_stamp_clock += 500;
			state.m_paused = false;
			events.dispatch( frame_event_t{ 4, 0.016f, &state } );
			sink.m_tick    = 30;
			state.m_paused = true;
			events.dispatch( frame_event_t{ 5, 0.016f, &state } );
			g_stamp_clock += 1000;
			g_stamp_timed_pauses += 45;
			state.m_paused = false;
			events.dispatch( frame_event_t{ 6, 0.016f, &state } );

			if( !( waited && snapshot && quiet ) )
				std::printf( "  waited=%d snapshot=%d (%u) quiet=%d\n", waited, snapshot,
				             static_cast< unsigned >( sink.m_writes ), quiet );

			return waited && snapshot && quiet;
		}

		// a level change closes the first file and opens the second, which ends at the finish.
		bool stamps_change_level( stamped_run_t& run ) {
			demos::DemoStamps& stamps  = run.m_stamps;
			FakeSink&          sink    = run.m_sink;
			Events&            events  = run.m_events;
			const char*        library = g_stamp_mod_library.c_str( );
			const std::string& first   = run.m_first;
			const std::string& second  = run.m_second;

			// the old file stops taking data (its tick below 0), the engine closes it and it is signed;
			// what comes before the next one takes data waits for it.
			sink.m_tick                     = 40;
			sink.m_takes                    = false;
			const std::size_t closed_writes = sink.m_writes;
			events.dispatch( timer_split_event_t{ timer_kind_t::challenge_mode, "Hall", 1, 40, 10, true } );
			sink.close( first, true );
			const bool queued = !stamps.stamping( ) && stamps.recording( ) && stamps.write( library, "between", 7 ) &&
			                    sink.m_writes == closed_writes;

			// the next level's file, stopped by the challenge mode timer.
			sink.m_tick  = 2;
			sink.m_takes = true;
			sink.open( );
			sink.m_tick = 10;
			events.dispatch( cm_timer_stop_event_t{ 150, 50, true } );
			sink.close( second, false );
			const std::size_t after_stop = sink.m_writes;
			events.dispatch( timer_finish_event_t{ timer_kind_t::challenge_mode, 50, 1.0f / 60.0f, 50.0 / 60.0 } );
			const bool stopped = !stamps.stamping( ) && !stamps.recording( ) && sink.m_writes == after_stop &&
			                     !sink.m_listener;
			stamps.flush_hashes( );

			if( !( queued && stopped ) )
				std::printf( "  queued=%d stopped=%d\n", queued, stopped );

			return queued && stopped;
		}

		// does the file's record hold the client, the mod and nothing named besides?
		bool record_listed( const demos::stamp::report_t& report, const blake3_digest_t& exe_hash ) {
			namespace stamp = demos::stamp;

			// past the client and the mod only what the test's folder loaded
			// (the bundled DXVK, when a build has it): unnamed, the client's.
			if( report.m_records.size( ) != 1 || report.m_records[ 0 ].m_entries.size( ) < 2 )
				return false;

			const std::vector< stamp::plugin_entry_t >& entries = report.m_records[ 0 ].m_entries;
			for( std::size_t index = 2; index < entries.size( ); ++index ) {
				if( entries[ index ].m_kind != stamp::kind_registered || !entries[ index ].m_name.empty( ) )
					return false;
			}

			return entries[ 0 ].m_name == stamp::client_name && entries[ 0 ].m_hash == exe_hash &&
			       entries[ 1 ].m_name == "Ghost" && report.m_summary == entries;
		}

		// the first file: signed, listed, its pauses timed or not, and what the card says.
		bool stamps_first_file( const demos::stamp::report_t& first_report, const blake3_digest_t& exe_hash ) {
			namespace stamp = demos::stamp;

			// the pauses, as entries and as the report's line.
			std::vector< std::string > paused;

			for( const stamp::entry_t& entry : first_report.m_entries ) {
				if( entry.m_type == stamp::message_pause )
					paused.push_back( entry.m_value );
			}

			std::vector< std::string > lines;
			demos::print_report( first_report, &collect_line, &lines );
			const bool timed = paused.size( ) == 2 && paused[ 0 ] == "30 ticks paused, untimed" &&
			                   paused[ 1 ] == "60 ticks paused, timed: 45 ticks counted" &&
			                   std::find( lines.begin( ), lines.end( ),
			                              "pauses: 2, 1 timed, 45 ticks the timer counted for them" ) != lines.end( );

			// the entries, and what the card says.
			const auto* test_mode = stamp::find( first_report, stamp::message_test_mode );
			const auto* resume    = stamp::find( first_report, stamp::message_timer );
			const bool  entries   = stamp::valid( first_report ) && record_listed( first_report, exe_hash ) &&
			                     first_report.m_plugin_data.size( ) == 1 && test_mode && test_mode->m_value == "on" &&
			                     resume && resume->m_value == "resume 2023-11-14 22:13:21.500 UTC 60" && timed;

			demos::stamp_summary_t summary{ };
			demos::summarize( first_report, summary, 1.0f / 60.0f );
			const bool summarized =
			    text_is( summary.m_client, "test \xC2\xB7 Practice mode \xC2\xB7 Practice only" ) &&
			    text_is( summary.m_plugins,
			             ( std::to_string( first_report.m_summary.size( ) ) + " recorded" ).c_str( ) ) &&
			    text_is( summary.m_settings, "2 at the start \xC2\xB7 3 changes" );

			if( !( entries && summarized ) )
				std::printf( "  first: entries=%d summarized=%d (%s | %s | %s) %s\n", entries, summarized,
				             summary.m_client, summary.m_plugins, summary.m_settings,
				             first_report.m_problems.empty( ) ? "" : first_report.m_problems[ 0 ].c_str( ) );

			return entries && summarized;
		}

		// the second file: its own record, the timer's entries and the mode it was in.
		bool stamps_second_file( const demos::stamp::report_t& second_report, const blake3_digest_t& exe_hash ) {
			namespace stamp = demos::stamp;

			// count the timer, pause and result entries.
			std::size_t timers{ }, pauses{ }, results{ };

			for( const stamp::entry_t& entry : second_report.m_entries ) {
				timers += entry.m_type == stamp::message_timer ? 1 : 0;
				pauses += entry.m_type == stamp::message_pause ? 1 : 0;
				results += entry.m_type == stamp::message_speedrun &&
				                   entry.m_value == "Door 30, Hall 10, finish 10; total 50 ticks"
				               ? 1
				               : 0;
			}

			const auto* mode_now = stamp::find( second_report, stamp::message_mode );
			const bool  entries  = stamp::valid( second_report ) && record_listed( second_report, exe_hash ) &&
			                     second_report.m_plugin_data.size( ) == 2 &&
			                     second_report.m_plugin_data[ 0 ].m_version == 2 && timers == 2 && pauses == 0 &&
			                     results == 1 && mode_now && mode_now->m_value == "practice";

			if( !entries )
				std::printf( "  second: entries=%d, %u %u %u %s\n", entries, static_cast< unsigned >( timers ),
				             static_cast< unsigned >( pauses ), static_cast< unsigned >( results ),
				             second_report.m_problems.empty( ) ? "" : second_report.m_problems[ 0 ].c_str( ) );

			return entries;
		}

		// a recording's whole life: the snapshot, changes, a level change and two signed files.
		bool test_stamps( ) {
			namespace stamp = demos::stamp;
			stamped_run_t run;

			// install, record the first file and change level.
			if( !stamps_install( run ) || !stamps_record( run ) || !stamps_change_level( run ) )
				return false;

			// read back: both files signed and following the format, each with
			// its own record and snapshot, the mod's data under its name.
			stamp::report_t    first_report, second_report;
			const std::string& first  = run.m_first;
			const std::string& second = run.m_second;
			const bool read = stamp::read_file( first, first_report ) && stamp::read_file( second, second_report ) &&
			                  stamp::valid( first_report ) && stamp::valid( second_report );
			blake3_digest_t exe_hash{ };
			file_blake3( os::executable_path( ), exe_hash );

			const bool files = stamps_first_file( first_report, exe_hash ) &&
			                   stamps_second_file( second_report, exe_hash );

			// removing lets go of the sink's files.
			demos::DemoStamps& stamps = run.m_stamps;
			FakeSink&          sink   = run.m_sink;
			stamps.remove( );
			g_stamp_test_mode  = false;
			const bool removed = !sink.m_files.m_ready;

			if( !( read && files && removed ) )
				std::printf( "  read=%d files=%d removed=%d\n", read, files, removed );

			return read && files && removed;
		}

		// the folder the test's picture files resolve in.
		std::string g_picture_folder;

		// the file behind the crosshair's picture setting; none for another setting.
		void crosshair_picture_files( void* context, const char* setting,
		                              std::vector< demos::setting_file_t >& files ) {
			if( std::strcmp( setting, "crosshair_picture" ) != 0 )
				return;

			const auto&       config = *static_cast< const Config* >( context );
			const bool        cross  = config.text( config.find( setting ) ) == std::string{ "cross" };
			const std::string name   = cross ? "cross.png" : "other.PNG";
			files.push_back( { name, g_picture_folder + "/" + name } );
		}

		// four recorded crosshair settings and one that isn't.
		void add_crosshair_settings( Config& config ) {
			static const setting_choice_t styles[]{ { "classic", "Classic" }, { "dot", "Dot" } };

			config.add( { "crosshair_style", "client", "Crosshair", "Style", "Style.", setting_type_t::choice, 0.0, 0.0,
			              0.0, "classic", styles, std::size( styles ) } );
			config.add( { "crosshair_size", "client", "Crosshair", "Size", "Size.", setting_type_t::integer, 6.0, 0.0,
			              64.0, nullptr } );
			config.add( { "crosshair_scale_x", "client", "Crosshair", "Scale", "Scale.", setting_type_t::decimal, 1.5,
			              0.0, 4.0, nullptr } );
			config.add( { "crosshair_picture", "client", "Crosshair", "Picture", "Picture.", setting_type_t::text, 0.0,
			              0.0, 0.0, "cross" } );
			config.add(
			    { "unrelated", "client", "Other", "Other", "Other.", setting_type_t::toggle, 0.0, 0.0, 0.0, nullptr } );
		}

		// the console command prints what a demo would record.
		bool settings_printed( demos::DemoStamps& stamps, const std::string& first_hash ) {
			std::string printed;
			stamps.print_settings( &append_line, &printed );

			const bool listed = printed.find( "crosshair_style = classic" ) != std::string::npos &&
			                    printed.find( "crosshair_size = 6" ) != std::string::npos &&
			                    printed.find( "crosshair_scale_x = 1.5" ) != std::string::npos &&
			                    printed.find( "picture crosshair_picture = cross.png " + first_hash ) !=
			                        std::string::npos &&
			                    printed.find( "unrelated" ) == std::string::npos;

			if( !listed )
				std::printf( "  listed=%d\n%s", listed, printed.c_str( ) );

			return listed;
		}

		// does the file hold every setting at its start, and each change at its tick?
		bool settings_recorded( const std::string& path, const std::string& first_hash,
		                        const std::string& second_hash ) {
			namespace stamp = demos::stamp;

			// read the file and sort its entries into starts and changes.
			stamp::report_t report;
			const bool      read = stamp::read_file( path, report ) && stamp::valid( report );
			std::size_t     start{ }, changes{ };
			bool            size_change{ }, picture_start{ }, picture_change{ };

			for( const stamp::entry_t& entry : report.m_entries ) {
				if( entry.m_type != stamp::message_setting && entry.m_type != stamp::message_picture )
					continue;

				start += entry.m_change ? 0 : 1;
				changes += entry.m_change ? 1 : 0;
				size_change    = size_change || ( entry.m_change && entry.m_tick == 20 &&
                                               entry.m_name == "crosshair_size" && entry.m_value == "9" );
				picture_start  = picture_start || ( !entry.m_change && entry.m_type == stamp::message_picture &&
                                                   entry.m_value == "cross.png " + first_hash );
				picture_change = picture_change ||
				                 ( entry.m_change && entry.m_tick == 25 && entry.m_type == stamp::message_picture &&
				                   entry.m_value == "other.PNG " + second_hash );
			}

			const bool recorded = read && start == 5 && changes == 3 && size_change && picture_start && picture_change;

			if( !recorded )
				std::printf( "  recorded=%d (%d, %u %u %d %d %d)\n", recorded, read, static_cast< unsigned >( start ),
				             static_cast< unsigned >( changes ), size_change, picture_start, picture_change );

			return recorded;
		}

		// editing a recorded value ("9" to "8") fails the signature.
		bool edit_refused( const std::string& path ) {
			namespace stamp = demos::stamp;

			std::string       bytes = read_text( path );
			const std::size_t at    = bytes.find( std::string( "crosshair_size\0"
			                                                      "9",
			                                                   16 ) );
			stamp::report_t   edited;
			bool              refused{ };

			if( at != std::string::npos ) {
				bytes[ at + 15 ] = '8';
				write_file( path, bytes );
				refused = stamp::read_file( path, edited ) && edited.m_signed == stamp::signed_t::invalid;
			}

			if( !refused )
				std::printf( "  refused=%d\n", refused );

			return refused;
		}

		// the client settings outside the console go into every demo file, at the start and on change, a
		// picture with its file's BLAKE3; the console command prints the same; editing one breaks the signature.
		bool test_setting_stamps( ) {
			namespace stamp = demos::stamp;
			const TempFolder  folder{ "setting_stamps" };
			const std::string first_picture  = folder.file( "cross.png" );
			const std::string second_picture = folder.file( "other.PNG" );
			write_file( first_picture, "first picture" );
			write_file( second_picture, "second picture" );

			// the stamps record the four crosshair settings.
			Config config;
			add_crosshair_settings( config );
			Events                  events;
			FakeSink                sink;
			demos::DemoStamps       stamps;
			demos::stamps_sources_t sources = stamp_sources( events, sink );
			sources.m_settings.m_config     = &config;
			sources.m_settings.m_names      = { "crosshair_style", "crosshair_size", "crosshair_scale_x",
			                                    "crosshair_picture" };
			sources.m_settings.m_context    = &config;

			g_picture_folder           = folder.path( );
			sources.m_settings.m_files = &crosshair_picture_files;

			const bool installed = stamps.install( sources );

			// before any demo, the command prints what one would record.
			blake3_digest_t first_hash{ }, second_hash{ };
			file_blake3( first_picture, first_hash );
			file_blake3( second_picture, second_hash );
			const bool listed = settings_printed( stamps, blake3_hex( first_hash ) );

			// a file starts: every setting; changes at their ticks, the
			// unrecorded one nothing.
			sink.m_tick = 2;
			sink.open( );
			sink.m_tick = 20;
			config.set_integer( config.find( "crosshair_size" ), 9 );
			config.set_toggle( config.find( "unrelated" ), true );
			sink.m_tick = 25;
			config.set_text( config.find( "crosshair_picture" ), "other" );
			const std::string path = folder.file( "demo.dem" );
			sink.m_tick            = 30;
			sink.close( path, false );
			stamps.flush_hashes( );
			stamps.remove( );

			const bool recorded = settings_recorded( path, blake3_hex( first_hash ), blake3_hex( second_hash ) );
			const bool refused  = edit_refused( path );

			return installed && listed && recorded && refused;
		}

		// the save the next fullgame run started from.
		std::string g_run_save_path;

		bool vault_run_save( void*, demos::stamp_run_save_t& save ) {
			save = { "vault", 18980, g_run_save_path };
			return true;
		}

		// how many entries of the file say the expected save at this tick; -1 when it doesn't verify.
		int saves_at( const std::string& path, const std::string& expected, std::int32_t tick ) {
			namespace stamp = demos::stamp;
			stamp::report_t report;

			if( !stamp::read_file( path, report ) || !stamp::valid( report ) )
				return -1;

			int found{ };

			for( const stamp::entry_t& entry : report.m_entries ) {
				if( entry.m_type == stamp::message_run_save && entry.m_value == expected && entry.m_tick == tick )
					++found;
			}

			return found;
		}

		// a fullgame run from a save records the start, its ticks and the save's BLAKE3 in each file;
		// challenge mode and ended runs don't.
		bool test_run_save_stamps( ) {
			// the save, and stamps that are told of it.
			const TempFolder folder{ "run_save_stamps" };
			g_run_save_path = folder.file( "p2sr_vault.sav" );
			write_file( g_run_save_path, "the vault save" );
			blake3_digest_t save_hash{ };
			file_blake3( g_run_save_path, save_hash );

			Events                  events;
			FakeSink                sink;
			demos::DemoStamps       stamps;
			demos::stamps_sources_t sources = stamp_sources( events, sink );
			sources.m_run_save              = &vault_run_save;

			const bool installed = stamps.install( sources );

			// a challenge mode run in the first file, then a fullgame run.
			sink.m_tick = 2;
			sink.open( );
			events.dispatch( timer_start_event_t{ timer_kind_t::challenge_mode, "sp_a1_intro3", "cm", 5 } );
			events.dispatch( timer_reset_event_t{ timer_kind_t::challenge_mode, 3 } );
			sink.m_tick = 10;
			events.dispatch( timer_start_event_t{ timer_kind_t::fullgame, "sp_a1_intro1", "fullgame:sp", 10 } );

			// the run goes on into a second file and is reset there; a third follows.
			const std::string first = folder.file( "01.dem" ), second = folder.file( "02.dem" ),
			                  third = folder.file( "03.dem" );
			sink.m_tick             = 30;
			sink.close( first, true );
			sink.m_tick = 2;
			sink.open( );
			sink.m_tick = 20;
			events.dispatch( timer_reset_event_t{ timer_kind_t::fullgame, 500 } );
			sink.close( second, true );
			sink.m_tick = 2;
			sink.open( );
			sink.m_tick = 20;
			sink.close( third, false );
			stamps.flush_hashes( );
			stamps.remove( );

			// the first two files name the save, the third doesn't.
			const std::string expected = "vault, 18980 ticks, p2sr_vault.sav " + blake3_hex( save_hash );
			const int         in_first = saves_at( first, expected, 10 ), in_second = saves_at( second, expected, 2 );
			const int         in_third = saves_at( third, expected, 2 );
			const bool        ok       = installed && in_first == 1 && in_second == 1 && in_third == 0;

			if( !ok )
				std::printf( "  installed=%d first=%d second=%d third=%d\n", installed, in_first, in_second, in_third );

			return ok;
		}

		// a level change that holds this many variable changes while no file takes data.
		void change_level( Events& events, FakeSink& sink, const char* map, int changes, const std::string& closing ) {
			sink.m_tick  = 40;
			sink.m_takes = false;
			sink.close( closing, true );

			for( int index = 0; index < changes; ++index )
				sink.m_listener( sink.m_context, "sv_cheats", std::to_string( index ).c_str( ) );
			events.dispatch( map_loaded_event_t{ map } );
			sink.m_tick  = 2;
			sink.m_takes = true;
			sink.open( );
		}

		// the file's dropped-messages entry as "tick value"; "none" without one.
		std::string dropped_entry( const std::string& path ) {
			namespace stamp = demos::stamp;
			stamp::report_t report;

			if( !stamp::read_file( path, report ) || !stamp::valid( report ) )
				return std::string{ "unreadable" };

			const stamp::entry_t* entry = stamp::find( report, stamp::message_dropped );
			return entry ? std::to_string( entry->m_tick ) + " " + entry->m_value : std::string{ "none" };
		}

		// a level change keeps 32 waiting messages and counts the rest; a change with room drops nothing.
		bool test_dropped_stamps( ) {
			const TempFolder  folder{ "dropped_stamps" };
			Events            events;
			FakeSink          sink;
			demos::DemoStamps stamps;
			const bool        installed = stamps.install( stamp_sources( events, sink ) );

			// three levels: too many changes before the second, few before the third.
			const std::string first = folder.file( "01.dem" ), second = folder.file( "02.dem" ),
			                  third = folder.file( "03.dem" );

			events.dispatch( map_loaded_event_t{ "sp_a1_intro1" } );
			sink.m_tick = 2;
			sink.open( );
			change_level( events, sink, "sp_a1_intro2", 40, first );
			change_level( events, sink, "sp_a1_intro3", 10, second );
			sink.m_tick = 20;
			sink.close( third, false );
			stamps.flush_hashes( );
			stamps.remove( );

			// only the second file says messages were dropped.
			const std::string in_first = dropped_entry( first ), in_second = dropped_entry( second ),
			                  in_third = dropped_entry( third );

			const bool ok = installed && in_first == "none" &&
			                in_second == "2 8 messages, sp_a1_intro1 to sp_a1_intro2" && in_third == "none";
			if( !ok )
				std::printf( "  installed=%d first=%s second=%s third=%s\n", installed, in_first.c_str( ),
				             in_second.c_str( ), in_third.c_str( ) );

			return ok;
		}

		// a mounted modpack whose manifest's hash is all one byte.
		demos::stamp::modpack_t test_modpack( const std::string& name, std::uint8_t fill ) {
			demos::stamp::modpack_t made{ name, {} };
			made.m_manifest.fill( fill );

			return made;
		}

		// what the stamps are told is mounted.
		std::vector< demos::stamp::modpack_t > g_mounted;

		// the name of one of the 30 packs with the longest names.
		std::string long_pack_name( int index ) {
			return std::string( 46, 'm' ) + std::to_string( 10 + index );
		}

		// records a file over which the mounted packs change three times.
		void record_modpacks( demos::DemoStamps& stamps, FakeSink& sink, const std::string& path ) {
			// before a recording, a change writes nothing.
			stamps.modpacks_changed( );
			sink.m_tick = 2;
			sink.open( );
			sink.m_tick = 10;
			stamps.modpacks_changed( );  // nothing changed
			sink.m_tick = 20;
			g_mounted   = { test_modpack( "second", 0x22 ), test_modpack( "first", 0x11 ) };
			stamps.modpacks_changed( );

			// more than one message holds: 30 of the longest names.
			sink.m_tick = 25;
			g_mounted.clear( );

			for( int index = 0; index < 30; ++index )
				g_mounted.push_back( test_modpack( long_pack_name( index ), static_cast< std::uint8_t >( index ) ) );

			// then none, and the file closes.
			stamps.modpacks_changed( );
			sink.m_tick = 28;
			g_mounted.clear( );
			stamps.modpacks_changed( );
			sink.m_tick = 30;
			sink.close( path, false );
		}

		// does the report list the start and each of the three changes whole?
		bool modpack_lists_read( const demos::stamp::report_t& report, bool read ) {
			namespace stamp = demos::stamp;

			std::vector< const stamp::entry_t* > lists;

			for( const stamp::entry_t& entry : report.m_entries ) {
				if( entry.m_type == stamp::message_modpacks )
					lists.push_back( &entry );
			}

			const std::string first_hash  = blake3_hex( test_modpack( "", 0x11 ).m_manifest );
			const std::string second_hash = blake3_hex( test_modpack( "", 0x22 ).m_manifest );
			std::string       long_list;

			for( int index = 0; index < 30; ++index )
				long_list += ( index ? "; " : "" ) + long_pack_name( index ) + " " +
				             blake3_hex( test_modpack( "", static_cast< std::uint8_t >( index ) ).m_manifest );

			const bool recorded = read && lists.size( ) == 4 && !lists[ 0 ]->m_change &&
			                      lists[ 0 ]->m_value == "first " + first_hash && lists[ 1 ]->m_tick == 20 &&
			                      lists[ 1 ]->m_change &&
			                      lists[ 1 ]->m_value == "second " + second_hash + "; first " + first_hash &&
			                      lists[ 2 ]->m_tick == 25 && lists[ 2 ]->m_value == long_list &&
			                      lists[ 3 ]->m_tick == 28 && lists[ 3 ]->m_value == "none";

			if( !recorded )
				std::printf( "  read=%d lists=%u\n", read, static_cast< unsigned >( lists.size( ) ) );

			return recorded;
		}

		// the mounted modpacks and their manifests' hashes go into every demo at the start and on change;
		// a long list reads back whole, none reads "none".
		bool test_modpack_stamps( ) {
			namespace stamp = demos::stamp;
			const TempFolder folder{ "modpack_stamps" };
			g_mounted = { test_modpack( "first", 0x11 ) };

			// stamps that are told what is mounted.
			Events                  events;
			FakeSink                sink;
			demos::DemoStamps       stamps;
			demos::stamps_sources_t sources = stamp_sources( events, sink );
			sources.m_modpacks   = []( void*, std::vector< stamp::modpack_t >& packs ) { packs = g_mounted; };
			const bool installed = stamps.install( sources );

			// record the changes.
			const std::string path = folder.file( "demo.dem" );
			record_modpacks( stamps, sink, path );
			stamps.flush_hashes( );
			stamps.remove( );

			// read the lists back.
			stamp::report_t report;
			const bool      read     = stamp::read_file( path, report ) && stamp::valid( report );
			const bool      recorded = modpack_lists_read( report, read );

			// the report prints a line per modpack.
			const std::string first_hash = blake3_hex( test_modpack( "", 0x11 ).m_manifest );
			std::string       printed;
			demos::print_report( report, &append_line, &printed );
			const bool lines = printed.find( "start, tick 2: modpack first " + first_hash + "\n" ) !=
			                       std::string::npos &&
			                   printed.find( "change at tick 20: modpack second " ) != std::string::npos &&
			                   printed.find( "change at tick 28: modpacks none\n" ) != std::string::npos;

			// none mounted at the start reads "none".
			const std::vector< stamp::MessageWriter > empty = stamp::modpacks( { } );
			const bool                                none  = empty.size( ) == 1 && empty[ 0 ].ok( );

			const bool passed = installed && recorded && lines && none;

			if( !passed )
				std::printf( "  installed=%d lines=%d none=%d\n%s", installed, lines, none, printed.c_str( ) );

			return passed;
		}

		// a key's press or release and the Action commands it ran; a
		// verifier sees each one that ran more than one flagged.
		bool test_input_stamps( ) {
			namespace stamp = demos::stamp;
			const TempFolder folder{ "input_stamps" };

			// stamps in Run mode.
			Events            events;
			FakeSink          sink;
			demos::DemoStamps stamps;
			const bool        installed = stamps.install( stamp_sources( events, sink ) );

			// two keys pressed on one tick and released on another.
			stamps.input( true, "SPACE", "+jump; +use" );  // not recording: nothing
			sink.m_tick = 2;
			sink.open( );
			sink.m_tick = 10;
			stamps.input( true, "SPACE", "+jump; +use" );
			stamps.input( true, "w", "+forward" );  // another key on the same tick
			sink.m_tick = 12;
			stamps.input( false, "SPACE", "-jump; +use; -use" );
			stamps.input( false, "w", "-forward" );
			const std::string path = folder.file( "demo.dem" );
			sink.m_tick            = 20;
			sink.close( path, false );
			stamps.flush_hashes( );
			stamps.remove( );

			// each press and release reads back, with its commands.
			stamp::report_t                      report;
			const bool                           read = stamp::read_file( path, report ) && stamp::valid( report );
			std::vector< const stamp::entry_t* > keys;

			for( const stamp::entry_t& entry : report.m_entries ) {
				if( entry.m_type == stamp::message_input )
					keys.push_back( &entry );
			}

			const bool recorded = read && keys.size( ) == 4 && keys[ 0 ]->m_tick == 10 &&
			                      keys[ 0 ]->m_name == "press SPACE" && keys[ 0 ]->m_value == "+jump; +use" &&
			                      keys[ 1 ]->m_tick == 10 && keys[ 1 ]->m_name == "press w" &&
			                      keys[ 2 ]->m_name == "release SPACE" && keys[ 3 ]->m_value == "-forward";

			// more than one Action command is flagged, and the report prints both.
			const std::vector< std::string > flags   = stamp::input_flags( report );
			const bool                       flagged = flags.size( ) == 2 &&
			                     flags[ 0 ] == "tick 10: press SPACE ran 2 Action commands: +jump; +use" &&
			                     flags[ 1 ] == "tick 12: release SPACE ran 3 Action commands: -jump; +use; -use";
			std::string printed;
			demos::print_report( report, &append_line, &printed );
			const bool lines = printed.find( "tick 10: press w ran +forward\n" ) != std::string::npos &&
			                   printed.find( "flag: tick 10: press SPACE ran 2 Action commands" ) != std::string::npos;

			// the rules' Action commands, without case; Remote View and zoom aren't.
			const bool actions = run_mode::action_command( "+jump" ) && run_mode::action_command( "-USE 65" ) &&
			                     run_mode::action_command( "load quick" ) &&
			                     run_mode::action_command( "-mouse_menu" ) &&
			                     !run_mode::action_command( "+mouse_menu" ) &&
			                     !run_mode::action_command( "+remote_view" ) &&
			                     !run_mode::action_command( "-remote_view" ) && !run_mode::action_command( "+zoom" ) &&
			                     !run_mode::action_command( "+jumpy" ) && !run_mode::action_command( "" );

			if( !( installed && recorded && flagged && lines && actions ) )
				std::printf( "  installed=%d read=%d keys=%u flags=%u lines=%d actions=%d\n%s", installed, read,
				             static_cast< unsigned >( keys.size( ) ), static_cast< unsigned >( flags.size( ) ), lines,
				             actions, printed.c_str( ) );

			return installed && recorded && flagged && lines && actions;
		}

		// the values by place holding at a file's start, then each the
		// client starts or stops by itself, with what made it.
		bool test_place_stamps( ) {
			namespace stamp = demos::stamp;
			const TempFolder folder{ "place_stamps" };

			// stamps told of one value already holding by place.
			Events                  events;
			FakeSink                sink;
			demos::DemoStamps       stamps;
			demos::stamps_sources_t sources = stamp_sources( events, sink );
			sources.m_places                = []( void*, std::vector< stamp::place_t >& places ) {
                places.push_back( { "feature_pb_ghost", "1", "coop", "ignored" } );
			};

			const bool installed = stamps.install( sources );

			// one change before the recording, one during it.
			stamps.place_changed( { "fps_max", "300", "cm", "map x loaded" } );  // not recording: nothing
			sink.m_tick = 2;
			sink.open( );
			sink.m_tick = 40;
			stamps.place_changed( { "feature_partner_view_fps", "500", "", "level ended" } );
			const std::string path = folder.file( "demo.dem" );
			sink.m_tick            = 50;
			sink.close( path, false );
			stamps.flush_hashes( );
			stamps.remove( );

			// the start's value and the change read back.
			stamp::report_t                      report;
			const bool                           read = stamp::read_file( path, report ) && stamp::valid( report );
			std::vector< const stamp::entry_t* > places;

			for( const stamp::entry_t& entry : report.m_entries ) {
				if( entry.m_type == stamp::message_place )
					places.push_back( &entry );
			}

			const bool recorded = read && places.size( ) == 2 && !places[ 0 ]->m_change &&
			                      places[ 0 ]->m_name == "feature_pb_ghost" &&
			                      places[ 0 ]->m_value == "1 (coop holds; holding at the start)" &&
			                      places[ 1 ]->m_tick == 40 && places[ 1 ]->m_change &&
			                      places[ 1 ]->m_value == "500 (own value; level ended)";

			// and the report prints a line for each.
			std::string printed;
			demos::print_report( report, &append_line, &printed );
			const bool lines =
			    printed.find( "start, tick 2: by place: feature_pb_ghost = 1 (coop holds; holding at the start)\n" ) !=
			        std::string::npos &&
			    printed.find( "change at tick 40: automatic by place: feature_partner_view_fps = 500 (own value; level "
			                  "ended)\n" ) != std::string::npos;

			if( !( installed && recorded && lines ) )
				std::printf( "  installed=%d read=%d places=%u lines=%d\n%s", installed, read,
				             static_cast< unsigned >( places.size( ) ), lines, printed.c_str( ) );

			return installed && recorded && lines;
		}

		// a user command frame holding its number, tick, pitch and forward move, then the buttons.
		void add_button_command( std::vector< std::uint8_t >& demo, std::int32_t tick, std::uint32_t buttons ) {
			bit_writer_t writer;

			for( const bool set : { true, true, true, false, false, true, false, false } ) {
				writer.put( set ? 1 : 0, 1 );
				writer.put( 0xFFFFFFFFu, set ? 32 : 0 );
			}

			writer.put( buttons ? 1 : 0, 1 );
			writer.put( buttons, buttons ? 32 : 0 );
			std::vector< std::uint8_t > message = writer.m_bytes;
			message.resize( 24, 0 );

			add_frame( demo, 5, tick );
			add_int( demo, tick );
			add_int( demo, static_cast< std::int32_t >( message.size( ) ) );
			demo.insert( demo.end( ), message.begin( ), message.end( ) );
		}

		// what the recording player did, from the packets and the user commands between them.
		bool test_demo_values( ) {
			// forward and jump, a step, a portal, then a fall.
			std::vector< std::uint8_t > demo = demo_bytes( "sp_a1_intro2", 100 );
			add_packet( demo, 2, 2, { 0.0f, 0.0f, 0.0f }, 0 );
			add_button_command( demo, 2, button_forward | button_jump );
			add_button_command( demo, 3, button_forward );
			add_packet( demo, 2, 4, { 6.0f, 0.0f, 0.0f }, 0 );
			add_packet( demo, 2, 6, { 900.0f, 0.0f, 0.0f }, 0 );  // through a portal
			add_button_command( demo, 6, 0 );
			add_packet( demo, 2, 8, { 900.0f, 0.0f, -3.0f }, 0 );
			add_frame( demo, 7, 9 );

			TempFolder        folder{ "demo_values" };
			const std::string path = folder.file( "run.dem" );
			write_demo( path, demo );

			// nothing is known before the file is read, then each tick's values.
			demos::DemoValues values;
			const bool        none = !values.at( 4 ).m_known;
			values.read( path );
			const player_state_t walking = values.at( 5 );
			const player_state_t portal  = values.at( 6 );
			const player_state_t falling = values.at( 500 );
			const bool           right   = walking.m_known && walking.m_velocity.m_x == 180.0f &&
			                   walking.m_buttons == button_forward &&
			                   walking.m_buttons_seen == ( button_forward | button_jump ) &&
			                   portal.m_velocity.m_x == 180.0f && portal.m_position.m_x == 900.0f &&
			                   falling.m_velocity.m_z == -90.0f && falling.m_buttons == 0;

			// before its first moment, and with a file that isn't a demo: nothing.
			const bool early = !values.at( 1 ).m_known;
			values.read( folder.file( "missing.dem" ) );

			return none && right && early && !values.at( 4 ).m_known;
		}

		// a user command's bits: each field after a bit that says whether it is there.
		struct command_writer_t : bit_writer_t {
			void field( bool there, std::uint32_t value, std::size_t count ) {
				put( there ? 1 : 0, 1 );

				if( there )
					put( value, count );
			}

			void field_float( bool there, float value ) {
				std::uint32_t raw{ };
				std::memcpy( &raw, &value, sizeof( raw ) );
				field( there, raw, 32 );
			}
		};

		// every field, with a weapon and its subtype.
		std::vector< std::uint8_t > full_command( std::int32_t number, std::int32_t tick, std::uint32_t buttons ) {
			command_writer_t writer;
			writer.field( true, static_cast< std::uint32_t >( number ), 32 );
			writer.field( true, static_cast< std::uint32_t >( tick ), 32 );
			writer.field_float( true, 10.5f );
			writer.field_float( true, -90.0f );
			writer.field_float( true, 0.0f );
			writer.field_float( true, 175.0f );
			writer.field_float( true, -175.0f );
			writer.field_float( true, 0.0f );
			writer.field( true, buttons, 32 );
			writer.field( true, 201, 8 );
			writer.field( true, 5, 11 );
			writer.field( true, 3, 6 );
			writer.field( true, static_cast< std::uint16_t >( -12 ), 16 );
			writer.field( true, 34, 16 );
			writer.field( false, 0, 16 );
			writer.field( true, static_cast< std::uint16_t >( -300 ), 16 );
			writer.field( true, 1, 16 );
			writer.field( true, 9, 8 );

			return writer.m_bytes;
		}

		void add_command( std::vector< std::uint8_t >& demo, std::int32_t tick, std::uint8_t slot,
		                  const std::vector< std::uint8_t >& body ) {
			add_frame( demo, 5, tick );
			demo.back( ) = slot;
			add_int( demo, tick );
			add_int( demo, static_cast< std::int32_t >( body.size( ) ) );
			demo.insert( demo.end( ), body.begin( ), body.end( ) );
		}

		// does a command with every field decode to them?
		bool decodes_every_field( const std::vector< std::uint8_t >& full ) {
			demos::usercmd_t command{ };
			const bool every = demos::decode_usercmd( full.data( ), full.size( ), command ) && command.m_number == 7 &&
			                   command.m_tick == 99 && command.m_angles.m_x == 10.5f &&
			                   command.m_angles.m_y == -90.0f && command.m_angles.m_z == 0.0f &&
			                   command.m_forward == 175.0f && command.m_side == -175.0f && command.m_up == 0.0f &&
			                   command.m_buttons == ( button_forward | button_jump ) && command.m_impulse == 201 &&
			                   command.m_weapon == 5 && command.m_weapon_subtype == 3 && command.m_mouse_x == -12 &&
			                   command.m_mouse_y == 34 && command.m_used == 0 && command.m_used_through == -300 &&
			                   command.m_unknown_42 == 1 && command.m_unknown_44 == 9;

			if( !every )
				std::printf( "    usercmds: every %d\n", every );

			return every;
		}

		// does a command with no field, or only some, leave the rest 0?
		bool decodes_missing_fields( ) {
			demos::usercmd_t command{ };

			// nothing there: every field 0. 17 bits, as the game writes it.
			command_writer_t empty;

			for( int field = 0; field < 17; ++field )
				empty.put( 0, 1 );

			command.m_number = 1;
			const bool none  = demos::decode_usercmd( empty.m_bytes.data( ), empty.m_bytes.size( ), command ) &&
			                  command.m_number == 0 && command.m_forward == 0.0f && command.m_buttons == 0 &&
			                  command.m_weapon == 0 && command.m_mouse_y == 0;

			// some: a weapon without its subtype, then the mouse's y only.
			command_writer_t mixed;
			mixed.field( true, 40, 32 );
			mixed.field( false, 0, 32 );
			mixed.field_float( false, 0.0f );
			mixed.field_float( true, 45.0f );

			for( int field = 0; field < 4; ++field )
				mixed.field_float( false, 0.0f );

			mixed.field( true, button_use, 32 );
			mixed.field( false, 0, 8 );
			mixed.field( true, 2047, 11 );
			mixed.field( false, 0, 6 );
			mixed.field( false, 0, 16 );
			mixed.field( true, static_cast< std::uint16_t >( -1 ), 16 );

			for( int field = 0; field < 4; ++field )
				mixed.put( 0, 1 );

			const bool some = demos::decode_usercmd( mixed.m_bytes.data( ), mixed.m_bytes.size( ), command ) &&
			                  command.m_number == 40 && command.m_tick == 0 && command.m_angles.m_y == 45.0f &&
			                  command.m_buttons == button_use && command.m_weapon == 2047 &&
			                  command.m_weapon_subtype == 0 && command.m_mouse_x == 0 && command.m_mouse_y == -1;

			if( !( none && some ) )
				std::printf( "    usercmds: none %d some %d\n", none, some );

			return none && some;
		}

		// is each demo's command read in order, and found by tick and slot?
		bool reads_demo_commands( ) {
			// a demo's commands in order, two slots on one tick.
			std::vector< std::uint8_t > demo = demo_bytes( "mp_coop_doors", 100 );
			add_command( demo, -1, 0, full_command( 1, 1, 0 ) );  // before the sync tick: left out
			add_command( demo, 2, 0, full_command( 2, 2, button_forward ) );
			add_command( demo, 3, 0, full_command( 3, 3, button_jump ) );
			add_command( demo, 3, 1, full_command( 4, 3, button_use ) );
			add_packet( demo, 2, 4, { 1.0f, 1.0f, 1.0f }, 0 );
			add_command( demo, 6, 0, full_command( 5, 6, 0 ) );
			add_frame( demo, 7, 7 );
			std::vector< demos::demo_usercmd_t > commands;
			const bool read = demos::read_usercmds( demo.data( ), demo.size( ), commands ) && commands.size( ) == 4 &&
			                  commands[ 0 ].m_tick == 2 && commands[ 2 ].m_slot == 1 &&
			                  commands[ 3 ].m_command.m_number == 5;

			// the one for a tick is the last up to it.
			const auto* before  = demos::usercmd_at( commands, 1 );
			const auto* between = demos::usercmd_at( commands, 5 );
			const auto* exact   = demos::usercmd_at( commands, 6 );
			const auto* other   = demos::usercmd_at( commands, 99, 1 );
			const bool  looked  = !before && between && between->m_command.m_number == 3 && exact &&
			                    exact->m_command.m_number == 5 && other && other->m_command.m_number == 4;

			if( !( read && looked ) )
				std::printf( "    usercmds: read %d looked %d\n", read, looked );

			return read && looked;
		}

		// does a command cut short keep what came before, and end a demo's read?
		bool refuses_cut_commands( const std::vector< std::uint8_t >& full ) {
			demos::usercmd_t command{ };

			// cut short inside the tick: the number is kept, false.
			const std::vector< std::uint8_t > short_body( full.begin( ), full.begin( ) + 6 );
			const bool cut = !demos::decode_usercmd( short_body.data( ), short_body.size( ), command ) &&
			                 command.m_number == 7 && command.m_tick == 0 &&
			                 !demos::decode_usercmd( nullptr, 0, command );

			// one cut short ends the read with what came before.
			std::vector< demos::demo_usercmd_t > commands;
			std::vector< std::uint8_t >          broken = demo_bytes( "mp_coop_doors", 100 );
			add_command( broken, 2, 0, full_command( 2, 2, 0 ) );
			add_command( broken, 3, 0, short_body );
			const bool refused = !demos::read_usercmds( broken.data( ), broken.size( ), commands ) &&
			                     commands.size( ) == 1;

			if( !( cut && refused ) )
				std::printf( "    usercmds: cut %d refused %d\n", cut, refused );

			return cut && refused;
		}

		// user commands decode field by field, and a demo's are read by tick.
		bool test_usercmds( ) {
			const std::vector< std::uint8_t > full = full_command( 7, 99, button_forward | button_jump );

			return decodes_every_field( full ) && decodes_missing_fields( ) && reads_demo_commands( ) &&
			       refuses_cut_commands( full );
		}

		constexpr test_t tests[]{
		    { "demos usercmds", test_usercmds },
		    { "demos values", test_demo_values },
		    { "demos header", test_header },
		    { "demos playback ticks", test_playback_ticks },
		    { "demos names", test_names },
		    { "demos positions", test_positions },
		    { "coop demo", test_coop_demo },
		    { "demos command lag", test_command_lag },
		    { "demos partner signals", test_partner_signals },
		    { "demos partner carried", test_partner_carried },
		    { "demos prune", test_prune },
		    { "demos recording", test_recording },
		    { "demos finished demo", test_finished_demo },
		    { "demos run names", test_run_names },
		    { "demos run prune", test_run_prune },
		    { "demos run recording", test_run_recording },
		    { "demos chapter run", test_chapter_run },
		    { "demos run through loads", test_run_through_loads },
		    { "demos keep setting", test_keep_setting },
		    { "demos watched run", test_watched_run },
		    { "demos watched run's recorded splits", test_watched_recorded_splits },
		    { "demos watched board run's segments", test_watched_board_segments },
		    { "demos run start", test_run_start },
		    { "demos first packet tick", test_first_packet_tick },
		    { "demos even playback", test_even_playback },
		    { "demos even demo", test_even_demo },
		    { "demos start fix parity", test_start_fix_parity },
		    { "demos start fix stop", test_start_fix_stop },
		    { "demos start fix seek", test_start_fix_seek },
		    { "demos aligned jump ticks", test_aligned_tick },
		    { "demos start", test_demo_start },
		    { "demos command matching", test_command_matching },
		    { "demos command settings", test_command_settings },
		    { "demos stamp messages", test_stamp_messages },
		    { "demos stamp reading", test_stamp_reading },
		    { "demos stamp missing hashes", test_stamp_missing_hashes },
		    { "demos stamp signature keys", test_stamp_signature_keys },
		    { "demos stamp files", test_stamp_files },
		    { "demos stamps", test_stamps },
		    { "demos run save stamps", test_run_save_stamps },
		    { "demos dropped stamps", test_dropped_stamps },
		    { "demos setting stamps", test_setting_stamps },
		    { "demos modpack stamps", test_modpack_stamps },
		    { "demos input stamps", test_input_stamps },
		    { "demos place stamps", test_place_stamps },
		};
	}

	// demos tests go here, in this file only.
	test_table_t demos_tests( ) noexcept {
		return make_table( tests );
	}
}
