#include "press_ticks.h"

#include "demo_files/demo_lag.h"
#include "demo_files/demo_runner.h"

#include <algorithm>
#include <cstdlib>
#include <limits>
#include <tuple>
#include <utility>

namespace p2sr::recorded_partner {
	namespace {
		using commands_t = std::vector< demos::demo_usercmd_t >;

		// a key down for some ticks of the run.
		struct press_t {
			std::int32_t m_tick;
			std::int32_t m_end;       // the first tick it is up again
			std::size_t  m_sent;      // the command that pressed it, in the order they were sent
			std::size_t  m_let_go;    // and the one that let go
			bool         m_known;     // its tick by the host's demo
			std::int32_t m_until{ };  // no sooner up than this: what it uses comes later
		};

		// the command that says what a use is of, which can come after the press.
		struct named_t {
			std::int32_t m_tick;
			std::size_t  m_sent;
			std::size_t  m_press;
			bool         m_known;  // its tick by the host's demo
		};

		bool down( const demos::demo_usercmd_t& command, std::uint32_t key ) noexcept {
			return ( command.m_command.m_buttons & key ) != 0;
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

			demos::demo_usercmd_t copy    = *played;
			copy.m_tick                   = tick;
			copy.m_command.m_used         = 0;
			copy.m_command.m_used_through = 0;
			commands.insert( commands.begin( ) + static_cast< std::ptrdiff_t >( at ) + 1, copy );

			return at + 1;
		}

		// the host's demo has the tick a press ran on; it is down as long as it was.
		void put( press_t& press, std::int32_t tick ) noexcept {
			if( press.m_end != std::numeric_limits< std::int32_t >::max( ) )
				press.m_end += tick - press.m_tick;

			press.m_tick  = tick;
			press.m_known = true;
		}

		// two between two packets are the presses' in turn.
		void in_turn( std::vector< press_t >& presses ) {
			std::vector< std::int32_t > ticks;

			for( const press_t& press : presses ) {
				if( press.m_known )
					ticks.push_back( press.m_tick );
			}

			std::sort( ticks.begin( ), ticks.end( ) );

			auto tick = ticks.begin( );

			for( press_t& press : presses ) {
				if( press.m_known )
					put( press, *tick++ );
			}
		}

		std::uint8_t host_sees( const replay_demo_t& demo ) noexcept {
			return demo.m_robot == robot_t::blue ? demos::seen_by_orange : demos::seen_by_blue;
		}

		std::vector< press_t > presses_of( const replay_demo_t& demo, const commands_t& sent, std::uint32_t key ) {
			std::vector< press_t > presses;

			for( std::size_t index = 0; index < sent.size( ); ++index ) {
				const bool was = index > 0 && down( sent[ index - 1 ], key ), now = down( sent[ index ], key );

				// one down in the first command was pressed before it: it stays on its own ticks.
				if( now && !was )
					presses.push_back( { index > 0 ? ran_on( demo, sent[ index ] ) : sent[ index ].m_tick,
					                     std::numeric_limits< std::int32_t >::max( ), index, sent.size( ), false } );
				else if( was && !now ) {
					presses.back( ).m_end    = presses.back( ).m_sent > 0 ? ran_on( demo, sent[ index ] )
					                                                      : sent[ index ].m_tick;
					presses.back( ).m_let_go = index;
				}
			}

			return presses;
		}

