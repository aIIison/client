#include "boards/board_runs.h"
#include "config.h"
#include "demo_files/demo_carried.h"
#include "demo_files/demo_entities.h"
#include "demo_files/demo_lag.h"
#include "demo_files/demo_positions.h"
#include "demo_files/demo_reader.h"
#include "demo_files/demo_runner.h"
#include "demo_files/demo_signals.h"
#include "demo_files/demo_usercmds.h"
#include "demo_recorder_data.h"
#include "demo_recording_test_support.h"
#include "demos/demo_commands.h"
#include "demos/demo_rows.h"
#include "demos/demo_signature.h"
#include "demos/demo_stamps.h"
#include "demos/demo_start.h"
#include "demos/demo_timing.h"
#include "demos/demo_values.h"
#include "demos/demos.h"
#include "demos/stamp_summary.h"
#include "demos/watched_run.h"
#include "events.h"
#include "run/rules.h"
#include "settings/settings_model.h"
#include "store.h"
#include "test_demo_files.h"
#include "test_support.h"
#include "tests.h"
#include "text.h"
#include "ticks.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <limits>
#include <string>
#include <system_error>
#include <vector>

namespace p2sr::tests {
	namespace {
		namespace fs = std::filesystem;

		// sets the header's sign-on length to everything written so far.
		void end_signon( std::vector< std::uint8_t >& bytes ) {
			const std::int32_t length = static_cast< std::int32_t >( bytes.size( ) - sizeof( sdk::demoheader_t ) );
			std::memcpy( bytes.data( ) + 16 + 1044 + 8, &length, sizeof( length ) );
		}

		// adds a console command frame.
		void add_console_command( std::vector< std::uint8_t >& bytes, std::int32_t tick, const char* line ) {
			add_frame( bytes, sdk::dem_consolecmd, tick );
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
			add_packet( saved, sdk::dem_signon, 19388, { }, 4 );
			add_frame( saved, sdk::dem_datatables, 19390 );
			saved.insert( saved.end( ), 4, 0 );
			end_signon( saved );
			add_frame( saved, sdk::dem_synctick, 0 );
			add_packet( saved, sdk::dem_packet, 0, { }, 4 );
			add_packet( saved, sdk::dem_packet, 1404, { }, 4 );
			add_console_command( saved, -19458, "setpause nomsg" );  // paused and unpaused: plays on
			add_console_command( saved, -19458, "unpause nomsg" );
			add_frame( saved, sdk::dem_stop, -19458 );

			return saved;
		}

		// a coop level's: paused at 5024 for good, its stop at 5211.
		std::vector< std::uint8_t > paused_demo( ) {
			std::vector< std::uint8_t > coop = demo_bytes( "mp_coop_start", 5211 );
			end_signon( coop );
			add_frame( coop, sdk::dem_synctick, 0 );
			add_packet( coop, sdk::dem_packet, 5020, { }, 4 );
			add_console_command( coop, 5024, "setpause nomsg" );
			add_packet( coop, sdk::dem_packet, 5070, { }, 4 );
			add_frame( coop, sdk::dem_stop, 5211 );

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
			add_frame( bytes, sdk::dem_synctick, 0 );
			add_packet( bytes, sdk::dem_packet, 0, { }, 4 );
			add_packet( bytes, sdk::dem_packet, 1750, { }, 4 );
			add_frame( bytes, sdk::dem_stop, -552 );
			std::vector< std::uint8_t > whole = demo_bytes( "sp_a1_intro6", 556 );
			end_signon( whole );
			add_packet( whole, sdk::dem_packet, 550, { }, 4 );
			add_frame( whole, sdk::dem_stop, 556 );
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
			sdk::demoheader_t                 header{ };
			const bool                        read = demos::parse_header( bytes.data( ), bytes.size( ), header ) &&
			                  header.demoprotocol == sdk::DEMO_PROTOCOL && header.networkprotocol == 2001 &&
			                  std::strcmp( header.mapname, "sp_a1_intro2" ) == 0 &&
			                  std::strcmp( header.gamedirectory, "portal2" ) == 0 && header.playback_ticks == 565 &&
			                  header.playback_frames == 282 && header.signonlength == 12345 &&
			                  header.playback_time > 9.41f && header.playback_time < 9.42f;

			std::vector< std::uint8_t > wrong        = bytes;
			wrong[ 0 ]                               = 'X';
			std::vector< std::uint8_t > unterminated = bytes;
			std::memset( unterminated.data( ) + offsetof( sdk::demoheader_t, mapname ), 'a', sizeof( header.mapname ) );

			return read && !demos::parse_header( wrong.data( ), wrong.size( ), header ) &&
			       !demos::parse_header( bytes.data( ), bytes.size( ) - 1, header ) &&
			       !demos::parse_header( unterminated.data( ), unterminated.size( ), header ) &&
			       !demos::parse_header( nullptr, 0, header );
		}

