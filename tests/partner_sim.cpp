#include "partner_sim.h"

#include "recorded_partner/partner_body.h"
#include "recorded_partner/partner_links.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <utility>

namespace p2sr::tests {
	namespace {
		using namespace recorded_partner;
		using demos::gate_kind_t;

		constexpr std::int32_t never{ ( std::numeric_limits< std::int32_t >::max )( ) };
		// the simulated game's entities: the robots are 1 and 2.
		constexpr std::int32_t first_door{ 10000 };
		constexpr std::int32_t first_bridge{ 20000 };
		// the runner's box this near the partner's touches it in our game, and in
		// the recording, whose packets miss the hit itself (the plan's touch_live and touch_reach).
		constexpr float touch_live{ 2.0f };
		constexpr float hit_reach{ 8.0f };
		// half a door's opening: 128 wide.
		constexpr float door_half{ 64.0f };
		constexpr float ticks_per_second{ 60.0f };
		// the game's, in units a second, a second.
		constexpr float gravity{ 600.0f };
		// a released partner has landed after this many server ticks.
		constexpr std::int32_t fall_ticks{ 60 };
		// a bridge is thinner than this. one that isn't square to the world has
		// a box bigger than it, which would block what the bridge doesn't.
		constexpr float bridge_thickness{ 8.0f };

		int index_of( std::int32_t owner ) noexcept {
			return owner - 1;
		}

		vector_t place_of( const sim_robot_t& robot, std::int32_t tick ) noexcept {
			path_t path{ };
			path_at( robot.m_demo.m_moments, tick, path );
			return path.m_position;
		}

		bool ground_of( const sim_robot_t& robot, std::int32_t tick ) noexcept {
			return tick < 0 || static_cast< std::size_t >( tick ) >= robot.m_demo.m_on_ground.size( ) || robot.m_demo.m_on_ground[ static_cast< std::size_t >( tick ) ];
		}

		std::int32_t last_of( const sim_robot_t& robot ) noexcept {
			return static_cast< std::int32_t >( robot.m_demo.m_on_ground.size( ) ) - 1;
		}

		// ---- the world, from the recording -----------------------------------------------

		life_t both( const life_t& one, const life_t& other ) noexcept {
			life_t life;
			for( int robot = 0; robot < 2; ++robot ) {
				life.m_from[ robot ]  = std::max( one.m_from[ robot ], other.m_from[ robot ] );
				life.m_until[ robot ] = std::min( one.m_until[ robot ], other.m_until[ robot ] );
			}
			return life;
		}

		life_t portal_life( const demos::gate_t& portal ) noexcept {
			life_t life;
			if( portal.m_owner == 1 || portal.m_owner == 2 ) {
				life.m_from[ index_of( portal.m_owner ) ]  = portal.m_open;
				life.m_until[ index_of( portal.m_owner ) ] = portal.m_close < 0 ? never : portal.m_close;
			}
			return life;
		}

		// the robots whose press, use or place changed a door, a moving part or
		// a projector at a tick: those at one of its sources (behind) from a
		// door's swing before it on. false when nobody was.
		bool changed_by( const sim_pair_t& pair, const demos::map_io_t* io, const demos::gate_t& gate, std::int32_t tick, bool ( &who )[ 2 ] ) {
			who[ 0 ] = who[ 1 ] = false;
			if( !io )
				return false;
			const auto in = [ & ]( std::int32_t at ) {
				return at >= tick - settle_cap && at <= tick + outcome_late;
			};
			for( const std::size_t source : behind( *io, gate ) ) {
				const demos::map_io_entity_t& entity = io->m_entities[ source ];
				const bool                    button = demos::is_button( entity.m_class_name );
				for( int robot = 0; robot < 2 && ( button || entity.m_box ); ++robot ) {
					const replay_demo_t& demo = pair.m_robots[ robot ].m_demo;
					if( button )
						who[ robot ] |= std::any_of( demo.m_outcomes.begin( ), demo.m_outcomes.end( ), [ & ]( const partner_outcome_t& one ) {
							return ( in( one.m_tick ) || ( one.m_kind == outcome_kind_t::press && one.m_tick <= tick && held_until( demo, one ) > tick ) ) &&
							       one.m_kind != outcome_kind_t::portal && same_button( entity, one.m_name, one.m_position );
						} );
					else
						who[ robot ] |= std::any_of( demo.m_moments.begin( ), demo.m_moments.end( ), [ & ]( const demos::demo_moment_t& one ) {
							return in( one.m_tick ) && meets( { true, entity.m_mins, entity.m_maxs, {} }, one.m_position );
						} );
				}
			}
			return who[ 0 ] || who[ 1 ];
		}

		// from one change of a gate until another (-1 none): from the acts of
		// both robots when the map doesn't say whose. false then. what both end
		// ends once both are past it, so neither finds it gone.
		bool gate_life( const sim_pair_t& pair, const demos::map_io_t* io, const demos::gate_t& gate, std::int32_t from, std::int32_t until, life_t& life ) {
			bool       who[ 2 ]{ };
			const bool made = changed_by( pair, io, gate, from, who );
			for( int robot = 0; robot < 2; ++robot ) {
				if( who[ robot ] || !made )
					life.m_from[ robot ] = from;
			}
			const bool ended = until < 0 || changed_by( pair, io, gate, until, who );
			if( until >= 0 && ended && who[ 0 ] != who[ 1 ] )
				life.m_until[ who[ 0 ] ? 0 : 1 ] = until;
			return made && ended;
		}