		// the shots of the portals the host's demo saw come up.
		void by_portals( const replay_demo_t& demo, const commands_t& sent, std::int32_t portal,
		                 std::vector< press_t >& presses ) {
			const auto number = [ & ]( std::size_t index ) { return sent[ index ].m_command.m_number; };

			for( const demos::gate_t& gate : demo.m_gates ) {
				if( gate.m_kind != demos::gate_kind_t::portal || gate.m_owner != portal_owner( demo.m_robot ) ||
				    gate.m_portal != portal || ( gate.m_seen & host_sees( demo ) ) == 0 )
					continue;

				const auto to = demos::packet_showing( demo.m_packets, gate.m_open );

				if( to == demo.m_packets.end( ) )
					continue;

				const std::int32_t before = ( to - 1 )->m_acknowledged, last = to->m_acknowledged,
				                   made = gate.m_open - 1;
				press_t* shot           = nullptr;
				press_t* held           = nullptr;

				for( press_t& press : presses ) {
					if( number( press.m_sent ) <= before ) {
						if( press.m_let_go == sent.size( ) || number( press.m_let_go ) > before )
							held = &press;
					} else if( number( press.m_sent ) <= last && !press.m_known &&
					           ( !shot || std::abs( press.m_tick - made ) < std::abs( shot->m_tick - made ) ) )
						shot = &press;
				}

				if( !shot && held && made - held->m_tick < 2 )
					shot = held;

				if( shot )
					put( *shot, made );
				else if( held ) {
					// the gun fired again: up after the first shot, and down for this one.
					press_t again = *held;
					again.m_tick  = made;
					again.m_known = true;

					while( again.m_sent + 1 < sent.size( ) && number( again.m_sent + 1 ) <= last &&
					       ran_on( demo, sent[ again.m_sent ] ) < made )
						++again.m_sent;

					held->m_end = held->m_tick + 1;
					presses.insert( presses.begin( ) + ( held - presses.data( ) ) + 1, again );
				}
			}

			in_turn( presses );
		}

		// what the host's demo saw a use do.
		struct seen_t {
			std::int32_t m_tick;
			std::int32_t m_entity;
			bool         m_own;  // surely this player's, whatever its command names
		};

		std::vector< seen_t > seen_uses( const replay_demo_t& demo ) {
			std::vector< seen_t > seen;

			for( const partner_outcome_t& use : demo.m_outcomes ) {
				if( use.m_kind == outcome_kind_t::use &&
				    std::any_of( demo.m_host_presses.begin( ), demo.m_host_presses.end( ),
				                 [ & ]( const demos::press_change_t& button ) {
					                 return button.m_down && button.m_entity == use.m_entity &&
					                        button.m_tick == use.m_tick;
				                 } ) )
					seen.push_back( { use.m_tick, use.m_entity, true } );
			}

			for( const demos::taken_t& taken : demo.m_host_taken ) {
				seen.push_back( { taken.m_tick, taken.m_entity, true } );

				if( taken.m_dropped >= 0 )
					seen.push_back( { taken.m_dropped, -1, true } );
			}

			// a lever (Bridge Testing).
			for( const demos::gate_t& gate : demo.m_gates ) {
				if( gate.m_kind == demos::gate_kind_t::mover && ( gate.m_seen & host_sees( demo ) ) != 0 )
					seen.push_back( { gate.m_open, gate.m_entity, false } );
			}

			return seen;
		}

		// whether a command ran between the packets around a tick.
		bool ran_around( const replay_demo_t& demo, const demos::demo_usercmd_t& command, std::int32_t tick ) {
			const auto         to     = demos::packet_showing( demo.m_packets, tick );
			const std::int32_t number = command.m_command.m_number;

			return to != demo.m_packets.end( ) && number > ( to - 1 )->m_acknowledged && number <= to->m_acknowledged;
		}

