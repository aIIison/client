#include "tests.h"
#include "address.h"
#include "coop/coop_spawn.h"
#include "engine_signatures.h"
#include "feature_table.h"
#include "fixes.h"
#include "fixes_signatures.h"
#include "coop/hide_sar_chat.h"
#include "json.h"
#include "fixes_test_support.h"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <utility>

namespace p2sr::tests {
	namespace {
		// SAR's sync lines and its hello are hidden; every other chat line is kept, also one with SAR's bytes later in
		// the text.
		bool test_sar_chat_filter( ) {
			for( const char* hidden :
			     { "&^!$", "&^!%abc", "&^?$\x01\x02", "&^?%0123",
			       "&^@$Yes hello I also have \x07SourceAutoRecord\x07 thank you",
			       "Hello! I have \x07SourceAutoRecord\x07, a plugin mainly used for speedrunning.",
			       "Hello! I have SourceAutoRecord, a plugin mainly used for speedrunning.\n",
			       // SAR 1.12.2.2 to 1.12.4: type and payload
			       "!SAR:srtimer:", "!SAR:srtimer:AB12#00#FF\n", "!SAR:__sync:ready#00", "!SAR:coop-name:Name",
			       // SAR 1.12.5 to 1.13.0-pre3: sender first, blue and orange
			       "!SAR:b:srtimer:x1#2A", "!SAR:o:nettoast:Split#20time#3A", "!SAR:o:teleport:" } ) {
				if( !sar_chat_line( hidden ) )
					return false;
			}

			for( const char* kept : { "",
			                          "gg",
			                          "&^",
			                          "&^!",
			                          "&^!x",
			                          " &^!$",
			                          "nice &^!$ there",
			                          "lol &^@$",
			                          "Hello! I have SourceAutoRecord",
			                          "Hello! I have SourceAutoRecord, a plugin mainly used for speedrunning. me too",
			                          "hello! i have sourceautorecord, a plugin mainly used for speedrunning.",
			                          "!SAR",
			                          "!SAR:",
			                          "!SAR:srtimer",
			                          "!SAR::x",
			                          "!SAR:b:",
			                          "!SAR:b::x",
			                          "!SAR:x:srtimer:1",
			                          "!sar:srtimer:1",
			                          " !SAR:srtimer:1",
			                          "gg !SAR:srtimer:1",
			                          "!SAR:srtimer:nice split",
			                          "!SAR:srtimer:1 2",
			                          "!SAR:srtimer:#4",
			                          "!SAR:srtimer:#4g",
			                          "!SAR:srtimer:#4a",
			                          "!SAR:srtimer:1\n\n",
			                          "!SAR:srtimer:1!",
			                          "!SAR: is a plugin",
			                          "!SAR:Srtimer:1" } ) {
				if( sar_chat_line( kept ) )
					return false;
			}

			return !sar_chat_line( nullptr );
		}

		// adds `length` bytes of a message being packed.
		void append_bytes( std::uint8_t* bytes, std::size_t& size, const char* value, std::size_t length ) {
			std::memcpy( bytes + size, value, length );
			size += length;
		}

