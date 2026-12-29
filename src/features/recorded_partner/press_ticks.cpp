#include "press_ticks.h"

#include "demo_files/demo_lag.h"
#include "demo_files/demo_runner.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <tuple>
#include <utility>

// finds the tick each of a guest's presses ran on, by what the host's demo saw it do, and writes the
// commands again with every press there.
namespace p2sr::recorded_partner {
	namespace {
		using commands_t = std::vector< demos::demo_usercmd_t >;
		using packet_t   = std::vector< demos::server_tick_t >::const_iterator;

		constexpr std::int32_t never{ ( std::numeric_limits< std::int32_t >::max )( ) };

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

		// -- commands and presses --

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

			// it uses nothing a second time.
			demos::demo_usercmd_t copy    = *played;
			copy.m_tick                   = tick;
			copy.m_command.m_used         = 0;
			copy.m_command.m_used_through = 0;
			commands.insert( commands.begin( ) + static_cast< std::ptrdiff_t >( at ) + 1, copy );

			return at + 1;
		}

		// the host's demo has the tick a press ran on; it is down as long as it was.
		void put( press_t& press, std::int32_t tick ) noexcept {
			if( press.m_end != never )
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
				const bool was = index > 0 && down( sent[ index - 1 ], key );
				const bool now = down( sent[ index ], key );

				if( now && !was ) {
					// one down in the first command was pressed before it: it stays on its own ticks.
					press_t press{ };
					press.m_tick   = index > 0 ? ran_on( demo, sent[ index ] ) : sent[ index ].m_tick;
					press.m_end    = never;
					press.m_sent   = index;
					press.m_let_go = sent.size( );
					presses.push_back( press );
				}
				else if( was && !now ) {
					press_t& press = presses.back( );
					press.m_end    = press.m_sent > 0 ? ran_on( demo, sent[ index ] ) : sent[ index ].m_tick;
					press.m_let_go = index;
				}
			}