		// a bridge's or funnel's stretch, seen at a tick: out of its source's
		// pair, and its projector's. false when the map doesn't say whose the
		// projector's switch was.
		bool stretch_life( const sim_pair_t& pair, const demos::map_io_t* io, const replay_demo_t& demo, std::int32_t source, std::int32_t projector, std::int32_t tick,
		                   life_t& life ) {
			const demos::gate_t* exit  = source < 0 ? nullptr : gate_of( demo.m_gates, gate_kind_t::portal, source, tick );
			const demos::gate_t* entry = exit ? paired( demo.m_gates, *exit, tick ) : nullptr;
			if( entry )
				life = both( portal_life( *entry ), portal_life( *exit ) );
			const demos::gate_t* on = gate_of( demo.m_gates, gate_kind_t::projector, projector, tick );
			life_t               switched;
			const bool           known = !on || gate_life( pair, io, *on, on->m_open, on->m_close, switched );
			life                       = both( life, switched );
			return known;
		}

		// a bridge's box: its stretch's, and the portals and projectors that came
		// or went with it (a bridge through both pairs).
		life_t bridge_life( const sim_pair_t& pair, const demos::map_io_t* io, const replay_demo_t& demo, const demos::bridge_box_t& box ) {
			life_t life;
			stretch_life( pair, io, demo, box.m_source, -1, box.m_tick, life );
			for( const demos::gate_t& gate : demo.m_gates ) {
				const bool came = std::abs( gate.m_open - box.m_tick ) <= outcome_late;
				const bool went = box.m_until >= 0 && gate.m_close >= 0 && std::abs( gate.m_close - box.m_until ) <= outcome_late;
				life_t     its;
				if( gate.m_kind == gate_kind_t::portal )
					its = portal_life( gate );
				else if( gate.m_kind == gate_kind_t::projector )
					gate_life( pair, io, gate, gate.m_open, went ? gate.m_close : -1, its );
				for( int robot = 0; robot < 2; ++robot ) {
					if( came )
						life.m_from[ robot ] = std::max( life.m_from[ robot ], its.m_from[ robot ] );
					if( went )
						life.m_until[ robot ] = std::min( life.m_until[ robot ], its.m_until[ robot ] );
				}
			}
			return life;
		}

		// ---- what a robot needs of the other ------------------------------------------------

		void add_need( sim_robot_t& robot, int other, std::int32_t first, std::int32_t last, const life_t& life, bool judged, bool through, std::size_t item, const touch_t* touch, const char* what ) {
			// the recording had it there on its ticks, whatever a packet says.
			const std::int32_t from = std::min( life.m_from[ other ], first );
			robot.m_needs.push_back( { first, std::min( last, life.m_until[ other ] - 1 ), from, std::max( life.m_until[ other ], first + 1 ), judged, through, item, touch, what } );
		}

		// a step past a door's middle that is within the door, not beside it.
		bool goes_through( const sim_robot_t& robot, const vector_t& middle, std::int32_t tick ) noexcept {
			const vector_t from = place_of( robot, tick - 1 ), to = place_of( robot, tick );
			const bool     along_x = ( from.m_x < middle.m_x ) != ( to.m_x < middle.m_x );
			return std::fabs( along_x ? to.m_y - middle.m_y : to.m_x - middle.m_x ) <= door_half;
		}

		void item_needs( sim_pair_t& pair, int own, const demos::map_io_t* io ) {
			sim_robot_t&         robot = pair.m_robots[ own ];
			const replay_demo_t& demo  = robot.m_demo;
			for( std::size_t index = 0; index < demo.m_items.size( ); ++index ) {
				const body_item_t& item = demo.m_items[ index ];
				life_t             life;
				bool               judged = true, through = true;
				if( item.m_tick <= demo.m_run_start )
					continue;
				const auto gate = [ & ]( int at ) -> const demos::gate_t& {
					return demo.m_gates[ static_cast< std::size_t >( item.m_gates[ at ] ) ];
				};
				if( item.m_kind == body_item_kind_t::trip && item.m_gates[ 0 ] >= 0 ) {
					life = both( portal_life( gate( 0 ) ), portal_life( gate( 1 ) ) );
				} else if( item.m_kind == body_item_kind_t::gate ) {
					// a moving part only has to have moved, as Replay asks it; where
					// it is then, the recording doesn't say.
					const bool part = gate( 0 ).m_kind == gate_kind_t::mover;
					judged          = gate_life( pair, io, gate( 0 ), part ? gate( 0 ).m_open : demo.m_gate_changes[ static_cast< std::size_t >( item.m_state ) ].m_tick,
                                        part ? -1 : item.m_state_end, life ) &&
					         !part;
					through = goes_through( robot, gate( 0 ).m_position, item.m_tick );
				} else if( item.m_carrier >= 0 ) {
					const demos::carrier_use_t& use = demo.m_carriers[ static_cast< std::size_t >( item.m_carrier ) ];
					judged                          = stretch_life( pair, io, demo, use.m_source, use.m_projector, use.m_tick, life );
				} else {
					const std::int32_t ground = demos::ground_at( robot.m_track, item.m_tick );
					robot.m_unjudged += item.m_kind != body_item_kind_t::floor || ( ground != 1 && ground != 2 );
					continue;
				}
				constexpr const char* names[]{ "portals", "funnel", "bridge under it", "door" };
				add_need( robot, 1 - own, item.m_tick, item.m_until, life, judged, through, index, nullptr, names[ static_cast< std::size_t >( item.m_kind ) ] );
			}
		}

		bool same_thing( const touch_t& one, const touch_t& other ) noexcept {
			return one.m_kind == other.m_kind && one.m_entity == other.m_entity && one.m_made == other.m_made && one.m_end == other.m_end;
		}