		// a SayText2 message as the game packs it: the bytes in little-endian
		// words, read lowest bit first, from any bit of a word.
		bool test_say_text2_text( ) {
			// pack a chat line as the game does.
			const char   text[]{ "&^!$sync" };
			std::uint8_t bytes[ 64 ]{ };
			std::size_t  size{ };

			append_bytes( bytes, size, "\x02\x01", 2 );                           // sender 2, a chat line
			append_bytes( bytes, size, "\x01Portal2_Coloured_Chat_Format", 30 );  // the format, with its zero
			append_bytes( bytes, size, "partner", 8 );                            // the name
			append_bytes( bytes, size, text, sizeof( text ) );                    // the text
			append_bytes( bytes, size, "\0\0", 2 );                               // two empty parameters
			std::uint32_t words[ sizeof( bytes ) / 4 ]{ };
			std::memcpy( words, bytes, sizeof( bytes ) );
			const std::size_t word_count = ( size + 3 ) / 4;

			// from the start, with the first word loaded as the game loads it.
			char         out[ 32 ]{ };
			bit_reader_t reader{ words[ 0 ], 32, words + 1, words + word_count };
			if( !say_text2_text( reader, out, sizeof( out ) ) || std::strcmp( out, text ) != 0 ||
			    !sar_chat_line( out ) )
				return false;

			// the same message 3 bits into a word: the reads cross words.
			std::uint32_t shifted[ sizeof( words ) / 4 + 1 ]{ };

			for( std::size_t index = 0; index < word_count; ++index ) {
				shifted[ index ] |= words[ index ] << 3;
				shifted[ index + 1 ] |= words[ index ] >> 29;
			}

			bit_reader_t late{ shifted[ 0 ] >> 3, 29, shifted + 1, shifted + word_count + 1 };
			if( !say_text2_text( late, out, sizeof( out ) ) || std::strcmp( out, text ) != 0 )
				return false;

			// cut to fit, still a prefix.
			char cut[ 6 ]{ };

			if( !say_text2_text( reader, cut, sizeof( cut ) ) || std::strcmp( cut, "&^!$s" ) != 0 )
				return false;

			// a message that ends inside the text can't be read, so it is shown.
			bit_reader_t ended{ words[ 0 ], 32, words + 1, words + 11 };
			return !say_text2_text( ended, out, sizeof( out ) );
		}

		// the Windows client's two functions.
		bool coop_hud_on_windows( const game::fixes_signatures_t& game ) {
			// CHudMultiplayerBasicInfo::ShouldDraw, 0x103b2d00.
			static constexpr std::uint8_t should_draw[]{
			    0x8b, 0x0d, 0xcc, 0x9c, 0x9a, 0x10, 0x85, 0xc9, 0x74, 0x28, 0x8b, 0x01, 0x8b, 0x90,
			    0x84, 0x00, 0x00, 0x00, 0xff, 0xd2, 0x84, 0xc0, 0x74, 0x1a, 0x8b, 0x0d, 0x88, 0xaf,
			    0xa0, 0x10, 0x8b, 0x01, 0x8b, 0x90, 0x0c, 0x01, 0x00, 0x00, 0xff, 0xd2, 0x84, 0xc0,
			    0x75, 0x06, 0xb8, 0x01, 0x00, 0x00, 0x00, 0xc3, 0x33, 0xc0, 0xc3 };

			// CHudChat::MsgFunc_SayText2, 0x10138000.
			static constexpr std::uint8_t say_text2[]{ 0x55, 0x8b, 0xec, 0x81, 0xec, 0x04, 0x0f, 0x00, 0x00,
			                                           0x53, 0x56, 0x8b, 0x75, 0x08, 0x89, 0x4d, 0xfc, 0x8b,
			                                           0x4e, 0x14, 0x57, 0x83, 0xf9, 0x08, 0x7c, 0x60 };

			return matches_recorded( game.coop_score_should_draw, should_draw, sizeof( should_draw ) ) &&
			       matches_recorded( game.chat_say_text2, say_text2, sizeof( say_text2 ) );
		}

