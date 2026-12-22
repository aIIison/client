#include "press_ticks.h"

#include "../demos/demo_lag.h"
#include "../demos/demo_runner.h"

#include <algorithm>
#include <cstdlib>
#include <limits>

namespace p2sr::recorded_partner {
	namespace {
		using commands_t = std::vector< demos::demo_usercmd_t >;

		// a key down for some ticks of the run.
		struct press_t {
			std::int32_t m_tick;
			std::int32_t m_end;     // the first tick it is up again
			std::size_t  m_sent;    // the command that pressed it, in the order they were sent
			std::size_t  m_let_go;  // and the one that let go
			bool         m_known;   // its tick by its portal
		};

		bool down( const demos::demo_usercmd_t& command, std::uint32_t key ) noexcept {
			return ( command.m_command.m_buttons & key ) != 0;
		}

		// the run's tick a command ran on: none sooner than its own, but for one
		// that a packet of then already had (it shows what ran before its tick).
		std::int32_t ran_on( const replay_demo_t& demo, const demos::demo_usercmd_t& command ) noexcept {
			const auto to = demos::packet_after( demo.m_packets, command.m_command.m_number );
			if( to == demo.m_packets.end( ) )
				return command.m_tick;
			return std::min( std::max( command.m_tick, demos::ran_tick( demo.m_packets, command.m_command.m_number ) ), to->m_server - 1 );
		}

		// the place of a tick's command: one more of the command before it where
		// the client's clock skipped the tick. with none before it, the first.
		std::size_t command_on( commands_t& commands, std::int32_t tick ) {
			const demos::demo_usercmd_t* played = demos::usercmd_at( commands, tick );
			if( !played )
				return 0;
			const std::size_t at = static_cast< std::size_t >( played - commands.data( ) );
			if( played->m_tick == tick )
				return at;
			demos::demo_usercmd_t copy = *played;
			copy.m_tick                = tick;
			commands.insert( commands.begin( ) + static_cast< std::ptrdiff_t >( at ) + 1, copy );
			return at + 1;
		}

		std::vector< press_t > presses_of( const replay_demo_t& demo, const commands_t& sent, std::uint32_t key ) {
			std::vector< press_t > presses;
			for( std::size_t index = 0; index < sent.size( ); ++index ) {
				const bool was = index > 0 && down( sent[ index - 1 ], key ), now = down( sent[ index ], key );
				// one down before the first command was pressed then.
				if( now && !was )
					presses.push_back( { index > 0 ? ran_on( demo, sent[ index ] ) : sent[ index ].m_tick, std::numeric_limits< std::int32_t >::max( ), index, sent.size( ), false } );
				else if( was && !now ) {
					presses.back( ).m_end    = ran_on( demo, sent[ index ] );
					presses.back( ).m_let_go = index;
				}
			}
			return presses;
		}

		// the shots of the portals the host's demo saw come up.
		void by_portals( const replay_demo_t& demo, const commands_t& sent, std::int32_t portal, std::vector< press_t >& presses ) {
			const std::uint8_t host   = demo.m_robot == robot_t::blue ? demos::seen_by_orange : demos::seen_by_blue;
			const auto         number = [ & ]( std::size_t index ) { return sent[ index ].m_command.m_number; };
			for( const demos::gate_t& gate : demo.m_gates ) {
				if( gate.m_kind != demos::gate_kind_t::portal || gate.m_owner != portal_owner( demo.m_robot ) || gate.m_portal != portal || ( gate.m_seen & host ) == 0 )
					continue;
				const auto to = std::find_if( demo.m_packets.begin( ), demo.m_packets.end( ), [ & ]( const demos::server_tick_t& packet ) { return packet.m_server >= gate.m_open; } );
				if( to == demo.m_packets.begin( ) || to == demo.m_packets.end( ) )
					continue;
				const std::int32_t before = ( to - 1 )->m_acknowledged, last = to->m_acknowledged, made = gate.m_open - 1;
				press_t*           shot = nullptr;
				press_t*           held = nullptr;
				for( press_t& press : presses ) {
					if( number( press.m_sent ) <= before ) {
						if( press.m_let_go == sent.size( ) || number( press.m_let_go ) > before )
							held = &press;
					} else if( number( press.m_sent ) <= last && !press.m_known && ( !shot || std::abs( press.m_tick - made ) < std::abs( shot->m_tick - made ) ) )
						shot = &press;
				}
				if( !shot && held && made - held->m_tick < 2 )
					shot = held;
				if( shot ) {
					shot->m_tick  = made;
					shot->m_known = true;
				} else if( held ) {
					// the gun fired again: up after the first shot, and down for this one.
					press_t again = *held;
					again.m_tick  = made;
					again.m_known = true;
					while( again.m_sent + 1 < sent.size( ) && number( again.m_sent + 1 ) <= last && ran_on( demo, sent[ again.m_sent ] ) < made )
						++again.m_sent;
					held->m_end = held->m_tick + 1;
					presses.insert( presses.begin( ) + ( held - presses.data( ) ) + 1, again );
				}
			}
		}