		// the other robot's things the scan has it touch.
		void touch_needs( sim_pair_t& pair, int own ) {
			sim_robot_t&       robot = pair.m_robots[ own ];
			const sim_robot_t& other = pair.m_robots[ 1 - own ];
			const auto         add   = [ & ]( const touch_t& touch ) {
                life_t life;
                // the robot's own portals are only ended by the other.
                if( !of_runner( other.m_demo, touch ) )
                    life.m_from[ 1 - own ] = touch.m_made;
                // an object the other let go of lies somewhere until the robot is
                // there; and the recording doesn't say whether a bump was needed.
                const bool held         = std::any_of( other.m_demo.m_held.begin( ), other.m_demo.m_held.end( ), [ & ]( const partner_held_t& one ) {
                    return one.m_entity == touch.m_entity && one.m_from <= touch.m_first && one.m_to >= touch.m_first;
                } );
                const bool let_go       = touch.m_kind == thing_kind_t::object && !held;
                const bool bump         = touch.m_kind == thing_kind_t::body && touch.m_hit;
                life.m_until[ 1 - own ] = touch.m_end < 0 || let_go ? never : touch.m_end;
                add_need( robot, 1 - own, touch.m_first, touch.m_last, life, !let_go && !bump, true, no_item, &touch, thing_kind_name( touch.m_kind ) );
			};
			for( const tie_t& tie : other.m_demo.m_ties )
				add( tie.m_touch );
			for( const untied_t& one : other.m_untied )
				add( one.m_touch );
		}

		// ---- a run ------------------------------------------------------------------------------

		struct box_t {
			vector_t m_mins;
			vector_t m_maxs;
		};

		bool meet( const box_t& one, const box_t& other ) noexcept {
			return one.m_mins.m_x < other.m_maxs.m_x && one.m_maxs.m_x > other.m_mins.m_x && one.m_mins.m_y < other.m_maxs.m_y && one.m_maxs.m_y > other.m_mins.m_y &&
			       one.m_mins.m_z < other.m_maxs.m_z && one.m_maxs.m_z > other.m_mins.m_z;
		}

		box_t moved( const vector_t& mins, const vector_t& maxs, const vector_t& to ) noexcept {
			return { { mins.m_x + to.m_x, mins.m_y + to.m_y, mins.m_z + to.m_z }, { maxs.m_x + to.m_x, maxs.m_y + to.m_y, maxs.m_z + to.m_z } };
		}

		box_t grown( const box_t& box, float by ) noexcept {
			return { { box.m_mins.m_x - by, box.m_mins.m_y - by, box.m_mins.m_z - by }, { box.m_maxs.m_x + by, box.m_maxs.m_y + by, box.m_maxs.m_z + by } };
		}

		// the player's box where a robot is, crouched as it is at a tick.
		box_t box_of( const sim_robot_t& robot, std::int32_t tick, const vector_t& place ) noexcept {
			const demos::runner_state_t* state = demos::runner_at( robot.m_demo.m_runner_states, tick );
			return moved( { -hull_half, -hull_half, 0.0f }, { hull_half, hull_half, state && state->m_ducked ? ducked_height : player_height }, place );
		}

		// for each tick of the run's runner, the player's by which they had done the
		// same: placed a portal that serves for theirs, pressed the same button, or
		// else come where they were then. never, when they didn't.
		// shortcut: a portal or press the player repeats counts from the first time, until a run needs the later one.
		std::vector< std::int32_t > ticks_of( const replay_demo_t& partner, const sim_robot_t& runner, const sim_robot_t& player ) {
			const std::int32_t          portal = portal_owner( runner.m_demo.m_robot );
			std::vector< std::int32_t > ticks( runner.m_demo.m_on_ground.size( ) + 1, never );
			for( std::int32_t tick = 0, at = player.m_demo.m_run_start; tick < static_cast< std::int32_t >( ticks.size( ) ); ++tick ) {
				vector_t place = place_of( runner, tick );
				runner_place( partner.m_runner_moments, tick, place );
				if( tick <= partner.m_run_start )
					ticks[ static_cast< std::size_t >( tick ) ] = at;
				for( std::int32_t next = at; tick > partner.m_run_start && next <= last_of( player ); ++next ) {
					if( apart( place_of( player, next ), place ) > ready_reach )
						continue;
					ticks[ static_cast< std::size_t >( tick ) ] = at = next;
					break;
				}
			}
			const auto did = [ & ]( std::int32_t tick, std::int32_t theirs, std::int32_t length ) {
				for( std::int32_t after = 0; after < length && tick + after < static_cast< std::int32_t >( ticks.size( ) ); ++after )
					ticks[ static_cast< std::size_t >( tick + after ) ] = theirs == never ? never : theirs + after;
			};
			for( const partner_outcome_t& one : runner.m_demo.m_outcomes ) {
				const auto same = std::find_if( player.m_demo.m_outcomes.begin( ), player.m_demo.m_outcomes.end( ), [ & ]( const partner_outcome_t& other ) {
					return other.m_kind == one.m_kind && other.m_kind != outcome_kind_t::portal && apart( other.m_position, one.m_position ) <= hull_height && std::string( other.m_name ) == one.m_name;
				} );
				if( same != player.m_demo.m_outcomes.end( ) )
					did( one.m_tick, same->m_tick, settle_cap );
			}
			for( const demos::gate_t& gate : partner.m_gates ) {
				if( gate.m_kind != gate_kind_t::portal || gate.m_owner != portal )
					continue;
				const auto same   = std::find_if( player.m_demo.m_gates.begin( ), player.m_demo.m_gates.end( ), [ & ]( const demos::gate_t& other ) {
                    return other.m_kind == gate_kind_t::portal && other.m_owner == portal && serves( gate, other.m_position );
                } );
				const bool placed = same != player.m_demo.m_gates.end( );
				did( gate.m_open, placed ? same->m_open : never, 1 );
				if( gate.m_close >= 0 )
					did( gate.m_close, placed && same->m_close >= 0 ? same->m_close : never, 1 );
			}
			return ticks;
		}