		// the same two in client.so.
		bool coop_hud_on_linux( const game::fixes_signatures_t& game ) {
			// client.so: the ShouldDraw copy at 0xd29eb0 and the 13 bytes after
			// it, and MsgFunc_SayText2 at 0xb294f0.
			static constexpr std::uint8_t linux_should_draw[]{
			    0xa1, 0x30, 0xc4, 0x95, 0x01, 0x85, 0xc0, 0x74, 0x3f, 0x83, 0xec, 0x18, 0x8b, 0x10, 0x50, 0xff, 0x92,
			    0x88, 0x00, 0x00, 0x00, 0x83, 0xc4, 0x10, 0x84, 0xc0, 0x75, 0x0c, 0x31, 0xc0, 0x83, 0xc4, 0x0c, 0xc3,
			    0x8d, 0xb6, 0x00, 0x00, 0x00, 0x00, 0xa1, 0x58, 0xae, 0x8f, 0x01, 0x83, 0xec, 0x0c, 0x8b, 0x10, 0x50,
			    0xff, 0x92, 0x10, 0x01, 0x00, 0x00, 0x83, 0xc4, 0x10, 0x83, 0xf0, 0x01, 0x83, 0xc4, 0x0c, 0xc3, 0x8d,
			    0x74, 0x26, 0x00, 0x90, 0x31, 0xc0, 0xc3, 0x8d, 0x74, 0x26, 0x00, 0x90, 0x53, 0x83, 0xec, 0x20 };
			static constexpr std::uint8_t linux_say_text2[]{
			    0x55, 0x57, 0x56, 0x53, 0x81, 0xec, 0x1c, 0x1b, 0x00, 0x00, 0x8b, 0x9c, 0x24, 0x34,
			    0x1b, 0x00, 0x00, 0x8b, 0x43, 0x14, 0x8b, 0x53, 0x10, 0x83, 0xf8, 0x07, 0x89, 0x54,
			    0x24, 0x04, 0x0f, 0x8f, 0x6c, 0x01, 0x00, 0x00, 0x8b, 0x73, 0x1c, 0x8b, 0x4b, 0x18 };
			return matches_recorded( game.coop_score_should_draw, linux_should_draw, sizeof( linux_should_draw ) ) &&
			       matches_recorded( game.chat_say_text2, linux_say_text2, sizeof( linux_say_text2 ) );
		}

		// the coop score and chat signatures against both clients (docs/re/coop_hud.md); both rows are on by default,
		// allowed in runs and served by Fixes.
		bool test_coop_hud( ) {
			const game::fixes_signatures_t& game = game::portal2_fixes_signatures( );

			// exactly one OS's bytes match.
			const bool on_windows = coop_hud_on_windows( game );
			const bool on_linux   = coop_hud_on_linux( game );
			if( on_windows == on_linux )
				return false;

			// the two rows.
			for( const feature_t which : { feature_t::hide_coop_score, feature_t::hide_sar_chat } ) {
				const auto& row = feature_info( which );
				if( row.m_default != 1 || row.m_maximum != 1 || row.m_run_status != run_status_t::allowed ||
				    row.m_group != feature_group_t::client || !fixes_row( static_cast< std::size_t >( which ) ) )
					return false;
			}

			return true;
		}

		// ---- coop_spawn_fix ---------------------------------------------------

		// orange's respawn think runs on the server's tick plus the lead, however far ahead orange's own clock is: on
		// its own tick it would run 0 to 8 ticks off.
		bool test_coop_spawn_respawn( ) {
			// however far ahead orange's clock is, the respawn lands on the same server tick.
			for( std::int32_t ahead = 0; ahead <= 8; ++ahead ) {
				SpawnPacer   pacer;
				std::int32_t think = 1000 + ahead + 120;  // orange's clock: 2 s after its death
				std::int32_t respawned{ };

				for( std::int32_t tick = 1000; tick < 1200 && !respawned; ++tick ) {
					if( !pacer.tick( tick, life_respawnable, think ) ) {
						// held: the game never runs it on orange's clock.
						if( think != -1 )
							return false;

						continue;
					}

					if( pacer.think_tick( ) != tick + spawn_lead_ticks )
						return false;

					respawned = tick;
					pacer.thought( life_alive, think );
				}

				if( respawned != 1000 + ahead + 120 - spawn_lead_ticks )
					return false;

				// the drop's first command runs on the respawn's clock, as if
				// the game hadn't paused.
				std::int32_t tick_base = 99999;
				bool         paused    = true;
				if( !pacer.command( true, tick_base, paused ) || tick_base != respawned + spawn_lead_ticks || paused ||
				    pacer.command( false, tick_base, paused ) )
					return false;
			}

			// a think already due runs at once, on the clock of the tick plus
			// the lead; a think the respawn sets again is held again.
			SpawnPacer   pacer;
			std::int32_t think = 50;
			if( !pacer.tick( 100, life_respawnable, think ) || pacer.think_tick( ) != 106 )
				return false;

			think = 300;
			pacer.thought( life_respawnable, think );

			if( think != -1 || pacer.held_think( ) != 300 )
				return false;

			// alive, the partner's own think is left alone.
			think = 400;
			return !pacer.tick( 101, life_alive, think ) && think == 400 && pacer.held_think( ) == 0;
		}