			return presses;
		}

		// -- the shots: by their portals --

		// the presses a portal can be of.
		struct shots_t {
			press_t* m_shot{ };  // pressed between the packets around it, the nearest to its tick
			press_t* m_held{ };  // or before them, and still held
		};

		shots_t shots_around( const commands_t& sent, packet_t to, std::int32_t made,
		                      std::vector< press_t >& presses ) {
			const std::int32_t before = ( to - 1 )->m_acknowledged;
			const std::int32_t last   = to->m_acknowledged;
			shots_t            shots{ };

			for( press_t& press : presses ) {
				const std::int32_t number = sent[ press.m_sent ].m_command.m_number;

				// from before these packets: it counts while it is still down.
				if( number <= before ) {
					const bool still_down = press.m_let_go == sent.size( ) ||
					                        sent[ press.m_let_go ].m_command.m_number > before;

					if( still_down )
						shots.m_held = &press;

					continue;
				}

				if( number > last || press.m_known )
					continue;

				if( !shots.m_shot || std::abs( press.m_tick - made ) < std::abs( shots.m_shot->m_tick - made ) )
					shots.m_shot = &press;
			}

			return shots;
		}

		// the gun fires again while the key is held (Lasers' orange, down at 651, its portal at 670): that shot is
		// a press of its own, up after the first one and down for this one.
		void fire_again( const replay_demo_t& demo, const commands_t& sent, std::int32_t last, std::int32_t made,
		                 std::vector< press_t >& presses, press_t* held ) {
			press_t again = *held;
			again.m_tick  = made;
			again.m_known = true;

			// the command that ran then, for its view.
			while( again.m_sent + 1 < sent.size( ) && sent[ again.m_sent + 1 ].m_command.m_number <= last &&
			       ran_on( demo, sent[ again.m_sent ] ) < made )
				++again.m_sent;

			held->m_end = held->m_tick + 1;
			presses.insert( presses.begin( ) + ( held - presses.data( ) ) + 1, again );
		}

		// a portal is there from the tick after its shot on, and the host's demo has every tick: a press between
		// the packets around its portal ran the tick before it.
		void by_portals( const replay_demo_t& demo, const commands_t& sent, std::int32_t portal,
		                 std::vector< press_t >& presses ) {
			const std::int32_t own = portal_owner( demo.m_robot );

			for( const demos::gate_t& gate : demo.m_gates ) {
				if( gate.m_kind != demos::gate_kind_t::portal || gate.m_owner != own || gate.m_portal != portal )
					continue;

				if( ( gate.m_seen & host_sees( demo ) ) == 0 )
					continue;

				const packet_t to = demos::packet_showing( demo.m_packets, gate.m_open );

				if( to == demo.m_packets.end( ) )
					continue;

				// which press was it? one held since the tick before can still be it.
				const std::int32_t made  = gate.m_open - 1;
				shots_t            shots = shots_around( sent, to, made, presses );

				if( !shots.m_shot && shots.m_held && made - shots.m_held->m_tick < 2 )
					shots.m_shot = shots.m_held;

				if( shots.m_shot )
					put( *shots.m_shot, made );
				else if( shots.m_held )
					fire_again( demo, sent, to->m_acknowledged, made, presses, shots.m_held );
			}

			in_turn( presses );
		}

		// -- the uses: by what they did --

		// what the host's demo saw a use do.
		struct seen_t {
			std::int32_t m_tick;
			std::int32_t m_entity;
			bool         m_own;  // surely this player's, whatever its command names
		};

		// the host's demo has the button of a use going down on its tick.
		bool host_saw( const replay_demo_t& demo, const partner_outcome_t& use ) noexcept {
			for( const demos::press_change_t& button : demo.m_host_presses ) {
				if( button.m_down && button.m_entity == use.m_entity && button.m_tick == use.m_tick )
					return true;
			}

			return false;
		}

		std::vector< seen_t > seen_uses( const replay_demo_t& demo ) {
			std::vector< seen_t > seen;

			// a button.
			for( const partner_outcome_t& use : demo.m_outcomes ) {
				if( use.m_kind == outcome_kind_t::use && host_saw( demo, use ) )
					seen.push_back( { use.m_tick, use.m_entity, true } );
			}

			// an object picked up, and let go of.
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
			const packet_t     to     = demos::packet_showing( demo.m_packets, tick );
			const std::int32_t number = command.m_command.m_number;

			return to != demo.m_packets.end( ) && number > ( to - 1 )->m_acknowledged && number <= to->m_acknowledged;
		}

		// the commands of the presses that name what is used: the name can come after the press
		// (Tbeam Drill's blue, pressed at 782, named at 784).
		std::vector< named_t > named_uses( const replay_demo_t& demo, const commands_t& sent,
		                                   const std::vector< press_t >& presses ) {
			std::vector< named_t > named;

			for( std::size_t press = 0; press < presses.size( ); ++press ) {
				for( std::size_t index = presses[ press ].m_sent; index < presses[ press ].m_let_go; ++index ) {
					if( sent[ index ].m_command.m_used != 0 )
						named.push_back( { ran_on( demo, sent[ index ] ), index, press, false } );
				}
			}

			return named;
		}

		// a use the host saw and a command it can be of, how far off its tick.
		struct pair_t {
			std::int32_t m_off;
			bool         m_unnamed;
			std::size_t  m_use;
			std::size_t  m_of;  // in named, or in presses
		};

		// the nearest first; of equal ones, one that names it.
		// a press without a name counts too: the game looks for what is used itself then (Race 2's cube), and a
		// map can have the button and what is seen of it apart (Flings' race_button_2).
		std::vector< pair_t > use_pairs( const replay_demo_t& demo, const commands_t& sent,
		                                 const std::vector< seen_t >& seen, const std::vector< named_t >& named,
		                                 const std::vector< press_t >& presses ) {
			std::vector< pair_t > pairs;

			for( std::size_t use = 0; use < seen.size( ); ++use ) {
				const std::int32_t shown = seen[ use ].m_tick;
				const std::int32_t made  = shown - 1;

				// the commands that name what was used.
				for( std::size_t of = 0; of < named.size( ); ++of ) {
					const demos::demo_usercmd_t& command = sent[ named[ of ].m_sent ];

					if( command.m_command.m_used == seen[ use ].m_entity && ran_around( demo, command, shown ) )
						pairs.push_back( { std::abs( named[ of ].m_tick - made ), false, use, of } );
				}

				// the presses without a name, for what was the player's own doing.
				if( !seen[ use ].m_own )
					continue;

				for( std::size_t of = 0; of < presses.size( ); ++of ) {
					if( ran_around( demo, sent[ presses[ of ].m_sent ], shown ) )
						pairs.push_back( { std::abs( presses[ of ].m_tick - made ), true, use, of } );
				}
			}

			std::stable_sort( pairs.begin( ), pairs.end( ), []( const pair_t& left, const pair_t& right ) {
				return std::tie( left.m_off, left.m_unnamed ) < std::tie( right.m_off, right.m_unnamed );
			} );

			return pairs;
		}

		// what a use does shows in the host's demo the tick after the command that did it: a button goes down, a
		// lever moves, an object is picked up or let go.
		std::vector< named_t > by_uses( const replay_demo_t& demo, const commands_t& sent,
		                                std::vector< press_t >& presses ) {
			std::vector< named_t >      named = named_uses( demo, sent, presses );
			const std::vector< seen_t > seen  = seen_uses( demo );
			const std::vector< pair_t > pairs = use_pairs( demo, sent, seen, named, presses );
			std::vector< bool >         done( seen.size( ) );

			// each use has the command nearest the tick before it, the nearest pair first: the press or, with the
			// key held, a later one that names what is used.
			for( const pair_t& pair : pairs ) {
				const std::int32_t made  = seen[ pair.m_use ].m_tick - 1;
				press_t&           press = presses[ pair.m_unnamed ? pair.m_of : named[ pair.m_of ].m_press ];

				// the use or the command has its own already.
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

				if( pair.m_unnamed || named[ pair.m_of ].m_sent == press.m_sent ) {
					put( press, made );
					continue;
				}

				// named later than pressed: down before it, and still down then.
				if( !press.m_known )
					press.m_tick = std::min( press.m_tick, made - 1 );

				press.m_until = std::max( press.m_until, made + 1 );
			}

			in_turn( presses );

			return named;
		}

		// -- the commands written again --

		// the key down on the ticks of its presses, and up on every other.
		void play( commands_t& commands, const commands_t& sent, std::uint32_t key, std::vector< press_t >& presses ) {
			// a key is up for a tick between two presses: a portal's keeps its tick.
			for( std::size_t index = presses.size( ); index-- > 1; ) {
				press_t& before = presses[ index - 1 ];

				if( !before.m_known )
					before.m_tick = std::min( before.m_tick, presses[ index ].m_tick - 2 );
			}

			for( std::size_t index = 1; index < presses.size( ); ++index ) {
				press_t& before = presses[ index - 1 ];
				press_t& press  = presses[ index ];

				press.m_tick = std::max( { press.m_tick, before.m_tick + 2, before.m_until + 1 } );
				before.m_end = std::min( before.m_end, press.m_tick - 1 );
			}

			for( demos::demo_usercmd_t& command : commands )
				command.m_command.m_buttons &= ~key;

			const std::int32_t last = commands.back( ).m_tick;

			for( press_t& press : presses ) {
				if( press.m_tick > last )
					break;

				press.m_end = std::max( { press.m_end, press.m_tick + 1, press.m_until } );

				const std::size_t first = command_on( commands, press.m_tick );
				const std::size_t up    = press.m_end > last ? commands.size( ) : command_on( commands, press.m_end );

				for( std::size_t index = first; index < up; ++index )
					commands[ index ].m_command.m_buttons |= key;

				// it aims as it was pressed.
				if( commands[ first ].m_tick == press.m_tick )
					commands[ first ].m_command.m_angles = sent[ press.m_sent ].m_command.m_angles;
			}
		}

		// each use's name on the tick it was made.
		void name( commands_t& commands, const commands_t& sent, const std::vector< press_t >& presses,
		           const std::vector< named_t >& named ) {
			for( demos::demo_usercmd_t& command : commands ) {
				command.m_command.m_used         = 0;
				command.m_command.m_used_through = 0;
			}

			for( const named_t& one : named ) {
				const press_t& press = presses[ one.m_press ];

				if( press.m_tick > commands.back( ).m_tick )
					break;

				// with the press, or while it is held.
				const std::int32_t tick =
				    one.m_sent == press.m_sent ? press.m_tick : std::clamp( one.m_tick, press.m_tick, press.m_end - 1 );
				demos::usercmd_t& command = commands[ command_on( commands, tick ) ].m_command;

				if( command.m_used != 0 && !one.m_known )
					continue;

				command.m_used         = sent[ one.m_sent ].m_command.m_used;
				command.m_used_through = sent[ one.m_sent ].m_command.m_used_through;
			}
		}

		// -- the jumps: by its own path --

		// the jump press that ran between the packets around it; the commands' count for none.
		std::size_t jump_press( const commands_t& sent, packet_t to ) noexcept {
			for( std::size_t press = 1; press < sent.size( ); ++press ) {
				if( sent[ press ].m_command.m_number <= ( to - 1 )->m_acknowledged )
					continue;

				if( !down( sent[ press ], sdk::IN_JUMP ) || down( sent[ press - 1 ], sdk::IN_JUMP ) )
					continue;

				return sent[ press ].m_command.m_number > to->m_acknowledged ? sent.size( ) : press;
			}

			return sent.size( );
		}

		// the first tick its path is off the ground, which between a guest's packets is a tick of its own; the
		// packet to is the one that shows it off, on off_tick.
		std::int32_t leaves_ground( const replay_demo_t& demo, packet_t to, std::int32_t off_tick ) noexcept {
			// the game has a player on the ground who is no further over it and
			// rises no faster (CategorizePosition, Source SDK 2013).
			constexpr float ground_reach{ 2.0f };
			constexpr float ground_rise{ 140.0f };
			std::int32_t    made = ( to - 1 )->m_server - 1;
			path_t          path{ };
			float           floor{ ( std::numeric_limits< float >::max )( ) };

			// its lowest place on the way, the last of equal ones.
			for( std::int32_t tick = made; tick < off_tick && path_at( demo.m_moments, tick, path ); ++tick ) {
				if( path.m_position.m_z <= floor ) {
					floor = path.m_position.m_z;
					made  = tick;
				}
			}

			// from there on until it is off.
			while( made < to->m_server && path_at( demo.m_moments, made, path ) ) {
				const bool low  = path.m_position.m_z <= floor + ground_reach;
				const bool slow = path.m_velocity.m_z <= ground_rise;

				if( !low || !slow )
					break;

				++made;
			}

			return made;
		}

		// a jump that took it off the ground is pressed on the tick its path leaves it.
		// the game leaves the crouch key out only after a jump, so a press that did nothing crouched it in the
		// air (Vertical Flings' orange, pressed at 632 and off at 634: its shot of 750 missed).
		void time_jumps( replay_demo_t& demo, const commands_t& sent, const demos::robot_track_t& partner ) {
			std::int32_t jumped{ ( std::numeric_limits< std::int32_t >::min )( ) };

			for( std::size_t index = 1; index < partner.m_grounds.size( ); ++index ) {
				const demos::track_ground_t& stood = partner.m_grounds[ index - 1 ];
				const demos::track_ground_t& off   = partner.m_grounds[ index ];

				// did it leave the ground here?
				if( off.m_entity != -1 || stood.m_entity == -1 )
					continue;

				const packet_t to = demos::packet_showing( demo.m_packets, off.m_tick );

				if( to == demo.m_packets.end( ) )
					continue;

				// by a jump?
				const demos::runner_state_t* after = demos::runner_at( demo.m_runner_states, to->m_server );

				if( !after || !after->m_jumped )
					continue;

				const std::size_t press = jump_press( sent, to );

				if( press == sent.size( ) )
					continue;

				// down from that tick to the press's own, and up before it, back to the last jump.
				// pressed sooner, the game lands it again and forgets the jump; later, there is no ground left to
				// jump from.
				const std::int32_t pressed = sent[ press ].m_tick;
				const std::int32_t made    = leaves_ground( demo, to, off.m_tick );
				const std::int32_t from    = std::max( std::min( pressed, made - 1 ), jumped + 1 );
				std::size_t        at      = command_on( demo.m_commands, made );

				demo.m_commands[ at ].m_command.m_buttons |= sdk::IN_JUMP;

				for( std::size_t held = at + 1;
				     held < demo.m_commands.size( ) && demo.m_commands[ held ].m_tick <= pressed; ++held )
					demo.m_commands[ held ].m_command.m_buttons |= sdk::IN_JUMP;

				while( at-- > 0 && demo.m_commands[ at ].m_tick >= from )
					demo.m_commands[ at ].m_command.m_buttons &= ~static_cast< std::uint32_t >( sdk::IN_JUMP );

				jumped = made;
			}
		}
	}

	namespace {
		// two views of one tick further apart than this, in degrees, are from the two sides of a portal: no player
		// turns as far in a tick, and a pair that turns them less needs nothing.
		constexpr float other_side{ 45.0f };

		// how far the portal turned the view of the commands from first up to own, by the packet of one of them, which
		// has the view its player had: false when none tells another.
		bool turned_by( const replay_demo_t& demo, commands_t::const_iterator first, commands_t::const_iterator own,
		                vector_t& by ) noexcept {
			for( auto command = first; command != own; ++command ) {
				// a packet's view is that of the lag's ticks after its place.
				const auto packet = std::lower_bound(
				    demo.m_moments.begin( ), demo.m_moments.end( ), command->m_tick - demo.m_lag,
				    []( const demos::demo_moment_t& one, std::int32_t tick ) { return one.m_tick < tick; } );

				if( packet == demo.m_moments.end( ) || packet->m_tick + demo.m_lag != command->m_tick )
					continue;

				const vector_t& view = command->m_command.m_angles;

				if( view_apart( packet->m_angles, view ) <= other_side )
					continue;

				by = offset_by( packet->m_angles, view, -1.0f );
				return true;
			}

			return false;
		}

		// the commands past the portal of the step between two moments, up to the first its client turned itself.
		void turn_trip( replay_demo_t& demo, const demos::demo_moment_t& from, const demos::demo_moment_t& to ) noexcept {
			commands_t& commands = demo.m_commands;

			// it is past it for the second half of the step (path_at), and its client knows a round trip later.
			const std::int32_t out   = ( from.m_tick + to.m_tick + 1 ) / 2;
			const std::int32_t knows = to.m_tick + demo.m_lag + max_step;
			const auto         first = std::lower_bound(
                commands.begin( ), commands.end( ), out,
                []( const demos::demo_usercmd_t& one, std::int32_t tick ) { return one.m_tick < tick; } );

			if( first == commands.begin( ) )
				return;

			const auto own = std::adjacent_find(
			    first - 1, commands.end( ), []( const demos::demo_usercmd_t& before, const demos::demo_usercmd_t& one ) {
				    return view_apart( before.m_command.m_angles, one.m_command.m_angles ) > other_side;
			    } );

			// adjacent_find gives the last of the old ones.
			if( own == commands.end( ) || ( own + 1 )->m_tick > knows )
				return;

			vector_t by{ };

			if( !turned_by( demo, first, own + 1, by ) )
				return;

			for( auto command = first; command != own + 1; ++command ) {
				vector_t& view = command->m_command.m_angles;
				view           = offset_by( view, by );
				view.m_y       = std::remainder( view.m_y, 360.0f );
			}
		}
	}

	void turn_views( replay_demo_t& demo ) noexcept {
		// a host's client is its server.
		if( demo.m_lag <= 0 )
			return;

		for( std::size_t index = 1; index < demo.m_moments.size( ); ++index ) {
			if( demo.m_moments[ index ].m_portal )
				turn_trip( demo, demo.m_moments[ index - 1 ], demo.m_moments[ index ] );
		}
	}

	std::int32_t ran_on( const replay_demo_t& demo, const demos::demo_usercmd_t& command ) noexcept {
		const std::int32_t number = command.m_command.m_number;
		const packet_t     to     = demos::packet_after( demo.m_packets, number );

		if( to == demo.m_packets.end( ) )
			return command.m_tick;

		// Vertical Flings' orange 748 ran on 750, not 749, from where it missed.
		const std::int32_t ran = std::max( command.m_tick, demos::ran_tick( demo.m_packets, number ) );

		return std::min( ran, to->m_server - 1 );
	}

	void time_presses( replay_demo_t& demo, const demos::robot_track_t& partner ) {
		commands_t& commands = demo.m_commands;

		if( demo.m_packets.empty( ) || commands.empty( ) )
			return;

		// all of them, in the order they were sent.
		commands_t sent = commands;
		std::stable_sort( sent.begin( ), sent.end( ),
		                  []( const demos::demo_usercmd_t& left, const demos::demo_usercmd_t& right ) {
			                  return left.m_command.m_number < right.m_command.m_number;
		                  } );

		// the last one of each tick is played.
		std::size_t kept{ };

		for( std::size_t index = 0; index < commands.size( ); ++index ) {
			if( index + 1 == commands.size( ) || commands[ index + 1 ].m_tick != commands[ index ].m_tick )
				commands[ kept++ ] = commands[ index ];
		}

		commands.resize( kept );

		time_jumps( demo, sent, partner );

		// a shot's view goes over that of a use on the same tick.
		for( const std::uint32_t key : { sdk::IN_USE, sdk::IN_ATTACK, sdk::IN_ATTACK2 } ) {
			std::vector< press_t > presses = presses_of( demo, sent, key );

			if( key != sdk::IN_USE ) {
				by_portals( demo, sent, key == sdk::IN_ATTACK ? 1 : 2, presses );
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
			const packet_t to = demos::packet_showing( demo.m_packets, change.m_tick );

			if( to == demo.m_packets.end( ) )
				continue;

			// the same change, seen by the host since the packet before.
			for( const demos::press_change_t& one : demo.m_host_presses ) {
				if( one.m_entity != change.m_entity || one.m_down != change.m_down )
					continue;

				if( one.m_tick > ( to - 1 )->m_server && one.m_tick < change.m_tick )
					change.m_tick = one.m_tick;
			}
		}

		std::stable_sort( demo.m_presses.begin( ), demo.m_presses.end( ),
		                  []( const demos::press_change_t& left, const demos::press_change_t& right ) {
			                  return left.m_tick < right.m_tick;
		                  } );
	}
}