		class Simulation {
		public:
			// the partner with the runner late by the delays; absent: they never move.
			// player: they play their own demo instead, whatever the partner does.
			Simulation( const sim_pair_t& pair, int partner, const std::vector< sim_delay_t >& delays, bool absent, const sim_robot_t* player )
			    : m_pair{ pair }, m_partner{ pair.m_robots[ partner ] }, m_runner{ player ? *player : pair.m_robots[ 1 - partner ] }, m_own{ partner }, m_absent{ absent },
			      m_on_time{ delays.empty( ) && !absent }, m_delays{ delays }, m_ties( m_partner.m_demo.m_ties.size( ) ) {
				if( player )
					m_player = ticks_of( m_partner.m_demo, pair.m_robots[ 1 - partner ], *player );
				m_ticks[ partner ]     = m_partner.m_demo.m_run_start;
				m_ticks[ 1 - partner ] = m_runner.m_demo.m_run_start;
				m_bridges.reserve( m_partner.m_bridges.size( ) );
				m_since.reserve( m_runner.m_demo.m_on_ground.size( ) );
			}

			std::vector< sim_fault_t > run( ) {
				std::int32_t idle{ };
				for( ; m_ticks[ m_own ] < last_of( m_partner ) || runner_tick( ) < last_of( m_runner ); ++m_server ) {
					const std::int32_t runner = runner_tick( ), partner = m_ticks[ m_own ];
					const bool         late = m_delay < m_delays.size( ) && m_delays[ m_delay ].m_tick <= runner;
					// as Replay::follow: the partner's next step is decided on what the last
					// server tick left, then both take theirs.
					if( !partner_goes( ) || !runner_goes( late ) )
						return m_faults;
					idle = late || m_ticks[ m_own ] != partner || runner_tick( ) != runner ? 0 : idle + 1;
					if( idle < idle_most )
						continue;
					stuck( );
					return m_faults;
				}
				return m_faults;
			}

			// the runner's delays without those that began in the partner's flight that
			// failed: it couldn't wait any more, and a player who stops then has nobody
			// else to blame. false when there are none.
			bool take_back( std::vector< sim_delay_t >& delays ) const {
				const std::vector< flight_t >& flights = m_partner.m_demo.m_flights;
				const auto                     flight  = std::find_if( flights.begin( ), flights.end( ), [ & ]( const flight_t& one ) {
                    return one.m_takeoff < m_failed && ( one.m_landing < 0 || one.m_landing > m_failed );
                } );
				delays.clear( );
				for( std::size_t at = 0; at < m_delays.size( ); ++at ) {
					if( flight == flights.end( ) || at >= m_stops.size( ) || m_stops[ at ] < flight->m_takeoff || m_stops[ at ] > m_failed )
						delays.push_back( m_delays[ at ] );
				}
				return delays.size( ) < m_delays.size( );
			}

		private:
			void fault( sim_fault_kind_t kind, bool judged, std::int32_t ticks, std::string what ) {
				m_faults.push_back( { kind, judged, m_ticks[ m_own ], runner_tick( ), ticks, std::move( what ) } );
			}

			// the runner's server tick: they are late, wait or go on. false when a
			// fault ends the run.
			bool runner_goes( bool late ) {
				const sim_need_t* wants = nullptr;
				if( late ) {
					if( m_delayed == 0 )
						m_stops.push_back( m_before );
					if( ++m_delayed >= m_delays[ m_delay ].m_ticks ) {
						m_delayed = 0;
						++m_delay;
					}
				} else if( !m_absent && runner_tick( ) < last_of( m_runner ) ) {
					sim_fault_kind_t gone{ };
					wants = runner_wants( gone );
					if( wants && gone == sim_fault_kind_t::ended ) {
						m_failed = wants->m_until;
						fault( gone, wants->m_judged, 0, wants->m_what + tied_by( *wants ) );
						return false;
					}
					if( wants && gone == sim_fault_kind_t::late ) {
						fault( gone, wants->m_judged, 0, wants->m_what );
						return false;
					}
				}
				m_stepped = !late && !m_absent && !wants && runner_tick( ) < last_of( m_runner );
				m_ticks[ 1 - m_own ] += m_stepped;
				// where the run's runner stood they don't stand as long: they catch up.
				while( m_player.empty( ) && m_stepped && runner_tick( ) < m_ticks[ m_own ] && stands_on( runner_tick( ) ) )
					++m_ticks[ 1 - m_own ];
				m_since.resize( static_cast< std::size_t >( runner_packet( ) ) + 1, m_server + 1 );
				if( m_on_time && !wants && m_waited > stand_most )
					fault( sim_fault_kind_t::waited, false, m_waited, m_wants->m_what );
				m_waited = wants ? m_waited + 1 : 0;
				m_wants  = wants;
				return true;
			}

			// the run's runner stood still from a tick to the next, and that one
			// needs nothing that isn't there.
			bool stands_on( std::int32_t tick ) const noexcept {
				sim_fault_kind_t gone{ };
				return tick < last_of( m_runner ) && ground_of( m_runner, tick ) && ground_of( m_runner, tick + 1 ) && apart( place_of( m_runner, tick ), place_of( m_runner, tick + 1 ) ) < 0.5f &&
				       !runner_wants( gone );
			}

			// the partner's: it falls, stands or takes its next step. false when a
			// fault ends the run.
			bool partner_goes( ) {
				const std::int32_t partner = m_ticks[ m_own ];
				find_bridges( );
				// as Replay::watch_ties has it.
				for( std::size_t index = 0; index < m_ties.size( ); ++index ) {
					const tie_t& tie = m_partner.m_demo.m_ties[ index ];
					if( partner >= std::min( tie.m_block, there_from( m_partner.m_demo, tie.m_touch ) ) && partner <= last_held( tie ) )
						follow_tie( m_partner.m_demo, tie, runner_now( ), touching( tie.m_touch ), m_ties[ index ] );
				}
				m_before = partner;
				if( m_falls > 0 )
					return falls( );
				const char* why    = partner_stands( );
				const bool  floor  = floor_there( m_partner.m_demo, partner, world( ) );
				bool        judged = true;
				if( !why && partner < last_of( m_partner ) ) {
					const body_step_t step = next_step( m_partner.m_demo, partner, world( ) );
					const sim_need_t* door = shut_door( place_of( m_partner, partner + 1 ) );
					judged                 = step.m_reason != body_reason_t::door || !door || door->m_judged;
					if( step.m_choice == body_choice_t::go ) {
						++m_ticks[ m_own ];
						if( door ) {
							fault( sim_fault_kind_t::ghosted, door->m_judged, 0, door->m_what );
							return false;
						}
					} else
						why = body_reason_name( step.m_reason );
					if( step.m_choice == body_choice_t::release )
						return release( step.m_reason, judged );
				}
				// a floor that was there may not go under one who stands; one that
				// never was may still come.
				m_floorless = floor || !why ? 0 : m_floorless + 1;
				m_floored   = ground_of( m_partner, partner ) && ( floor || m_floored );
				if( m_floorless > ( m_floored ? 0 : outcome_late ) )
					return release( body_reason_t::floor, true );
				if( m_on_time && !why && m_stood > stand_most )
					fault( sim_fault_kind_t::stood, m_judged, m_stood, m_stand );
				m_stood  = why ? m_stood + 1 : 0;
				m_stand  = why;
				m_judged = judged;
				return true;
			}