		// how PhysicsSimulate is told to run the oldest commands only.
		bool test_coop_spawn_simulate( ) {
			const spawn_simulate_t usual = paced_simulate( 1, 1 ), all = paced_simulate( 5, 2 ),
			                       held = paced_simulate( 0, 4 ), late = paced_simulate( -1, 3 ),
			                       one = paced_simulate( 1, 4 ), three = paced_simulate( 3, 5 ),
			                       none = paced_simulate( 0, 0 );

			return !usual.m_hold && usual.m_sim_ticks == 0 && !all.m_hold && all.m_sim_ticks == 0 && held.m_hold &&
			       late.m_hold && !one.m_hold && one.m_sim_ticks == 4 && !three.m_hold && three.m_sim_ticks == 3 &&
			       !none.m_hold && none.m_sim_ticks == 0;
		}

		// what one host drop came to.
		struct spawn_drop_t {
			bool         m_ok{ true };
			std::int32_t m_announced{ };  // the tick the schedule went out
			std::int32_t m_respawned{ };  // the server tick of the respawn
			std::int32_t m_landed{ };     // the server tick of the landing
			std::int32_t m_drop_ticks{ };
			std::int32_t m_first{ };  // the first paced command
		};

		// the server's side of one host drop.
		struct spawn_server_t {
			static constexpr std::int32_t drop_commands{ 72 };

			SpawnPacer   m_pacer;
			spawn_drop_t m_drop;
			std::int32_t m_next_command{ 500 };
			std::int32_t m_tick_base{ 900 };
			std::int32_t m_waiting{ };  // orange's commands not run yet
			std::int32_t m_ran_in_drop{ };

			// alive before: its commands run as they come.
			void run_alive( ) {
				for( std::int32_t tick = 880; tick < 900; ++tick ) {
					std::int32_t think = -1;
					m_pacer.tick( tick, life_alive, think );
					m_pacer.announce( tick, life_alive );
					bool paused{ };
					m_drop.m_ok = m_drop.m_ok && m_pacer.command( true, m_tick_base, paused ) &&
					              !m_pacer.simulate( tick, 1, true ).m_hold;
					m_pacer.ran( tick, m_next_command++, true, ++m_tick_base );
				}
			}

			// how many of the waiting commands this tick runs.
			std::int32_t commands_to_run( std::int32_t tick ) {
				const spawn_simulate_t step = m_pacer.simulate( tick, m_waiting, true );
				if( step.m_hold )
					return 0;

				return step.m_sim_ticks ? m_waiting - ( step.m_sim_ticks - 1 ) : m_waiting;
			}

			// runs them on the respawn's clock, unpaused, until the drop has landed.
			void run_commands( std::int32_t tick, std::int32_t run ) {
				for( ; run > 0; --run, --m_waiting ) {
					bool paused = true;
					if( !m_pacer.command( true, m_tick_base, paused ) || paused ||
					    ( m_ran_in_drop == 0 && m_tick_base != m_drop.m_respawned + spawn_lead_ticks ) )
						m_drop.m_ok = false;

					++m_tick_base;
					const bool landed = ++m_ran_in_drop >= drop_commands;
					if( m_pacer.ran( tick, m_next_command++, landed, m_tick_base ) )
						m_drop.m_landed = tick;
				}
			}
		};