		void play( commands_t& commands, const commands_t& sent, std::uint32_t key, std::vector< press_t >& presses ) {
			// a key is up for a tick between two presses: a portal's keeps its tick.
			for( std::size_t index = presses.size( ); index-- > 1; ) {
				if( !presses[ index - 1 ].m_known )
					presses[ index - 1 ].m_tick = std::min( presses[ index - 1 ].m_tick, presses[ index ].m_tick - 2 );
			}
			for( std::size_t index = 1; index < presses.size( ); ++index ) {
				presses[ index ].m_tick    = std::max( presses[ index ].m_tick, presses[ index - 1 ].m_tick + 2 );
				presses[ index - 1 ].m_end = std::min( presses[ index - 1 ].m_end, presses[ index ].m_tick - 1 );
			}
			for( demos::demo_usercmd_t& command : commands ) {
				command.m_command.m_buttons &= ~key;
				// what a use that comes later is of comes with it.
				if( key == button_use && std::any_of( presses.begin( ), presses.end( ), [ & ]( const press_t& press ) {
					    return command.m_tick >= sent[ press.m_sent ].m_tick && command.m_tick < press.m_tick;
				    } ) )
					command.m_command.m_used = command.m_command.m_used_through = 0;
			}
			const std::int32_t last = commands.back( ).m_tick;
			for( const press_t& press : presses ) {
				if( press.m_tick > last )
					break;
				const demos::demo_usercmd_t& made  = sent[ press.m_sent ];
				const std::int32_t           end   = std::max( press.m_end, press.m_tick + 1 );
				const std::size_t            first = command_on( commands, press.m_tick ), up = end > last ? commands.size( ) : command_on( commands, end );
				for( std::size_t index = first; index < up; ++index )
					commands[ index ].m_command.m_buttons |= key;
				if( commands[ first ].m_tick != press.m_tick )
					continue;
				demos::usercmd_t& command = commands[ first ].m_command;
				command.m_angles          = made.m_command.m_angles;
				if( key != button_use || press.m_tick <= made.m_tick || command.m_used != 0 )
					continue;
				// it is often only in the command after the press (Catapult Catch's
				// orange at 565).
				const demos::demo_usercmd_t& next = sent[ std::min( press.m_sent + 1, sent.size( ) - 1 ) ];
				const demos::usercmd_t&      of   = made.m_command.m_used != 0 ? made.m_command : next.m_command;
				command.m_used                    = of.m_used;
				command.m_used_through            = of.m_used_through;
			}
		}

		void time_jumps( replay_demo_t& demo, const commands_t& sent, const demos::robot_track_t& partner ) {
			// the game has a player on the ground who is no further over it and
			// rises no faster (CategorizePosition, Source SDK 2013).
			constexpr float ground_reach{ 2.0f }, ground_rise{ 140.0f };
			std::int32_t    jumped{ std::numeric_limits< std::int32_t >::min( ) };
			for( std::size_t index = 1; index < partner.m_grounds.size( ); ++index ) {
				const demos::track_ground_t &stood = partner.m_grounds[ index - 1 ], &off = partner.m_grounds[ index ];
				if( off.m_entity != -1 || stood.m_entity == -1 )
					continue;
				const auto to = std::find_if( demo.m_packets.begin( ), demo.m_packets.end( ), [ & ]( const demos::server_tick_t& packet ) { return packet.m_server >= off.m_tick; } );
				if( to == demo.m_packets.begin( ) || to == demo.m_packets.end( ) )
					continue;
				const demos::runner_state_t* after = demos::runner_at( demo.m_runner_states, to->m_server );
				if( !after || !after->m_jumped )
					continue;
				// the press that ran between the packets around it.
				std::size_t press{ 1 };
				while( press < sent.size( ) && ( sent[ press ].m_command.m_number <= ( to - 1 )->m_acknowledged || !down( sent[ press ], button_jump ) || down( sent[ press - 1 ], button_jump ) ) )
					++press;
				if( press >= sent.size( ) || sent[ press ].m_command.m_number > to->m_acknowledged )
					continue;
				// its path between a guest's packets leaves the ground on a tick of its
				// own. pressed sooner than that, the game lands it again and forgets
				// the jump; later, there is no ground left to jump from.
				std::int32_t made = ( to - 1 )->m_server - 1;
				path_t       path{ };
				float        floor{ std::numeric_limits< float >::max( ) };
				for( std::int32_t tick = made; tick < off.m_tick && path_at( demo.m_moments, tick, path ); ++tick ) {
					if( path.m_position.m_z <= floor ) {
						floor = path.m_position.m_z;
						made  = tick;
					}
				}
				while( made < to->m_server && path_at( demo.m_moments, made, path ) && path.m_position.m_z <= floor + ground_reach && path.m_velocity.m_z <= ground_rise )
					++made;
				const std::int32_t from = std::max( std::min( sent[ press ].m_tick, made - 1 ), jumped + 1 );
				std::size_t        at   = command_on( demo.m_commands, made );
				demo.m_commands[ at ].m_command.m_buttons |= button_jump;
				while( at-- > 0 && demo.m_commands[ at ].m_tick >= from )
					demo.m_commands[ at ].m_command.m_buttons &= ~static_cast< std::uint32_t >( button_jump );
				jumped = made;
			}
		}
	}

	void time_presses( replay_demo_t& demo, const demos::robot_track_t& partner ) {
		commands_t& commands = demo.m_commands;
		if( demo.m_packets.empty( ) || commands.empty( ) )
			return;
		commands_t sent = commands;
		std::stable_sort( sent.begin( ), sent.end( ), []( const demos::demo_usercmd_t& left, const demos::demo_usercmd_t& right ) {
			return left.m_command.m_number < right.m_command.m_number;
		} );
		std::size_t kept{ };
		for( std::size_t index = 0; index < commands.size( ); ++index ) {
			if( index + 1 == commands.size( ) || commands[ index + 1 ].m_tick != commands[ index ].m_tick )
				commands[ kept++ ] = commands[ index ];
		}
		commands.resize( kept );

		time_jumps( demo, sent, partner );
		// a shot's view goes over that of a use on the same tick.
		for( const std::uint32_t key : { button_use, button_attack, button_attack2 } ) {
			std::vector< press_t > presses = presses_of( demo, sent, key );
			if( key != button_use )
				by_portals( demo, sent, key == button_attack ? 1 : 2, presses );
			play( commands, sent, key, presses );
		}
	}
}