		// a demo with every kind of command around four packets, two of them left out.
		std::vector< std::uint8_t > every_command_demo( ) {
			std::vector< std::uint8_t > bytes = demo_bytes( "sp_a1_intro2", 565 );
			add_packet( bytes, sdk::dem_signon, -1, { 9.0f, 9.0f, 9.0f }, 40 );
			add_frame( bytes, sdk::dem_datatables, -1 );
			add_int( bytes, 3 );
			bytes.insert( bytes.end( ), 3, 0 );
			add_frame( bytes, sdk::dem_synctick, 0 );
			add_packet( bytes, sdk::dem_packet, 0, { 1.0f, 2.0f, 64.0f }, 10 );
			add_frame( bytes, sdk::dem_usercmd, 1 );
			add_int( bytes, 7 );
			add_int( bytes, 2 );
			bytes.insert( bytes.end( ), 2, 0 );
			add_frame( bytes, sdk::dem_consolecmd, 1 );
			add_int( bytes, 4 );
			bytes.insert( bytes.end( ), { 'j', 'u', 'm', 0 } );
			add_frame( bytes, sdk::dem_customdata, 1 );
			add_int( bytes, 0 );
			add_int( bytes, 1 );
			bytes.push_back( 0 );
			add_frame( bytes, sdk::dem_stringtables, 1 );
			add_int( bytes, 0 );
			add_packet( bytes, sdk::dem_packet, 1, { 3.0f, 4.0f, 128.0f }, 0 );
			add_packet( bytes, sdk::dem_packet, -5, { 5.0f, 5.0f, 5.0f }, 0 );  // before the run: left out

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
			add_packet( unknown, sdk::dem_packet, 0, { 1.0f, 1.0f, 1.0f }, 0 );
			add_frame( unknown, 42, 1 );
			const bool refused = !demos::read_positions( unknown.data( ), unknown.size( ), positions ) &&
			                     positions.size( ) == 1;

			// a negative length, then bytes that aren't a demo.
			std::vector< std::uint8_t > negative = demo_bytes( "sp_a1_intro2", 565 );
			add_frame( negative, sdk::dem_consolecmd, 0 );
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
			add_frame( bytes, sdk::dem_stop, 2 );
			add_packet( bytes, sdk::dem_packet, 3, { 7.0f, 7.0f, 7.0f }, 0 );  // after the stop: never read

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
			add_frame( demo, sdk::dem_synctick, 0 );

			return demo;
		}