		// one host drop: orange dies, the schedule goes out, its commands come in bursts and the server runs one per
		// tick, earliest first, so the 72 command drop takes 71 server ticks, as measured in game.
		spawn_drop_t run_spawn_drop( const std::int32_t* bursts, std::size_t burst_count ) {
			spawn_server_t server;
			server.run_alive( );

			// dead at tick 900, its respawn set for tick 1010 on its clock.
			std::int32_t think = 1010;
			std::uint8_t life  = life_respawnable;

			for( std::int32_t tick = 900, index = 0; tick < 1200 && !server.m_drop.m_landed; ++tick, ++index ) {
				// the respawn.
				if( server.m_pacer.tick( tick, life, think ) ) {
					life = life_alive;
					server.m_pacer.thought( life, think );
					server.m_drop.m_respawned = tick;
					server.m_tick_base        = 0;
				}

				// the schedule goes out.
				if( server.m_pacer.announce( tick, life ) ) {
					server.m_pacer.sent( true );
					server.m_drop.m_announced = tick;
					server.m_drop.m_first     = server.m_pacer.schedule( ).m_first_command;
				}

				server.m_waiting += bursts[ static_cast< std::size_t >( index ) % burst_count ];
				const std::int32_t run = server.commands_to_run( tick );

				// held until the start, then one a tick: the buffer from the
				// dead time keeps it fed.
				if( server.m_drop.m_respawned && tick >= server.m_drop.m_respawned && run != 1 )
					server.m_drop.m_ok = false;

				if( !server.m_drop.m_respawned && run != 0 )
					server.m_drop.m_ok = false;

				server.run_commands( tick, run );
			}

			server.m_drop.m_drop_ticks = server.m_pacer.drop_ticks( );
			return server.m_drop;
		}

		// a pause stops the pacing; orange's client is told once.
		bool pause_stops_pacing( ) {
			SpawnPacer   pacer;
			std::int32_t think = -1;
			pacer.tick( 10, life_alive, think );
			pacer.ran( 10, 40, true, 50 );
			think = 200;
			pacer.tick( 11, life_respawnable, think );

			if( !pacer.announce( 11, life_respawnable ) )
				return false;

			pacer.sent( true );

			if( !pacer.pacing( ) || !pacer.simulate( 12, 3, true ).m_hold || pacer.simulate( 13, 3, false ).m_hold ||
			    pacer.pacing( ) || !pacer.take_stop( ) || pacer.take_stop( ) )
				return false;

			return true;
		}

		// a schedule that didn't go out paces nothing; one too close to the respawn isn't sent; a reset tells orange.
		bool unsent_schedule_paces_nothing( ) {
			SpawnPacer   late;
			std::int32_t think = -1;
			late.tick( 10, life_alive, think );
			late.ran( 10, 40, true, 50 );
			think = 18;
			late.tick( 11, life_respawnable, think );

			if( late.announce( 11, life_respawnable ) )
				return false;

			think = 200;
			late.tick( 12, life_respawnable, think );

			if( !late.announce( 12, life_respawnable ) )
				return false;

			late.sent( false );

			if( late.pacing( ) || late.simulate( 13, 3, true ).m_hold )
				return false;

			late.announce( 13, life_respawnable );
			late.sent( true );
			late.reset( );

			return !late.pacing( ) && late.held_think( ) == 0 && late.take_stop( );
		}

		bool test_coop_spawn_drop( ) {
			// steady, bursty, and long gaps: orange's connection doesn't matter.
			static constexpr std::int32_t steady[]{ 1 };
			static constexpr std::int32_t bursty[]{ 0, 2, 0, 3, 1, 0, 0, 2 };
			static constexpr std::int32_t gaps[]{ 0, 0, 0, 0, 5, 0, 0, 3 };

			for( const auto& [ bursts, count ] :
			     { std::pair{ steady, std::size( steady ) }, std::pair{ bursty, std::size( bursty ) },
			       std::pair{ gaps, std::size( gaps ) } } ) {
				const spawn_drop_t drop = run_spawn_drop( bursts, count );
				if( !drop.m_ok || drop.m_announced != 900 || drop.m_first != 520 ||
				    drop.m_respawned != 1010 - spawn_lead_ticks || drop.m_drop_ticks != 71 ||
				    drop.m_landed != drop.m_respawned + 71 )
					return false;
			}

			// what stops the pacing, and what never starts it.
			return pause_stops_pacing( ) && unsent_schedule_paces_nothing( );
		}

