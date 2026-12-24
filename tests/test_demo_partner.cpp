#include "blake3.h"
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
#include "demos/demo_commands.h"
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
#include "tests.h"
#include "text.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace p2sr::tests {
	namespace {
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
			const bool                  refused = !demos::read_signals( broken.data( ), broken.size( ), signals ) && signals.empty( );
			std::vector< std::uint8_t > single  = demo_bytes( "sp_a1_intro1", 10 );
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
		void add_carry_info( std::vector< std::uint8_t >& bytes, std::uint32_t slot, std::uint32_t players ) {
			bit_writer_t info;
			info.put( 8, 6 );
			info.put( 0, 162 );
			info.put( slot, 8 );  // slot 1: entity 2, whose carrying the packets set
			info.put( players, 8 );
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
		                      bool baseline_in_packet = false, std::uint32_t players = 2 ) {
			add_carry_info( bytes, slot, players );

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

			std::int32_t m_holder{ 2 };  // the entity of the player who holds it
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

		// the player, with what they hold.
		void add_holding_player( bit_writer_t& entities, std::int32_t entity, const carry_packet_t& packet ) {
			entities.put( static_cast< std::uint32_t >( packet.m_holder - entity - 1 ), 6 );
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
				entity = packet.m_holder;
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

		// the only player of a single player demo carries it too.
		bool single_player_carry_read( ) {
			std::vector< std::uint8_t > demo = demo_bytes( "sp_a2_bridge_intro", 200 );
			add_carry_start( demo, 0, false, 1 );
			add_carry_packet( demo, { 1100, -1, true, -1, { 1.0f, 2.0f, 3.0f }, 90.0f, -1, 1 } );
			add_carry_packet( demo, { 1110, carried_cube, false, -1, { -1.0f, 0.0f, 0.0f }, 0.0f, -1, 1 } );
			add_carry_packet( demo, { 1119, carried_none, false, -1, { 8.0f, 2.0f, 1.0f }, 100.0f, -1, 1 } );
			add_frame( demo, 7, 200 );

			std::vector< demos::carried_t > carried;

			return demos::read_carried( demo.data( ), demo.size( ), carried ) && carried.size( ) == 1 &&
			       carried[ 0 ].m_entity == 5 && carried[ 0 ].m_picked == 1110 && carried[ 0 ].m_dropped == 1119;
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
			const bool                      others = demos::read_carried( other.data( ), other.size( ), carried, &taken ) &&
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
			return carries_read( ) && single_player_carry_read( ) && others_carry_read( ) && later_cubes_read( );
		}

		constexpr test_t tests[]{
		    { "coop demo", test_coop_demo },
		    { "demos command lag", test_command_lag },
		    { "demos partner signals", test_partner_signals },
		    { "demos partner carried", test_partner_carried },
		};
	}

	// coop demo tests go here, in this file only.
	test_table_t demo_partner_tests( ) noexcept {
		return make_table( tests );
	}
}