			// Rule 4. the run is over with the first fall: they reset. one the runner
			// is in the way of may still go on. false when it doesn't.
			bool release( body_reason_t reason, bool judged ) {
				if( reason == body_reason_t::runner ) {
					m_falls = 1;
					return true;
				}
				m_failed = m_ticks[ m_own ];
				fault( sim_fault_kind_t::broke, judged, 0, body_reason_name( reason ) );
				return false;
			}

			// a server tick of one released against the runner: it goes on from the
			// air once they are out of its way (takes_up).
			bool falls( ) {
				// it lost its speed across, not up or down.
				const std::int32_t at      = m_ticks[ m_own ];
				const float        seconds = static_cast< float >( m_falls ) / ticks_per_second;
				vector_t           place   = place_of( m_partner, at );
				place.m_z += ( place.m_z - place_of( m_partner, at - 1 ).m_z ) * ticks_per_second * seconds - 0.5f * gravity * seconds * seconds;
				if( takes_up( m_partner.m_demo, at, place, world( ) ) )
					m_falls = 0;
				else if( ++m_falls > fall_ticks ) {
					fault( sim_fault_kind_t::bumped, true, 0, body_reason_name( body_reason_t::runner ) );
					return false;
				}
				return true;
			}

			// neither robot goes on: whose fault that is.
			void stuck( ) {
				if( const sim_need_t* gone = m_stand ? taken_away( ) : nullptr ) {
					fault( sim_fault_kind_t::left, gone->m_judged, m_stood, gone->m_what );
					return;
				}
				if( m_absent )
					return;
				fault( sim_fault_kind_t::deadlock, m_stand || !m_wants ? m_judged : m_wants->m_judged, m_stood,
				       std::string( "it: " ) + ( m_stand ? m_stand : "at its end" ) + ", the runner: " + ( m_wants ? m_wants->m_what : "at their end" ) );
			}

			std::int32_t runner_tick( ) const noexcept {
				return m_ticks[ 1 - m_own ];
			}

			// a robot's own tick is in the next one's packet (in all 96 record demos),
			// and what changes in the world is timed by packets.
			std::int32_t runner_packet( ) const noexcept {
				return runner_tick( ) + 1;
			}

			// their packet has what the run's runner had done by a tick.
			bool runner_did( std::int32_t tick ) const noexcept {
				return runner_packet( ) >= when( tick );
			}

			std::int32_t when( std::int32_t tick ) const noexcept {
				return m_player.empty( ) || tick < 0 || static_cast< std::size_t >( tick ) >= m_player.size( ) ? tick : m_player[ static_cast< std::size_t >( tick ) ];
			}

			// what the runner misses for their next step, and what comes of it:
			// they wait, or it is gone, or they are in the air.
			const sim_need_t* runner_wants( sim_fault_kind_t& gone ) const noexcept {
				const std::int32_t runner  = runner_tick( );
				const std::int32_t partner = m_ticks[ m_own ];
				const bool         ground  = ground_of( m_runner, runner );
				std::int32_t       flight  = runner + 1;
				while( ground && flight < last_of( m_runner ) && !ground_of( m_runner, flight ) )
					++flight;
				for( const sim_need_t& need : m_runner.m_needs ) {
					if( need.m_first > flight )
						break;
					if( need.m_last <= runner || !need.m_through )
						continue;
					const bool now = need.m_first <= runner + 1;
					gone           = sim_fault_kind_t::ended;
					if( m_before >= need.m_until )
						return &need;
					// a jump to what the run's partner made during it: once ours is as far.
					const std::int32_t from = now || need.m_from <= runner ? need.m_from : runner + 1;
					gone                    = ground ? sim_fault_kind_t::waited : sim_fault_kind_t::late;
					if( partner < from && ( ground || ( now && partner + stand_most < from ) ) )
						return &need;
				}
				return nullptr;
			}

			// the last tie that was to keep what the runner finds gone.
			std::string tied_by( const sim_need_t& need ) const {
				std::string by = " without a tie";
				for( const tie_t& tie : m_partner.m_demo.m_ties ) {
					if( std::abs( tie.m_touch.m_end - need.m_until ) <= outcome_late && tie.m_touch.m_first <= need.m_last )
						by = std::string( " with a " ) + tie_kind_name( tie.m_kind ) + " tie at " + std::to_string( tie.m_block );
				}
				return by;
			}

			// what the partner needs for its next step or jump and the runner had, and ended.
			const sim_need_t* taken_away( ) const noexcept {
				const std::int32_t partner = m_ticks[ m_own ];
				std::int32_t       flight  = partner + 1;
				while( flight < last_of( m_partner ) && !ground_of( m_partner, flight ) )
					++flight;
				for( const sim_need_t& need : m_partner.m_needs ) {
					if( need.m_item != no_item && need.m_last > partner && need.m_first <= flight && runner_did( need.m_until ) )
						return &need;
				}
				return nullptr;
			}