		// the full update hold: notice, hold, and its ways out.
		bool test_coop_spawn_hold( ) {
			using step_t     = spawn_hold_step_t;
			const bool start = spawn_hold_step( true, 0.25f, false, false, -1, 0.0f ) == step_t::notice &&
			                   spawn_hold_step( true, 0.1f, false, false, -1, 0.0f ) == step_t::none &&
			                   spawn_hold_step( false, 0.5f, false, false, -1, 0.0f ) == step_t::none &&
			                   spawn_hold_step( true, 0.5f, true, false, -1, 0.0f ) == step_t::none;
			const bool notice =
			    spawn_hold_step( true, 0.25f, false, false, 0, 0.0f ) == step_t::none &&
			    spawn_hold_step( true, 0.25f, false, false, spawn_hold_notice_frames - 1, 0.0f ) == step_t::none &&
			    spawn_hold_step( true, 0.25f, false, false, spawn_hold_notice_frames, 0.0f ) == step_t::hold &&
			    spawn_hold_step( false, 0.25f, false, false, 2, 0.0f ) == step_t::release &&
			    spawn_hold_step( true, 0.25f, true, false, 2, 0.0f ) == step_t::release;
			const bool hold = spawn_hold_step( true, 0.25f, true, true, 4, 1.0f ) == step_t::none &&
			                  spawn_hold_step( false, 0.25f, true, true, 4, 1.0f ) == step_t::resume &&
			                  spawn_hold_step( true, 0.25f, true, true, 4, spawn_hold_seconds ) == step_t::resume &&
			                  spawn_hold_step( true, 0.25f, false, true, 4, 1.0f ) == step_t::release;

			return start && notice && hold;
		}

		// orange's client: the acknowledged command follows the schedule.
		bool test_coop_spawn_prediction( ) {
			const spawn_schedule_t schedule{ 501, 2000 };
			if( scheduled_command( schedule, 1990 ) != 500 || scheduled_command( schedule, 2000 ) != 501 ||
			    scheduled_command( schedule, 2010 ) != 511 || schedule_over( schedule, 2000 + spawn_pace_ticks - 1 ) ||
			    !schedule_over( schedule, 2000 + spawn_pace_ticks ) )
				return false;

			// held commands aren't acknowledged; never below the last snapshot's.
			std::int32_t ack = 510;
			if( !correct_acknowledged( schedule, 1999, 495, ack ) || ack != 500 )
				return false;

			ack = 510;
			if( !correct_acknowledged( schedule, 1999, 505, ack ) || ack != 505 )
				return false;

			ack = 505;
			if( correct_acknowledged( schedule, 1999, 505, ack ) || ack != 505 )
				return false;

			// on schedule, or late commands that ran at once: nothing changes.
			ack = 511;
			if( correct_acknowledged( schedule, 2010, 509, ack ) || ack != 511 )
				return false;

			ack = 505;
			if( correct_acknowledged( schedule, 2010, 504, ack ) || ack != 505 )
				return false;

			// the schedule is over.
			ack = 900;
			if( correct_acknowledged( schedule, 2000 + spawn_pace_ticks, 495, ack ) || ack != 900 )
				return false;

			char line[ 32 ];
			return format_spawn_schedule( schedule, line, sizeof( line ) ) &&
			       std::strcmp( line, "schedule 501 2000" ) == 0 && !format_spawn_schedule( schedule, line, 8 );
		}

		// outside the game nothing is installed, taken or counted.
		bool coop_spawn_stays_out( ) {
			CoopSpawn              fix;
			ConsoleCommandRegistry commands;
			fix.set_enabled( true );
			const char* const words[]{ "schedule", "501", "2000" };

			// no modules: install fails and no line is taken.
			if( fix.install( portal2_modules_t{ }, Portal2Interfaces{ }, commands ) || fix.installed( ) ||
			    fix.receive( 3, words ) )
				return false;

			// a frame counts nothing.
			game_state_t state{ };
			state.m_coop_role = coop_role_t::host;
			fix.frame( state, 0.016f );
			char text[ 160 ];
			fix.describe( text, sizeof( text ) );

			if( std::strstr( text, "0 respawns" ) == nullptr )
				return false;

			return true;
		}