		// two packets on a tick, then none; a user command with each.
		std::vector< std::uint8_t > clumped_demo( std::uint32_t players ) {
			std::vector< std::uint8_t > demo = recorded_start( players );

			for( std::int32_t tick = 1; tick <= 200; ++tick ) {
				add_server_packet( demo, tick + tick % 2, static_cast< std::uint32_t >( 5000 + tick ),
				                   { static_cast< float >( tick ) * 4.0f, 0.0f, 0.0f } );
				add_frame( demo, sdk::dem_usercmd, tick + tick % 2 );
				add_int( demo, tick );
				add_int( demo, 0 );
			}

			add_frame( demo, sdk::dem_stop, 201 );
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
			demos::walk_frames( demo.data( ), demo.size( ), sizeof( sdk::demoheader_t ), false, check );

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
			add_frame( coop, sdk::dem_synctick, 0 );
			add_server_packet( coop, 1, 100, { } );
			add_server_packet( coop, 2, 101, { } );
			add_frame( coop, sdk::dem_stop, 2 );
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

		bool test_names( ) {
			// 1700000000 is 2023-11-14 22:13:20 UTC.
			// no '.' but the extension's: playdemo would take ".41" as one.
			return demos::file_name( "sp_a1_intro2", 1700000000, 565 ) == "sp_a1_intro2_20231114-221320_9-41.dem" &&
			       demos::file_name( "sp_a1_intro2", 1700000000, -1 ) == "sp_a1_intro2_20231114-221320_reset.dem" &&
			       demos::file_name( "mp_coop_doors", 0, 5708 ) == "mp_coop_doors_19700101-000000_1-35-13.dem" &&
			       demos::file_name( "sp_a1_intro1", 951782400, 0 ) == "sp_a1_intro1_20000229-000000_0-00.dem";
		}

		// the folders of a workshop map's name are in none of its demos': each file stays in the folder it goes to.
		bool test_workshop_names( ) {
			const char* map = "workshop/2488879006770265357/1715200959";

			return demos::file_name( map, 1700000000, 565 ) == "1715200959_20231114-221320_9-41.dem" &&
			       demos::file_name( "workshop\\123\\my_map", 1700000000, -1 ) == "my_map_20231114-221320_reset.dem" &&
			       demos::recording_name( map, 12 ) == "p2sr_1715200959_12" &&
			       demos::recording_name( "sp_a1_intro2", 1 ) == "p2sr_sp_a1_intro2_1" &&
			       demos::run_demo_name( 2, "workshop/123/my_map" ) == "02_my_map.dem";
		}

		// what the game can't open or play a demo by is '_' in every name: a letter outside ASCII, in UTF-8 or a code
		// page, a quote and a semicolon. a space and a dot stay.
		bool test_plain_names( ) {
			return demos::recording_name( "workshop/123/caf\xC3\xA9 2.0", 1 ) == "p2sr_caf__ 2.0_1" &&
			       demos::file_name( "workshop/123/\"my\";map", 1700000000, 565 ) ==
			           "_my__map_20231114-221320_9-41.dem" &&
			       demos::run_demo_name( 2, "caf\xE9" ) == "02_caf_.dem";
		}

		// a long map name is cut: with the longest time behind it the file still has a name that Rename takes, and the
		// index holds all of it, also a run's.
		bool test_long_names( ) {
			const std::string  map     = "workshop/2488879006770265357/" + std::string( 200, 'm' );
			const std::int32_t longest = ( std::numeric_limits< std::int32_t >::max )( );
			const std::string  first   = demos::file_name( map.c_str( ), 1700000000, longest );
			const std::string  file    = first.substr( 0, first.size( ) - 4 ) + "_99.dem";
			const std::string  run     = demos::run_folder( "fullgame:sp", 1700000000, longest ) + "/" +
			                        demos::run_demo_name( 100, map.c_str( ) );

			// the card's field starts out with the file's own name, and takes it back, also one with a number.
			char name[ demos::max_demo_name + 1 ]{ };
			char target[ sizeof( demo_t::m_file ) ]{ };
			demos::demo_name( file.c_str( ), name, sizeof( name ) );
			const bool renames = demos::rename_target( file.c_str( ), name, target, sizeof( target ) ) &&
			                     target == file;

			const bool fits = file.size( ) == demos::max_demo_name + 4 && run.size( ) < sizeof( demo_t::m_file );

			if( !( renames && fits ) )
				std::printf( "  renames=%d fits=%d %s\n", renames, fits, file.c_str( ) );

			return renames && fits;
		}

		// a run's folder and its demos' names.
		bool test_run_names( ) {
			return demos::run_folder( "fullgame:sp", 1700000000, 565 ) == "fullgame/sp/20231114-221320_9-41" &&
			       demos::run_folder( "sp_ch2", 1700000000, -1 ) == "fullgame/sp_ch2/20231114-221320_reset" &&
			       demos::run_folder( "fullgame:../x y", 1700000000, -1 ) == "fullgame/___x_y/20231114-221320_reset" &&
			       demos::run_folder( nullptr, 1700000000, -1 ) == "fullgame/unknown/20231114-221320_reset" &&
			       demos::run_demo_name( 1, "sp_a1_intro1" ) == "01_sp_a1_intro1.dem" &&
			       demos::run_demo_name( 12, "sp_a2_intro" ) == "12_sp_a2_intro.dem" &&
			       demos::run_demo_name( 2, "workshop/123/my_map" ) == "02_my_map.dem";
		}

		// does the name have this stamp? the mark is what stands between the start and a number.
		bool stamped( const char* name, std::int64_t started_at, std::int32_t ticks, const char* mark ) {
			const std::string   text{ name };
			demos::name_stamp_t stamp{ };

			const bool read = demos::read_stamp( text, stamp ) && stamp.m_started_at == started_at &&
			                  stamp.m_ticks == ticks && text.substr( stamp.m_mark, stamp.m_mark_length ) == mark;

			if( !read )
				std::printf( "  %s was read wrong\n", name );

			return read;
		}

		// the client reads its own names: when it started, how it ended, and past the number of a name that was taken.
		bool test_stamps( ) {
			const bool read = stamped( "sp_a1_intro2_20231114-221320_9-41", 1700000000, 565, "9-41" ) &&
			                  stamped( "my_map_2_20231114-221320_1-35-13_2", 1700000000, 5708, "1-35-13" ) &&
			                  stamped( "20231114-221320_reset", 1700000000, -1, "reset" ) &&
			                  stamped( "fullgame/sp_ch2/20231114-221320_reset_12", 1700000000, -1, "reset" );

			demos::name_stamp_t stamp{ };
			bool                refused = true;

			for( const char* name : { "", "_", "_2", "reset", "sp_a1_intro2", "x_reset", "20231114-221320", "20231114-221320_2",
			                          "20231114-221320_9.41", "20231114-221320_9-4", "20231114_221320_9-41",
			                          "x20231114-221320_9-41", "20231114-221320_9-41_x", "20231114-221320_-41" } ) {
				if( !demos::read_stamp( name, stamp ) )
					continue;

				std::printf( "  %s was read\n", name );
				refused = false;
			}

			// a run keeps its number when it gets its time, and is one attempt all along.
			const char* reset = "fullgame/sp/20231114-221320_reset_2";
			const char* timed = "fullgame/sp/20231114-221320_26-08_2";
			const bool  named = demos::timed_folder( reset, 1565, default_interval_per_tick ) == timed;
			const bool  one   = demos::attempt_of( ( std::string{ reset } + "/01_a.dem" ).c_str( ) ) ==
			                 demos::attempt_of( ( std::string{ timed } + "/02_b.dem" ).c_str( ) );
			const bool apart = demos::attempt_of( "fullgame/sp/20231114-221320_reset/01_a.dem" ) !=
			                   demos::attempt_of( "fullgame/sp/20231114-221320_reset_2/01_a.dem" );

			if( !( named && one && apart ) )
				std::printf( "  named=%d one=%d apart=%d\n", named, one, apart );

			return read && refused && named && one && apart;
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

		// a run's folder is pruned whole, and never when it holds a PB. runs and loose demos are counted apart.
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

			// keep one: the newest folder and z stay; b's folder goes whole, y goes.
			const std::vector< std::string > prune    = demos::to_prune( index, 8, 1 );
			const std::vector< std::string > expected = { "fullgame/sp/b_reset/02_b.dem",
			                                              "fullgame/sp/b_reset/01_a.dem", "y.dem" };

			// keep two: both folders and both loose demos.
			const bool passed = prune == expected && demos::to_prune( index, 8, 2 ).empty( ) &&
			                    demos::to_prune( index, 8, 0 ).empty( );
			if( !passed ) {
				for( const std::string& file : prune )
					std::printf( "  pruned %s\n", file.c_str( ) );
			}

			return passed;
		}

		demo_t demo_named( const std::string& file ) {
			demo_t demo{ };
			copy_text( demo.m_file, file );

			return demo;
		}

		// an unfinished coop run outlives all the attempts after it, and goes whole once too many runs came after it.
		bool test_unfinished_run_prune( ) {
			constexpr std::size_t run_demos{ 40 };
			constexpr std::size_t attempts{ 150 };
			constexpr std::size_t keep{ 100 };

			// newest first.
			std::vector< demo_t > index;

			for( std::size_t attempt = 0; attempt < attempts; ++attempt )
				index.push_back( demo_named( "attempt_" + std::to_string( attempt ) + ".dem" ) );

			for( std::size_t number = run_demos; number > 0; --number )
				index.push_back( demo_named( "fullgame/coop_amc/a_reset/" + std::to_string( number ) + ".dem" ) );

			// only attempts go.
			const std::vector< std::string > attempts_gone = demos::to_prune( index.data( ), index.size( ), keep );
			const bool                       run_stays     = attempts_gone.size( ) == attempts - keep &&
			                       std::none_of( attempts_gone.begin( ), attempts_gone.end( ),
			                                     []( const std::string& file ) { return demos::run_demo( file.c_str( ) ); } );

			// as many runs after it.
			for( std::size_t run = 0; run < keep; ++run )
				index.insert( index.begin( ), demo_named( "fullgame/coop_amc/b" + std::to_string( run ) + "_reset/1.dem" ) );

			const std::size_t gone = demos::to_prune( index.data( ), index.size( ), keep ).size( );

			return run_stays && gone == attempts - keep + run_demos && demos::to_prune( index.data( ), index.size( ), 0 ).empty( );
		}

		// only a run's folder is kept as one: in any other each demo counts, and a PB there keeps nothing but itself.
		bool test_folder_prune( ) {
			demo_t      index[ 6 ]{ };
			const char* files[]{ "workshop/12/map_d.dem",
			                     "fullgame/sp/a_reset/02_b.dem",
			                     "workshop/12/map_c.dem",
			                     "fullgame/sp/a_reset/01_a.dem",
			                     "workshop/12/map_b.dem",
			                     "workshop/12/map_a.dem" };  // newest first

			for( int entry = 0; entry < 6; ++entry )
				copy_text( index[ entry ].m_file, files[ entry ] );

			index[ 5 ].m_pb = true;

			// keep one: the map's newest, and the run.
			const std::vector< std::string > one{ "workshop/12/map_c.dem", "workshop/12/map_b.dem" };

			return demos::to_prune( index, 6, 1 ) == one &&
			       demos::to_prune( index, 6, 2 ) == std::vector< std::string >{ "workshop/12/map_b.dem" };
		}

		// the demos part over the rig's recorder and store; keep is "Demos to keep".
		bool start( recording_rig_t& rig, std::size_t keep = 0 ) {
			g_clock = 1700000000;

			return rig.m_store.open( rig.m_user.c_str( ) ) &&
			       rig.m_demos.install( { &rig.m_events, &rig.m_store, &rig.m_recorder, rig.m_user + "/demos", keep,
			                              []( ) { return g_clock; } } );
		}

		// only an automatic recording requested at the level start identifies its first demo to the timer.
		bool test_level_demo( ) {
			std::string            name;
			recording_rig_t        rig{ "level_demo" };
			demos::demos_sources_t sources{ &rig.m_events, nullptr, &rig.m_recorder, rig.m_user + "/demos", 0, &fixed_clock };
			sources.m_context    = &name;
			sources.m_level_demo = []( void* context, const char* demo ) { *static_cast< std::string* >( context ) = demo; };
			if( !rig.m_demos.install( sources ) )
				return false;

			rig.m_demos.switch_to( false );
			rig.m_events.dispatch( level_start_event_t{ "sp_a1_intro1", 20 } );
			const bool disabled = name.empty( );
			rig.m_demos.switch_to( true );
			rig.m_events.dispatch( level_start_event_t{ "sp_a1_intro2", 40 } );

			return disabled && !name.empty( ) && name == rig.m_recorder.m_name;
		}

		// a workshop map's attempts leave a demo each, beside the chambers' and under the map's file name, and
		// "Demos to keep" counts each: the newest stay, and the PB.
		bool test_workshop_recording( ) {
			recording_rig_t rig{ "demos_workshop" };
			const char*     map = "workshop/2488879006770265357/my_map";

			if( !start( rig, 2 ) )
				return false;

			// finished, then reset three times.
			rig.m_events.dispatch( level_start_event_t{ map, 100 } );
			rig.m_recorder.full_update( );
			const bool recording = rig.m_demos.recording( );
			rig.m_events.dispatch( cm_timer_stop_event_t{ 665, 565, true } );
			rig.m_demos.flush( );
			const bool watched = base_name( rig.m_demos.finished_demo( ) ) == "my_map_20231114-221320_9-41.dem";

			for( int attempt = 0; attempt < 3; ++attempt ) {
				++g_clock;
				rig.m_events.dispatch( level_start_event_t{ map, 100 } );
				rig.m_recorder.full_update( );
				rig.m_events.dispatch( restart_event_t{ map, 150 } );
				rig.m_demos.flush( );
				rig.reopen_store( );
			}

			// the files that stayed, and nothing beside them.
			const std::vector< std::string > expected{ "my_map_20231114-221320_9-41.dem",
			                                           "my_map_20231114-221322_reset.dem",
			                                           "my_map_20231114-221323_reset.dem" };

			const bool filed = names_in( rig.m_root / "demos" ) == expected &&
			                   names_in( rig.m_root / "game" ).empty( );

			// their rows, newest first, know the whole map.
			const std::vector< demo_t > rows    = demos::stored_demos( rig.m_store, map );
			bool                        indexed = rows.size( ) == 3 && rows[ 2 ].m_pb;

			for( std::size_t row = 0; indexed && row < rows.size( ); ++row )
				indexed = rows[ row ].m_file == expected[ 2 - row ];

			if( !( recording && watched && filed && indexed ) )
				std::printf( "  recording=%d watched=%d filed=%d indexed=%d\n", recording, watched, filed, indexed );

			return recording && watched && filed && indexed;
		}

		// a recording whose file can't be opened is none: it leaves nothing and has nothing to watch, and the next
		// level records again.
		bool test_no_file( ) {
			recording_rig_t rig{ "demos_no_file" };
			const fs::path  game  = rig.m_root / "game";
			demos::Demos&   demos = rig.m_demos;
			std::error_code error;

			if( !start( rig ) )
				return false;

			// the folder is gone as the file opens.
			fs::remove( game, error );
			rig.m_events.dispatch( level_start_event_t{ "sp_a1_intro2", 100 } );
			rig.m_recorder.full_update( );
			const bool stopped = !demos.recording( );
			rig.m_events.dispatch( cm_timer_stop_event_t{ 665, 565, true } );
			demos.flush( );
			const bool nothing = demos.finished_demo( ).empty( ) && names_in( rig.m_root / "demos" ).empty( ) &&
			                     demos::stored_demos( rig.m_store ).empty( );

			// it is back for the next attempt.
			fs::create_directory( game, error );
			++g_clock;
			rig.m_events.dispatch( restart_event_t{ "sp_a1_intro2", 700 } );
			rig.m_events.dispatch( level_start_event_t{ "sp_a1_intro2", 100 } );
			rig.m_recorder.full_update( );
			const bool again = demos.recording( );
			rig.m_events.dispatch( level_end_event_t{ "sp_a1_intro2", 300 } );
			demos.flush( );
			const bool filed = names_in( rig.m_root / "demos" ) ==
			                   std::vector< std::string >{ "sp_a1_intro2_20231114-221321_reset.dem" };

			if( !( stopped && nothing && again && filed ) )
				std::printf( "  stopped=%d nothing=%d again=%d filed=%d\n", stopped, nothing, again, filed );

			return stopped && nothing && again && filed;
		}

		// a run's recording that can't open its file for a level: the level's start begins another, the run's as well.
		bool test_no_file_in_run( ) {
			recording_rig_t rig{ "demos_no_file_in_run" };
			const fs::path  game  = rig.m_root / "game";
			demos::Demos&   demos = rig.m_demos;
			std::error_code error;

			if( !start( rig ) )
				return false;

			// the first map's file closes in the load, and the second's can't open.
			rig.m_events.dispatch( level_start_event_t{ "sp_a1_intro1", 100 } );
			rig.m_events.dispatch( timer_start_event_t{ timer_kind_t::fullgame, "sp_a1_intro1", "fullgame:sp", 160 } );
			rig.m_events.dispatch( level_end_event_t{ "sp_a1_intro1", 600 } );
			rig.m_recorder.sign_on_new( );
			demos.flush( );
			fs::remove( game, error );
			rig.m_recorder.full_update( );
			const bool stopped = !demos.recording( ) && demos.in_run( );

			// from the level's start on it can again.
			fs::create_directory( game, error );
			rig.m_events.dispatch( level_start_event_t{ "sp_a1_intro2", 700 } );
			rig.m_recorder.full_update( );
			const bool again = demos.recording( );
			rig.m_events.dispatch(
			    timer_finish_event_t{ timer_kind_t::fullgame, 1565, default_interval_per_tick, 1565.0 / 60.0 } );
			demos.flush( );

			const fs::path run   = rig.m_root / "demos" / "fullgame" / "sp" / "20231114-221320_26-08";
			const bool     filed = names_in( run ) ==
			                   std::vector< std::string >{ "01_sp_a1_intro1.dem", "02_sp_a1_intro2.dem" };

			if( !( stopped && again && filed ) )
				std::printf( "  stopped=%d again=%d filed=%d\n", stopped, again, filed );

			return stopped && again && filed;
		}

		void tell_undone( void* told, const char* path ) {
			*static_cast< std::string* >( told ) += "undone:" + std::string( path ) + ";";
		}

		// what the engine's recorder is followed with: once its file couldn't be opened, nothing records, and whoever
		// listens is told so without a file.
		bool test_recorder_failed( ) {
			DemoRecorderData                  recorder;
			std::string                       told;
			DemoRecorderData::file_listener_t listener{ };
			listener.m_context = &told;
			listener.m_undone  = &tell_undone;
			recorder.set_file_listener( listener );

			recorder.started( "p2sr_my_map_1" );
			const bool runs = recorder.recording( ).m_number == 1 && recorder.file_path( ) == "p2sr_my_map_1.dem";
			recorder.failed( );

			return runs && told == "undone:;" && recorder.recording( ).m_number == 0 && recorder.file_path( ).empty( );
		}

		// a stop before the recording's first file closes none: whoever listens is told that the recording is over. without a
		// recording there is nothing to tell.
		bool test_recorder_stopped( ) {
			DemoRecorderData                  recorder;
			std::string                       told;
			DemoRecorderData::file_listener_t listener{ };
			listener.m_context = &told;
			listener.m_undone  = &tell_undone;
			recorder.set_file_listener( listener );

			recorder.stopped( );
			const bool quiet = told.empty( );
			recorder.started( "p2sr_my_map_1" );
			recorder.stopped( );

			return quiet && told == "undone:;" && recorder.recording( ).m_number == 0;
		}

		// rows of an earlier version's workshop demos, which were never written, are gone once the part starts; a
		// chamber's and a run's stay.
		bool test_unwritten_rows( ) {
			recording_rig_t rig{ "demos_unwritten" };

			if( !rig.m_store.open( rig.m_user.c_str( ) ) )
				return false;

			index_demo( rig.m_store, "sp_a1_intro2_a.dem", "sp_a1_intro2", 565, ++g_clock, false );
			index_demo( rig.m_store, "workshop/12/my_map_a.dem", "workshop/12/my_map", 565, ++g_clock, false );
			index_demo( rig.m_store, "workshop/12/my_map_b.dem", "workshop/12/my_map", 565, ++g_clock, true );
			index_demo( rig.m_store, "fullgame/sp/a_reset/01_my_map.dem", "workshop/12/my_map", 565, ++g_clock, false );
			rig.m_store.close( );

			if( !start( rig ) )
				return false;

			rig.reopen_store( );
			const std::vector< demo_t > rows = demos::stored_demos( rig.m_store );

			return rows.size( ) == 2 && std::strcmp( rows[ 0 ].m_file, "fullgame/sp/a_reset/01_my_map.dem" ) == 0 &&
			       std::strcmp( rows[ 1 ].m_file, "sp_a1_intro2_a.dem" ) == 0;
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

			add_frame( demo, sdk::dem_usercmd, tick );
			add_int( demo, tick );
			add_int( demo, static_cast< std::int32_t >( message.size( ) ) );
			demo.insert( demo.end( ), message.begin( ), message.end( ) );
		}

		// what the recording player did, from the packets and the user commands between them.
		bool test_demo_values( ) {
			// forward and jump, a step, a portal, then a fall.
			std::vector< std::uint8_t > demo = demo_bytes( "sp_a1_intro2", 100 );
			add_packet( demo, sdk::dem_packet, 2, { 0.0f, 0.0f, 0.0f }, 0 );
			add_button_command( demo, 2, sdk::IN_FORWARD | sdk::IN_JUMP );
			add_button_command( demo, 3, sdk::IN_FORWARD );
			add_packet( demo, sdk::dem_packet, 4, { 6.0f, 0.0f, 0.0f }, 0 );
			add_packet( demo, sdk::dem_packet, 6, { 900.0f, 0.0f, 0.0f }, 0 );  // through a portal
			add_button_command( demo, 6, 0 );
			add_packet( demo, sdk::dem_packet, 8, { 900.0f, 0.0f, -3.0f }, 0 );
			add_frame( demo, sdk::dem_stop, 9 );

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
			                   walking.m_buttons == sdk::IN_FORWARD &&
			                   walking.m_buttons_seen == ( sdk::IN_FORWARD | sdk::IN_JUMP ) &&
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
			add_frame( demo, sdk::dem_usercmd, tick );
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
			                   command.m_buttons == ( sdk::IN_FORWARD | sdk::IN_JUMP ) && command.m_impulse == 201 &&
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

			mixed.field( true, sdk::IN_USE, 32 );
			mixed.field( false, 0, 8 );
			mixed.field( true, 2047, 11 );
			mixed.field( false, 0, 6 );
			mixed.field( false, 0, 16 );
			mixed.field( true, static_cast< std::uint16_t >( -1 ), 16 );

			for( int field = 0; field < 4; ++field )
				mixed.put( 0, 1 );

			const bool some = demos::decode_usercmd( mixed.m_bytes.data( ), mixed.m_bytes.size( ), command ) &&
			                  command.m_number == 40 && command.m_tick == 0 && command.m_angles.m_y == 45.0f &&
			                  command.m_buttons == sdk::IN_USE && command.m_weapon == 2047 &&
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
			add_command( demo, 2, 0, full_command( 2, 2, sdk::IN_FORWARD ) );
			add_command( demo, 3, 0, full_command( 3, 3, sdk::IN_JUMP ) );
			add_command( demo, 3, 1, full_command( 4, 3, sdk::IN_USE ) );
			add_packet( demo, sdk::dem_packet, 4, { 1.0f, 1.0f, 1.0f }, 0 );
			add_command( demo, 6, 0, full_command( 5, 6, 0 ) );
			add_frame( demo, sdk::dem_stop, 7 );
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
			const std::vector< std::uint8_t > full = full_command( 7, 99, sdk::IN_FORWARD | sdk::IN_JUMP );

			return decodes_every_field( full ) && decodes_missing_fields( ) && reads_demo_commands( ) &&
			       refuses_cut_commands( full );
		}

		// a workshop map's finish ends its demo with the time and the PB mark it is told, and the clean-up spares a PB's.
		bool test_workshop_finish( ) {
			recording_rig_t rig{ "demos_workshop_finish" };
			const char*     map = "workshop/2488879006770265357/My_Map";

			if( !start( rig, 1 ) )
				return false;

			// the attempt's demos: a reset at a death, then its last part, which is the PB.
			rig.m_events.dispatch( level_start_event_t{ map, 100 } );
			rig.m_recorder.full_update( );
			rig.m_events.dispatch( level_end_event_t{ map, 200 } );
			++g_clock;
			rig.m_events.dispatch( level_start_event_t{ map, 150 } );
			rig.m_recorder.full_update( );
			rig.m_demos.finish_workshop( 565, true, true );
			const bool over = !rig.m_demos.recording( );
			rig.m_demos.flush( );

			// what is played after the end isn't recorded, and a second finish changes nothing.
			rig.m_demos.finish_workshop( 100, true, false );
			rig.m_events.dispatch( level_end_event_t{ map, 900 } );
			rig.m_demos.flush( );

			// two slower ones: the older of them and the reset are over the limit.
			for( int attempt = 0; attempt < 2; ++attempt ) {
				++g_clock;
				rig.reopen_store( );
				rig.m_events.dispatch( level_start_event_t{ map, 100 } );
				rig.m_recorder.full_update( );
				rig.m_demos.finish_workshop( 600, false, false );
				rig.m_demos.flush( );
			}

			rig.reopen_store( );
			const std::vector< std::string > expected{ "My_Map_20231114-221323_10-00.dem",
			                                           "My_Map_last-part_20231114-221321_9-41.dem" };
			const std::vector< demo_t >      rows = demos::stored_demos( rig.m_store, map );

			checks_t check;
			check( over );
			check( names_in( rig.m_root / "demos" ) == expected );
			check( rows.size( ) == 2 && !rows[ 0 ].m_pb && rows[ 0 ].m_ticks == 600 );
			check( rows.size( ) == 2 && rows[ 1 ].m_pb && rows[ 1 ].m_ticks == 565 );

			return check.m_passed;
		}

		constexpr test_t tests[]{
		    { "demos workshop finish", test_workshop_finish },
		    { "demos usercmds", test_usercmds },
		    { "demos values", test_demo_values },
		    { "demos header", test_header },
		    { "demos playback ticks", test_playback_ticks },
		    { "demos names", test_names },
		    { "demos workshop names", test_workshop_names },
		    { "demos plain names", test_plain_names },
		    { "demos long names", test_long_names },
		    { "demos run names", test_run_names },
		    { "demos stamps in names", test_stamps },
		    { "demos positions", test_positions },
		    { "demos prune", test_prune },
		    { "demos run prune", test_run_prune },
		    { "demos unfinished run prune", test_unfinished_run_prune },
		    { "demos folder prune", test_folder_prune },
		    { "demos level recording", test_level_demo },
		    { "demos workshop recording", test_workshop_recording },
		    { "demos recording without a file", test_no_file },
		    { "demos run without a file", test_no_file_in_run },
		    { "demos recorder failed", test_recorder_failed },
		    { "demos recorder stopped without a file", test_recorder_stopped },
		    { "demos unwritten rows", test_unwritten_rows },
		    { "demos even playback", test_even_playback },
		    { "demos even demo", test_even_demo },
		};
	}

	// demos tests go here, in this file only.
	const add_tests_t add{ tests };
}