			// where the partner's recording has the runner with it on a tick.
			vector_t runner_at( std::int32_t tick ) const noexcept {
				vector_t place = place_of( m_runner, tick );
				if( m_player.empty( ) )
					runner_place( m_partner.m_demo.m_runner_moments, tick, place );
				return place;
			}

			player_state_t runner_now( ) const noexcept {
				player_state_t state{ };
				state.m_position = runner_at( runner_tick( ) );
				state.m_grounded = ground_of( m_runner, runner_tick( ) );
				if( m_stepped ) {
					const vector_t before = runner_at( runner_tick( ) - 1 );
					state.m_velocity      = { ( state.m_position.m_x - before.m_x ) * ticks_per_second, ( state.m_position.m_y - before.m_y ) * ticks_per_second,
					                          ( state.m_position.m_z - before.m_z ) * ticks_per_second };
				}
				state.m_known = true;
				return state;
			}

			// the touch's thing was there for the runner's last step.
			bool thing_up( const touch_t& touch ) const noexcept {
				const std::int32_t partner = m_ticks[ m_own ];
				if( touch.m_kind == thing_kind_t::body )
					return apart( place_of( m_partner, partner ), touch.m_place ) <= hull_half;
				return partner >= there_from( m_partner.m_demo, touch ) && ( touch.m_end < 0 || m_before < touch.m_end );
			}

			// a tie, or one of the links that stay, holds the partner here.
			const char* partner_stands( ) noexcept {
				const std::int32_t runner = runner_tick( ), partner = m_ticks[ m_own ];
				const std::int32_t tie = standing_tie( m_partner.m_demo, runner_now( ), partner, m_ties );
				const char*        why = tie < 0 ? nullptr : tie_kind_name( m_partner.m_demo.m_ties[ static_cast< std::size_t >( tie ) ].m_kind );
				for( const link_t& link : m_partner.m_demo.m_links ) {
					if( why || link.m_block != partner )
						continue;
					const gate_kind_t kind = link.m_gates[ 0 ].m_kind;
					const bool        stays =
					    link.m_kind == link_kind_t::press || link.m_kind == link_kind_t::object || ( link.m_kind == link_kind_t::gel && link.m_source.m_name[ 0 ] ) ||
					    ( link.m_kind == link_kind_t::gate && link.m_side == link_side_t::wait && kind != gate_kind_t::door && kind != gate_kind_t::mover );
					// where the runner is, or what they did.
					const bool near = ( link.m_kind == link_kind_t::gate && link.m_side == link_side_t::ready ) || ( ( link.m_kind == link_kind_t::press || link.m_kind == link_kind_t::object ) && link.m_reach >= 0.0f );
					if( near ? apart( runner_at( runner ), link.m_place ) > link.m_reach + hull_half : stays && !runner_did( link.m_made ) )
						why = link_kind_name( link.m_kind );
				}
				return why;
			}

			// the runner uses a tie's thing now. their track is the recording's, so
			// that is when it has them do it; but the partner itself may be elsewhere.
			bool touching( const touch_t& touch ) const noexcept {
				if( !thing_up( touch ) )
					return false;
				const std::int32_t tick = runner_tick( );
				if( !m_player.empty( ) && touch.m_kind == thing_kind_t::portals ) {
					const vector_t from = runner_at( tick - 1 ), to = runner_at( tick );
					const auto     by = [ & ]( int entry ) {
                        return apart( from, touch.m_gates[ entry ].m_position ) <= ready_reach && apart( to, touch.m_gates[ 1 - entry ].m_position ) <= ready_reach;
					};
					return apart( from, to ) > hull_height && ( by( 0 ) || by( 1 ) );
				}
				if( !m_player.empty( ) && touch.m_kind != thing_kind_t::body )
					return was_near( m_partner.m_demo.m_runner_moments, touch.m_first, touch.m_last, runner_at( tick ), hull_height );
				const bool runs = std::any_of( m_runner.m_needs.begin( ), m_runner.m_needs.end( ), [ & ]( const sim_need_t& need ) {
					return need.m_touch && same_thing( *need.m_touch, touch ) && need.m_first <= tick && ( touch.m_kind == thing_kind_t::portals ? m_stepped && need.m_first == tick : need.m_last >= tick );
				} );
				if( touch.m_kind != thing_kind_t::body )
					return runs;
				const vector_t place = runner_at( tick ), own = place_of( m_partner, m_ticks[ m_own ] );
				const bool     top = std::fabs( place.m_x - own.m_x ) <= hull_half && std::fabs( place.m_y - own.m_y ) <= hull_half && std::fabs( place.m_z - own.m_z - hull_height ) <= hull_half;
				return top || ( !ground_of( m_runner, tick ) && meet( grown( runner_box( ), runs ? hit_reach : touch_live ), box_of( m_partner, m_ticks[ m_own ], own ) ) );
			}

			// a door the partner goes through on its step to a place, not in the
			// state it does that in.
			const sim_need_t* shut_door( const vector_t& to, std::size_t gate = no_item ) const noexcept {
				const std::vector< body_item_t >& items = m_partner.m_demo.m_items;
				for( const sim_need_t& need : m_partner.m_needs ) {
					if( need.m_through && need.m_item != no_item && items[ need.m_item ].m_kind == body_item_kind_t::gate &&
					    ( gate == no_item || static_cast< std::size_t >( items[ need.m_item ].m_gates[ 0 ] ) == gate ) && !there( need ) &&
					    apart( place_of( m_partner, need.m_first ), to ) == 0.0f )
						return &need;
				}
				return nullptr;
			}

			bool there( const sim_need_t& need ) const noexcept {
				return runner_did( need.m_from ) && !runner_did( need.m_until );
			}