		// server.dll and engine.dll.
		bool coop_spawn_on_windows( const game::fixes_signatures_t& game, const game::engine_signatures_t& engine ) {
			// server.dll deb9fc30: CPortal_Player's constructor up to its
			// vtable (0x10670b2c) and next field store.
			static constexpr std::uint8_t constructor[]{ 0x55, 0x8b, 0xec, 0x51, 0x53, 0x56, 0x57, 0x8b, 0xf1, 0xe8,
			                                             0x72, 0xf9, 0xff, 0xff, 0xc7, 0x86, 0x58, 0x13, 0x00, 0x00,
			                                             0xa8, 0xe8, 0x66, 0x10, 0xc7, 0x06, 0x2c, 0x0b, 0x67, 0x10,
			                                             0xc7, 0x86, 0x20, 0x12, 0x00, 0x00, 0x1c, 0x0b, 0x67, 0x10 };

			// engine.dll 49ac3268: CL_PreprocessEntities' acknowledgement sums.
			static constexpr std::uint8_t acks[]{
			    0xe8, 0x04, 0xc2, 0x00, 0x00, 0x8d, 0xb0, 0x0c, 0x4a, 0x00, 0x00, 0xe8, 0xf9, 0xc1, 0x00,
			    0x00, 0x8b, 0x36, 0x2b, 0xb0, 0x04, 0x4a, 0x00, 0x00, 0xe8, 0xec, 0xc1, 0x00, 0x00, 0x8b,
			    0xb8, 0xc4, 0x00, 0x00, 0x00, 0xe8, 0xe1, 0xc1, 0x00, 0x00, 0x2b, 0xb8, 0x08, 0x4a, 0x00,
			    0x00, 0x8b, 0x0d, 0xdc, 0x01, 0x50, 0x10, 0x8b, 0x19, 0x57, 0xe8, 0xcd, 0xc1, 0x00, 0x00 };

			// the same in engine.dll a9c3aa41, build 27196539: the
			// prediction comes through edx, not ecx.
			static constexpr std::uint8_t new_acks[]{
			    0xe8, 0xb9, 0xc2, 0x00, 0x00, 0x8d, 0xb0, 0x0c, 0x4a, 0x00, 0x00, 0xe8, 0xae, 0xc2, 0x00,
			    0x00, 0x8b, 0x36, 0x2b, 0xb0, 0x04, 0x4a, 0x00, 0x00, 0xe8, 0xa1, 0xc2, 0x00, 0x00, 0x8b,
			    0xb8, 0xc4, 0x00, 0x00, 0x00, 0xe8, 0x96, 0xc2, 0x00, 0x00, 0x2b, 0xb8, 0x08, 0x4a, 0x00,
			    0x00, 0x8b, 0x15, 0xdc, 0x01, 0x50, 0x10, 0x8b, 0x1a, 0x57, 0xe8, 0x82, 0xc2, 0x00, 0x00 };
			return matches_recorded( game.portal_player_constructor, constructor, sizeof( constructor ) ) &&
			       Address( constructor ).at< std::uint32_t >( game.xref_portal_player_vtable ) == 0x10670b2cu &&
			       matches_recorded( game.client_state_acks, acks, sizeof( acks ) ) &&
			       matches_recorded( game.client_state_acks, new_acks, sizeof( new_acks ) ) &&
			       Address( acks ).at< std::int32_t >( game.xref_client_state_command_ack ) == 0x4a0c &&
			       Address( acks ).at< std::int32_t >( game.xref_client_state_last_command_ack ) == 0x4a04 &&
			       Address( acks ).at< std::int32_t >( game.xref_client_state_server_tick ) == 0xc4 &&
			       game.player_physics_simulate_slot == 108 && game.player_run_command_slot == 453 &&
			       engine.base_entity_think_slot == 51 && game.prediction_packet_slot == 4;
		}