		// the uses the host's demo saw do something: each the tick after its command.
		std::vector< named_t > by_uses( const replay_demo_t& demo, const commands_t& sent,
		                                std::vector< press_t >& presses ) {
			std::vector< named_t > named;

			for( std::size_t press = 0; press < presses.size( ); ++press ) {
				for( std::size_t index = presses[ press ].m_sent; index < presses[ press ].m_let_go; ++index ) {
					if( sent[ index ].m_command.m_used != 0 )
						named.push_back( { ran_on( demo, sent[ index ] ), index, press, false } );
				}
			}

			// each use has the command nearest the tick before it, the nearest pair
			// first: one that names it, or a press. the game looks for what is used itself
			// without a name (Race 2's cube), and a map can have the button and what is
			// seen of it apart (Flings' race_button_2).
			struct pair_t {
				std::int32_t m_off;
				bool         m_unnamed;
				std::size_t  m_use;
				std::size_t  m_of;  // in named, or in presses
			};
			std::vector< seen_t > seen = seen_uses( demo );
			std::vector< pair_t > pairs;

			for( std::size_t use = 0; use < seen.size( ); ++use ) {
				const std::int32_t made = seen[ use ].m_tick - 1;

				for( std::size_t of = 0; of < named.size( ); ++of ) {
					if( sent[ named[ of ].m_sent ].m_command.m_used == seen[ use ].m_entity &&
					    ran_around( demo, sent[ named[ of ].m_sent ], seen[ use ].m_tick ) )
						pairs.push_back( { std::abs( named[ of ].m_tick - made ), false, use, of } );
				}

				for( std::size_t of = 0; seen[ use ].m_own && of < presses.size( ); ++of ) {
					if( ran_around( demo, sent[ presses[ of ].m_sent ], seen[ use ].m_tick ) )
						pairs.push_back( { std::abs( presses[ of ].m_tick - made ), true, use, of } );
				}
			}

			std::stable_sort( pairs.begin( ), pairs.end( ), []( const pair_t& left, const pair_t& right ) {
				return std::tie( left.m_off, left.m_unnamed ) < std::tie( right.m_off, right.m_unnamed );
			} );

			std::vector< bool > done( seen.size( ) );

			for( const pair_t& pair : pairs ) {
				const std::int32_t made  = seen[ pair.m_use ].m_tick - 1;
				press_t&           press = presses[ pair.m_unnamed ? pair.m_of : named[ pair.m_of ].m_press ];

				if( done[ pair.m_use ] || ( pair.m_unnamed ? press.m_known : named[ pair.m_of ].m_known ) )
					continue;

				if( !pair.m_unnamed ) {
					named_t& one = named[ pair.m_of ];

					if( one.m_sent == press.m_sent && press.m_known )
						continue;

					one.m_tick  = made;
					one.m_known = true;
				}

				done[ pair.m_use ] = true;

				if( pair.m_unnamed || named[ pair.m_of ].m_sent == press.m_sent )
					put( press, made );
				else {
					if( !press.m_known )
						press.m_tick = std::min( press.m_tick, made - 1 );

					press.m_until = std::max( press.m_until, made + 1 );
				}
			}

			in_turn( presses );

			return named;
		}

		void play( commands_t& commands, const commands_t& sent, std::uint32_t key, std::vector< press_t >& presses ) {
			// a key is up for a tick between two presses: a portal's keeps its tick.
			for( std::size_t index = presses.size( ); index-- > 1; ) {
				if( !presses[ index - 1 ].m_known )
					presses[ index - 1 ].m_tick = std::min( presses[ index - 1 ].m_tick, presses[ index ].m_tick - 2 );
			}

			for( std::size_t index = 1; index < presses.size( ); ++index ) {
				presses[ index ].m_tick = std::max(
				    { presses[ index ].m_tick, presses[ index - 1 ].m_tick + 2, presses[ index - 1 ].m_until + 1 } );
				presses[ index - 1 ].m_end = std::min( presses[ index - 1 ].m_end, presses[ index ].m_tick - 1 );
			}

			for( demos::demo_usercmd_t& command : commands )
				command.m_command.m_buttons &= ~key;

			const std::int32_t last = commands.back( ).m_tick;

			for( press_t& press : presses ) {
				if( press.m_tick > last )
					break;

				press.m_end = std::max( { press.m_end, press.m_tick + 1, press.m_until } );

				const std::size_t first = command_on( commands, press.m_tick ),
				                  up    = press.m_end > last ? commands.size( ) : command_on( commands, press.m_end );

				for( std::size_t index = first; index < up; ++index )
					commands[ index ].m_command.m_buttons |= key;

				if( commands[ first ].m_tick == press.m_tick )
					commands[ first ].m_command.m_angles = sent[ press.m_sent ].m_command.m_angles;
			}
		}