			bool up( const life_t& life ) const noexcept {
				const std::int32_t partner = m_ticks[ m_own ] + 1;
				return partner >= life.m_from[ m_own ] && partner < life.m_until[ m_own ] && runner_did( life.m_from[ 1 - m_own ] ) && !runner_did( life.m_until[ 1 - m_own ] );
			}

			const sim_need_t* need_of( const body_item_t& item ) const noexcept {
				const std::size_t index = static_cast< std::size_t >( &item - m_partner.m_demo.m_items.data( ) );
				for( const sim_need_t& need : m_partner.m_needs ) {
					if( need.m_item == index )
						return &need;
				}
				return nullptr;
			}

			box_t runner_box( ) const noexcept {
				return box_of( m_runner, runner_tick( ), runner_at( runner_tick( ) ) );
			}

			box_t bridge_box( std::int32_t entity ) const noexcept {
				const demos::bridge_box_t& box = m_partner.m_demo.m_bridges[ static_cast< std::size_t >( entity - first_bridge ) ];
				return { box.m_mins, box.m_maxs };
			}

			// something under the feet: the runner, a bridge, or what the world
			// can't say (a lift, a cube), which is taken to be there.
			bool floor( box_t slab, const vector_t& feet ) const noexcept {
				if( meet( slab, runner_box( ) ) || std::any_of( m_bridges.begin( ), m_bridges.end( ), [ & ]( std::int32_t bridge ) {
					    return meet( slab, bridge_box( bridge ) );
				    } ) )
					return true;
				const std::int32_t step = m_ticks[ m_own ] + 1;
				for( const body_item_t& item : m_partner.m_demo.m_items ) {
					const auto under = [ & ]( std::int32_t at ) {
						return item.m_tick <= at && item.m_until >= at && apart( place_of( m_partner, at ), feet ) < 1.0f;
					};
					const bool here = item.m_kind == body_item_kind_t::floor && ( under( step ) || under( step - 1 ) || under( item.m_tick ) );
					if( !here )
						continue;
					const std::int32_t ground = demos::ground_at( m_partner.m_track, item.m_tick );
					const sim_need_t*  need   = need_of( item );
					return need ? there( *need ) : ground != 1 && ground != 2;
				}
				return true;
			}

			void find_bridges( ) {
				m_bridges.clear( );
				for( std::size_t index = 0; index < m_partner.m_bridges.size( ); ++index ) {
					if( up( m_partner.m_bridges[ index ] ) )
						m_bridges.push_back( first_bridge + static_cast< std::int32_t >( index ) );
				}
			}

			body_world_t world( ) const noexcept {
				body_world_t world{ };
				world.m_context = const_cast< Simulation* >( this );
				world.m_sweep   = []( void* context, const vector_t& from, const vector_t& to, const vector_t& mins, const vector_t& maxs, const std::int32_t* only, std::size_t count,
                                    std::int32_t, sweep_t& out ) {
                    const Simulation& self = *static_cast< Simulation* >( context );
                    out                    = { false, false, 1.0f, -1 };
                    if( !only ) {
                        out.m_hit = self.floor( { { from.m_x + mins.m_x, from.m_y + mins.m_y, to.m_z + mins.m_z }, { from.m_x + maxs.m_x, from.m_y + maxs.m_y, from.m_z + maxs.m_z } },
						                          { from.m_x, from.m_y, from.m_z - floor_over } );
                        return true;
                    }
                    const box_t before = moved( mins, maxs, from ), after = moved( mins, maxs, to );
                    for( std::size_t index = 0; index < count; ++index ) {
                        const std::int32_t entity = only[ index ];
                        if( entity >= first_door && entity < first_bridge ) {
                            out.m_hit |= self.shut_door( to, static_cast< std::size_t >( entity - first_door ) ) != nullptr;
                            continue;
                        }
                        const box_t box  = entity >= first_bridge ? self.bridge_box( entity ) : self.runner_box( );
                        const bool  flat = entity < first_door || std::min( { box.m_maxs.m_x - box.m_mins.m_x, box.m_maxs.m_y - box.m_mins.m_y, box.m_maxs.m_z - box.m_mins.m_z } ) <= bridge_thickness;
                        out.m_start_solid |= flat && meet( before, box );
                        out.m_hit |= flat && ( meet( before, box ) || meet( after, box ) );
                    }
                    return true;
				};
				world.m_pair_serves = []( void* context, const demos::gate_t& entry, const demos::gate_t& exit ) {
					const Simulation& self = *static_cast< Simulation* >( context );
					for( const demos::gate_t& one : self.m_partner.m_demo.m_gates ) {
						if( one.m_kind != gate_kind_t::portal || !serves( entry, one.m_position ) || !self.placed( one ) )
							continue;
						for( const demos::gate_t& two : self.m_partner.m_demo.m_gates ) {
							if( two.m_kind == gate_kind_t::portal && two.m_owner == one.m_owner && two.m_portal != one.m_portal && serves( exit, two.m_position ) && self.placed( two ) )
								return true;
						}
					}
					return false;
				};
				world.m_carrier_serves = []( void* context, const demos::carrier_use_t& use ) {
					const Simulation&    self = *static_cast< Simulation* >( context );
					const replay_demo_t& demo = self.m_partner.m_demo;
					for( const sim_need_t& need : self.m_partner.m_needs ) {
						if( need.m_item != no_item && demo.m_items[ need.m_item ].m_carrier >= 0 && &demo.m_carriers[ static_cast< std::size_t >( demo.m_items[ need.m_item ].m_carrier ) ] == &use )
							return self.there( need );
					}
					return true;
				};
				world.m_gate_open = []( void* context, const demos::gate_change_t& state, std::int32_t age ) {
					const Simulation&    self = *static_cast< Simulation* >( context );
					const replay_demo_t& demo = self.m_partner.m_demo;
					for( const sim_need_t& need : self.m_partner.m_needs ) {
						if( need.m_item != no_item && demo.m_items[ need.m_item ].m_state >= 0 && &demo.m_gate_changes[ static_cast< std::size_t >( demo.m_items[ need.m_item ].m_state ) ] == &state )
							return self.there( need ) && ( need.m_from <= self.m_partner.m_demo.m_run_start || self.m_server - self.m_since[ static_cast< std::size_t >( self.when( need.m_from ) ) ] >= age );
					}
					return true;
				};
				world.m_portal_near = []( void* context, const vector_t& place, float reach ) {
					const Simulation&                   self  = *static_cast< Simulation* >( context );
					const std::vector< demos::gate_t >& gates = self.m_partner.m_demo.m_gates;
					return std::any_of( gates.begin( ), gates.end( ), [ & ]( const demos::gate_t& gate ) {
						return gate.m_kind == gate_kind_t::portal && apart( gate.m_position, place ) <= reach && self.placed( gate ) &&
						       std::any_of( gates.begin( ), gates.end( ), [ & ]( const demos::gate_t& other ) {
							       return other.m_kind == gate_kind_t::portal && other.m_owner == gate.m_owner && other.m_portal != gate.m_portal && self.placed( other );
						       } );
					} );
				};
				world.m_runner          = runner_now( );
				world.m_runner_entity   = 2 - m_own;
				world.m_players_collide = runner_tick( ) < last_of( m_runner );  // through the end, wherever that is
				world.m_bridges         = { m_bridges.data( ), m_bridges.size( ) };
				world.m_gate_entities   = m_partner.m_gate_entities.data( );
				return world;
			}