		// server.so and engine.so.
		bool coop_spawn_on_linux( const game::fixes_signatures_t& game, const game::engine_signatures_t& engine ) {
			// server.so cf5326a7: CPortal_Player's constructor storing its
			// vtable (0xde3b10) and three base vtables.
			static constexpr std::uint8_t linux_constructor[]{
			    0x8b, 0x45, 0x08, 0x83, 0xec, 0x0c, 0xc7, 0x00, 0x10, 0x3b, 0xde, 0x00, 0x05, 0xdc, 0x13, 0x00, 0x00,
			    0xc7, 0x80, 0x5c, 0xfe, 0xff, 0xff, 0x84, 0x43, 0xde, 0x00, 0xc7, 0x80, 0x84, 0xfe, 0xff, 0xff, 0x98,
			    0x43, 0xde, 0x00, 0xc7, 0x80, 0x8c, 0xfe, 0xff, 0xff, 0xb8, 0x43, 0xde, 0x00, 0xc7, 0x40, 0x94 };

			// engine.so 3bdd4bf7: CL_PreprocessEntities' acknowledgement sums.
			static constexpr std::uint8_t linux_acks[]{
			    0xe8, 0x71, 0x09, 0x01, 0x00, 0x8b, 0x98, 0xf0, 0x49, 0x00, 0x00, 0xe8, 0x66, 0x09,
			    0x01, 0x00, 0x2b, 0x98, 0xe8, 0x49, 0x00, 0x00, 0xe8, 0x5b, 0x09, 0x01, 0x00, 0x8b,
			    0xb0, 0xb8, 0x00, 0x00, 0x00, 0xe8, 0x50, 0x09, 0x01, 0x00, 0x8b, 0x3d, 0xf4, 0xa8,
			    0xa8, 0x00, 0x2b, 0xb0, 0xec, 0x49, 0x00, 0x00, 0x8b, 0x07, 0x8b, 0x68, 0x14 };
			return matches_recorded( game.portal_player_constructor, linux_constructor, sizeof( linux_constructor ) ) &&
			       Address( linux_constructor ).at< std::uint32_t >( game.xref_portal_player_vtable ) == 0xde3b10u &&
			       matches_recorded( game.client_state_acks, linux_acks, sizeof( linux_acks ) ) &&
			       Address( linux_acks ).at< std::int32_t >( game.xref_client_state_command_ack ) == 0x49f0 &&
			       Address( linux_acks ).at< std::int32_t >( game.xref_client_state_last_command_ack ) == 0x49e8 &&
			       Address( linux_acks ).at< std::int32_t >( game.xref_client_state_server_tick ) == 0xb8 &&
			       game.player_physics_simulate_slot == 109 && game.player_run_command_slot == 454 &&
			       engine.base_entity_think_slot == 52 && game.prediction_packet_slot == 5;
		}

		// outside the game it installs nothing and takes no line; the
		// signatures match the recorded bytes of the OS's binaries.
		bool test_coop_spawn_install( ) {
			const game::engine_signatures_t& engine = game::portal2_engine_signatures( );
			const game::fixes_signatures_t&  game   = game::portal2_fixes_signatures( );
			if( !coop_spawn_stays_out( ) )
				return false;

			// one OS's bytes, offsets and slots all hold.
			return coop_spawn_on_windows( game, engine ) || coop_spawn_on_linux( game, engine );
		}

		constexpr test_t tests[]{
		    { "fixes_sar_chat_filter", test_sar_chat_filter },
		    { "fixes_say_text2_text", test_say_text2_text },
		    { "fixes_coop_hud", test_coop_hud },
		    { "fixes_coop_spawn_respawn", test_coop_spawn_respawn },
		    { "fixes_coop_spawn_simulate", test_coop_spawn_simulate },
		    { "fixes_coop_spawn_drop", test_coop_spawn_drop },
		    { "fixes_coop_spawn_hold", test_coop_spawn_hold },
		    { "fixes_coop_spawn_prediction", test_coop_spawn_prediction },
		    { "fixes_coop_spawn_install", test_coop_spawn_install },
		};
	}

	test_table_t coop_fixes_tests( ) noexcept {
		return make_table( tests );
	}
}