		void name( commands_t& commands, const commands_t& sent, const std::vector< press_t >& presses,
		           const std::vector< named_t >& named ) {
			for( demos::demo_usercmd_t& command : commands )
				command.m_command.m_used = command.m_command.m_used_through = 0;

			for( const named_t& one : named ) {
				const press_t& press = presses[ one.m_press ];

				if( press.m_tick > commands.back( ).m_tick )
					break;

				const std::int32_t tick =
				    one.m_sent == press.m_sent ? press.m_tick : std::clamp( one.m_tick, press.m_tick, press.m_end - 1 );
				demos::usercmd_t& command = commands[ command_on( commands, tick ) ].m_command;

				if( command.m_used != 0 && !one.m_known )
					continue;

				command.m_used         = sent[ one.m_sent ].m_command.m_used;
				command.m_used_through = sent[ one.m_sent ].m_command.m_used_through;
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

				const auto to = demos::packet_showing( demo.m_packets, off.m_tick );

				if( to == demo.m_packets.end( ) )
					continue;

				const demos::runner_state_t* after = demos::runner_at( demo.m_runner_states, to->m_server );

				if( !after || !after->m_jumped )
					continue;

				// the press that ran between the packets around it.
				std::size_t press{ 1 };

				while( press < sent.size( ) &&
				       ( sent[ press ].m_command.m_number <= ( to - 1 )->m_acknowledged ||
				         !down( sent[ press ], button_jump ) || down( sent[ press - 1 ], button_jump ) ) )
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

				while( made < to->m_server && path_at( demo.m_moments, made, path ) &&
				       path.m_position.m_z <= floor + ground_reach && path.m_velocity.m_z <= ground_rise )
					++made;

				const std::int32_t from = std::max( std::min( sent[ press ].m_tick, made - 1 ), jumped + 1 );
				std::size_t        at   = command_on( demo.m_commands, made );

				demo.m_commands[ at ].m_command.m_buttons |= button_jump;

				for( std::size_t held = at + 1;
				     held < demo.m_commands.size( ) && demo.m_commands[ held ].m_tick <= sent[ press ].m_tick; ++held )
					demo.m_commands[ held ].m_command.m_buttons |= button_jump;

				while( at-- > 0 && demo.m_commands[ at ].m_tick >= from )
					demo.m_commands[ at ].m_command.m_buttons &= ~static_cast< std::uint32_t >( button_jump );

				jumped = made;
			}
		}
	}

	std::int32_t ran_on( const replay_demo_t& demo, const demos::demo_usercmd_t& command ) noexcept {
		const auto to = demos::packet_after( demo.m_packets, command.m_command.m_number );

		if( to == demo.m_packets.end( ) )
			return command.m_tick;

		return std::min( std::max( command.m_tick, demos::ran_tick( demo.m_packets, command.m_command.m_number ) ),
		                 to->m_server - 1 );
	}

	void time_presses( replay_demo_t& demo, const demos::robot_track_t& partner ) {
		commands_t& commands = demo.m_commands;

		if( demo.m_packets.empty( ) || commands.empty( ) )
			return;

		commands_t sent = commands;
		std::stable_sort( sent.begin( ), sent.end( ),
		                  []( const demos::demo_usercmd_t& left, const demos::demo_usercmd_t& right ) {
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

			if( key != button_use ) {
				by_portals( demo, sent, key == button_attack ? 1 : 2, presses );
				play( commands, sent, key, presses );
				continue;
			}

			const std::vector< named_t > named = by_uses( demo, sent, presses );
			play( commands, sent, key, presses );
			name( commands, sent, presses, named );
		}
	}

	void take_presses( replay_demo_t& demo, std::vector< demos::press_change_t > seen ) {
		demo.m_host_presses = std::move( seen );

		for( demos::press_change_t& change : demo.m_presses ) {
			const auto to = demos::packet_showing( demo.m_packets, change.m_tick );

			if( to == demo.m_packets.end( ) )
				continue;

			for( const demos::press_change_t& one : demo.m_host_presses ) {
				if( one.m_entity == change.m_entity && one.m_down == change.m_down &&
				    one.m_tick > ( to - 1 )->m_server && one.m_tick < change.m_tick )
					change.m_tick = one.m_tick;
			}
		}

		std::stable_sort( demo.m_presses.begin( ), demo.m_presses.end( ),
		                  []( const demos::press_change_t& left, const demos::press_change_t& right ) {
			                  return left.m_tick < right.m_tick;
		                  } );
	}
}