			// a recorded portal is up: its owner's track says it.
			bool placed( const demos::gate_t& gate ) const noexcept {
				if( gate.m_owner == 2 - m_own )
					return runner_did( gate.m_open ) && ( gate.m_close < 0 || !runner_did( gate.m_close ) );
				const std::int32_t tick = m_ticks[ m_own ] + 1;
				return gate.m_owner != m_own + 1 || ( tick >= gate.m_open && ( gate.m_close < 0 || tick < gate.m_close ) );
			}

			const sim_pair_t&  m_pair;
			const sim_robot_t& m_partner;
			const sim_robot_t& m_runner;
			int                m_own;
			bool               m_absent;
			bool               m_on_time;  // the runner is never late

			const std::vector< sim_delay_t >& m_delays;
			std::size_t                       m_delay{ };  // the runner's next
			std::vector< tie_state_t >        m_ties;
			std::vector< std::int32_t >       m_player;  // ticks_of a player's own demo; empty for the run's runner
			std::vector< sim_fault_t >        m_faults;

			std::int32_t                m_server{ };
			std::int32_t                m_ticks[ 2 ]{ };
			std::int32_t                m_before{ };  // the partner's tick before this server tick
			std::vector< std::int32_t > m_since;      // the server tick each packet of the runner's was first there
			std::int32_t                m_falls{ };   // the server ticks since the partner fell against the runner
			std::int32_t                m_stood{ };   // how long it stands, and why; null while it goes on
			const char*                 m_stand{ };
			bool                        m_judged{ true };  // and whether the simulated world knows
			std::vector< std::int32_t > m_stops;           // the partner's tick at each of the runner's delays
			std::int32_t                m_floorless{ };    // its ticks standing on nothing
			bool                        m_floored{ };      // its floor was there while it stood on it
			std::int32_t                m_failed{ -1 };    // the partner's tick a thing ended or its jump broke at
			std::int32_t                m_delayed{ };      // the runner's ticks of the delay so far
			std::int32_t                m_waited{ };       // and of their wait, for what
			const sim_need_t*           m_wants{ };
			bool                        m_stepped{ };  // they went on this server tick
			std::vector< std::int32_t > m_bridges;     // those up now
		};
	}

	void prepare( sim_pair_t& pair, const demos::map_io_t* io ) {
		for( int own = 0; own < 2; ++own ) {
			sim_robot_t&         robot = pair.m_robots[ own ];
			const replay_demo_t& demo  = robot.m_demo;
			item_needs( pair, own, io );
			touch_needs( pair, own );
			std::stable_sort( robot.m_needs.begin( ), robot.m_needs.end( ), []( const sim_need_t& left, const sim_need_t& right ) {
				return left.m_first < right.m_first;
			} );
			for( const demos::bridge_box_t& box : demo.m_bridges )
				robot.m_bridges.push_back( bridge_life( pair, io, demo, box ) );
			for( std::size_t gate = 0; gate < demo.m_gates.size( ); ++gate )
				robot.m_entities.push_back( first_door + static_cast< std::int32_t >( gate ) );
			for( const std::int32_t& entity : robot.m_entities )
				robot.m_gate_entities.push_back( { &entity, 1 } );
		}
	}

	const char* sim_fault_name( sim_fault_kind_t kind ) noexcept {
		switch( kind ) {
		case sim_fault_kind_t::stood:
			return "stood";
		case sim_fault_kind_t::waited:
			return "runner waited";
		case sim_fault_kind_t::deadlock:
			return "deadlock";
		case sim_fault_kind_t::ended:
			return "already ended";
		case sim_fault_kind_t::late:
			return "too late";
		case sim_fault_kind_t::broke:
			return "jump broke";
		case sim_fault_kind_t::bumped:
			return "fell against the runner";
		case sim_fault_kind_t::ghosted:
			return "through a shut door";
		case sim_fault_kind_t::left:
			return "left behind";
		}
		return "?";
	}

	std::vector< sim_fault_t > simulate( const sim_pair_t& pair, int partner, const std::vector< sim_delay_t >& delays, bool absent, const sim_robot_t* player ) {
		Simulation                 played( pair, partner, delays, absent, player );
		std::vector< sim_fault_t > faults = played.run( );
		std::vector< sim_delay_t > left;
		if( faults.empty( ) || !played.take_back( left ) )
			return faults;
		// with none left it is the run with nobody late.
		return left.empty( ) ? std::vector< sim_fault_t >{ } : simulate( pair, partner, left, absent );
	}
}
