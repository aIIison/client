#include "partner_links.h"

#include "replay.h"
#include "text.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <utility>

// docs/recorded-partner-plan.md, "Links": each kind's Found rule, in the
// plan's order.
namespace p2sr::recorded_partner {
	namespace {
		constexpr float        ticks_per_second{ 60.0f };
		constexpr std::int32_t none{ -1 };

		std::int32_t seconds_ticks( float seconds ) noexcept {
			return static_cast< std::int32_t >( std::lround( seconds * ticks_per_second ) );
		}

		// the entities of the map that are the gate: its name, and a door's
		// parts (named gate-...).
		bool is_gate_entity( const demos::gate_t& gate, const demos::map_io_entity_t& entity ) noexcept {
			if( equal_without_case( entity.m_target_name, gate.m_name ) )
				return true;
			const std::size_t length = std::strlen( gate.m_name );
			return gate.m_kind == demos::gate_kind_t::door && entity.m_target_name.size( ) > length &&
			       starts_without_case( entity.m_target_name.c_str( ), gate.m_name, length ) && entity.m_target_name[ length ] == '-';
		}

		// a source of a gate: a button, or a trigger with a box.
		bool is_source( const demos::map_io_entity_t& entity ) noexcept {
			return demos::is_button( entity.m_class_name ) || ( entity.m_box && starts_without_case( entity.m_class_name.c_str( ), "trigger_", 8 ) );
		}

		bool partner_presses( const partner_outcome_t& outcome ) noexcept {
			return outcome.m_kind == outcome_kind_t::press || outcome.m_kind == outcome_kind_t::use;
		}

		// the first tick a track's hull is in a trigger's box; -1 never.
		template < typename moment_t >
		std::int32_t first_in( const std::vector< moment_t >& moments, const demos::map_io_entity_t& trigger ) noexcept {
			const volume_t volume{ true, trigger.m_mins, trigger.m_maxs, {} };
			return first_meet( moments, volume, std::numeric_limits< std::int32_t >::min( ), -1 );
		}

		// one activation of a gate's source: its tick, the runner's or the
		// partner's.
		struct activation_t {
			std::int32_t m_tick;
			bool         m_runner;
		};

		// the gate's sources' activations up to an outcome_late past its
		// opening: buttons the runner's robot track pressed down or the
		// partner's outcomes name, triggers a robot's hull was first in.
		void activations( const demos::map_io_t& io, const std::vector< std::size_t >& sources, const replay_demo_t& demo, const demos::robot_track_t* runner,
		                  std::int32_t latest, std::vector< activation_t >& out ) {
			static const std::vector< demos::press_change_t > no_presses;
			out.clear( );
			for( const std::size_t index : sources ) {
				const demos::map_io_entity_t& source = io.m_entities[ index ];
				if( !is_source( source ) )
					continue;
				if( !demos::is_button( source.m_class_name ) ) {
					const std::int32_t theirs = runner ? first_in( runner->m_moments, source ) : none;
					const std::int32_t ours   = first_in( demo.m_moments, source );
					if( theirs >= 0 && theirs <= latest )
						out.push_back( { theirs, true } );
					if( ours >= 0 && ours <= latest )
						out.push_back( { ours, false } );
					continue;
				}
				for( const demos::press_change_t& press : runner ? runner->m_presses : no_presses ) {
					if( press.m_down && press.m_tick <= latest && same_button( source, press.m_name, press.m_position ) )
						out.push_back( { press.m_tick, true } );
				}
				for( const partner_outcome_t& outcome : demo.m_outcomes ) {
					if( partner_presses( outcome ) && outcome.m_tick <= latest && same_button( source, outcome.m_name, outcome.m_position ) )
						out.push_back( { outcome.m_tick, false } );
				}
			}
		}

		link_t make( link_kind_t kind, link_side_t side, std::int32_t made, std::int32_t used ) noexcept {
			link_t link{ };
			link.m_kind    = kind;
			link.m_side    = side;
			link.m_made    = made;
			link.m_used    = used;
			link.m_end     = none;
			link.m_block   = none;
			link.m_loiter  = none;
			link.m_meeting = none;
			link.m_reach   = -1.0f;
			return link;
		}

		// the loitering before the block tick: the earliest moment from lo on
		// from which the partner stays within loiter_reach of its place there.
		std::int32_t loiter_from( const replay_demo_t& demo, std::int32_t block, std::int32_t lo ) noexcept {
			if( block < 0 )
				return block;
			path_t at{ };
			if( !path_at( demo.m_moments, block, at ) )
				return block;
			std::int32_t from = block;
			for( auto moment = demo.m_moments.rbegin( ); moment != demo.m_moments.rend( ); ++moment ) {
				if( moment->m_tick > block )
					continue;
				if( moment->m_tick < lo || apart( moment->m_position, at.m_position ) > loiter_reach )
					break;
				from = moment->m_tick;
			}
			return from;
		}

		// one past the partner's last outcome before limit, at least from
		// and the run's start.
		std::int32_t lowest( const replay_demo_t& demo, std::int32_t limit, std::int32_t from ) noexcept {
			std::int32_t lo = std::max( from, demo.m_run_start );
			for( const partner_outcome_t& outcome : demo.m_outcomes ) {
				if( outcome.m_tick < limit )
					lo = std::max( lo, outcome.m_tick + 1 );
			}
			return lo;
		}

		// the block tick, loitering and lag of a link: block before limit
		// from at least from; lag as its kind says.
		void finish( const replay_demo_t& demo, link_t& link, std::int32_t limit, std::int32_t from = std::numeric_limits< std::int32_t >::min( ) ) noexcept {
			// a hold stands from its use on: standing before it would make the
			// partner late behind a runner on time. a partner in the air from
			// the use to its ending act had jumped before it: no block, and
			// build_links drops it (its shot still waits for the runner going
			// into the pair, #1026).
			if( link.m_side == link_side_t::hold )
				from = std::max( from, link.m_used );
			link.m_block = block_tick( demo, limit, from );
			// in the air from its last ground on, and what it flies into (the
			// runner's portals, a bridge, a moving part) came only well after
			// it left it (more than a packet step): a jump it trusted it for,
			// committed (Bridge Repulsion's orange, #1516; Propulsion
			// Retrieval's orange over the panels blue's button turns, which
			// move at 864, 32 ticks after it left the ground; Turret Walls'
			// orange over the turrets toward @exit_door, 9 ticks before it
			// opened, #1541). a fizzler keeps its block, and a single portal
			// isn't flown into (pressed_source).
			const demos::gate_kind_t gate    = link.m_gates[ 0 ].m_kind;
			const bool               trusted = ( link.m_kind == link_kind_t::portal && link.m_gates[ 1 ].m_name[ 0 ] ) || link.m_kind == link_kind_t::carrier ||
			                     ( link.m_kind == link_kind_t::gate &&
			                       ( gate == demos::gate_kind_t::mover || gate == demos::gate_kind_t::projector || gate == demos::gate_kind_t::door ) );
			if( trusted && link.m_side == link_side_t::wait && link.m_block >= 0 && link.m_block + outcome_late < link.m_made )
				link.m_block = none;
			link.m_loiter = loiter_from( demo, link.m_block, lowest( demo, limit, from ) );
			// a portal trip has no length: its hold counts trips (m_uses) instead.
			// the other holds' use lasts, and the recording's margin from its
			// start to the last standing place is all the game can't tell (AT7).
			if( link.m_side == link_side_t::hold )
				link.m_lag = link.m_kind == link_kind_t::portal || link.m_block < 0 ? 0 : link.m_block - link.m_used;
			else if( link.m_side == link_side_t::wait &&
			         ( link.m_kind == link_kind_t::gate || link.m_kind == link_kind_t::join || link.m_kind == link_kind_t::carrier || link.m_kind == link_kind_t::gel ) )
				link.m_lag = std::min( std::max( link.m_block - link.m_made, 0 ), settle_cap );
			else
				link.m_lag = 0;
		}

		// ---- 1 and 2: portals --------------------------------------------------

		void portal_links( replay_demo_t& demo, const demos::robot_track_t* runner, std::vector< link_t >& out ) {
			const std::int32_t                  own   = portal_owner( demo.m_robot );
			const std::int32_t                  other = own == 1 ? 2 : own == 2 ? 1
			                                                                    : 0;
			const std::vector< demos::gate_t >& gates = demo.m_gates;

			// 1: the partner through the runner's portals. its block is after
			// its trip before: the runner's next pair may wait on that trip (a
			// hold of theirs), so standing before it would stand for good.
			std::int32_t trip_before = std::numeric_limits< std::int32_t >::min( );
			for( std::size_t index = 1; other != 0 && index < demo.m_moments.size( ); ++index ) {
				const demos::demo_moment_t& from = demo.m_moments[ index - 1 ];
				const demos::demo_moment_t& to   = demo.m_moments[ index ];
				if( from.m_tick <= demo.m_run_start || !trip( from.m_tick, from.m_position, to.m_tick, to.m_position ) )
					continue;
				const demos::gate_t* entry = portal_near( gates, other, from.m_tick, from.m_position );
				const demos::gate_t* exit  = portal_near( gates, other, from.m_tick, to.m_position );
				if( !entry || !exit || entry == exit )
					continue;
				link_t link       = make( link_kind_t::portal, link_side_t::wait, std::max( entry->m_open, exit->m_open ), from.m_tick );
				link.m_gates[ 0 ] = *entry;
				link.m_gates[ 1 ] = *exit;
				finish( demo, link, link.m_used, trip_before );
				out.push_back( link );
				trip_before = to.m_tick;
			}

			// 2: the runner through the partner's portals, once a placement.
			if( !runner || own == 0 )
				return;
			using pair_t = std::pair< const demos::gate_t*, const demos::gate_t* >;
			std::vector< pair_t >                       used;
			const std::vector< demos::track_moment_t >& moments = runner->m_moments;
			// the runner's step into moments[ index ]: the partner's portals it went
			// in at and out of, or none; key: either way.
			const auto trip_through = [ & ]( std::size_t index ) -> pair_t {
				const demos::track_moment_t& from = moments[ index - 1 ];
				const demos::track_moment_t& to   = moments[ index ];
				if( from.m_tick <= demo.m_run_start || !trip( from.m_tick, from.m_position, to.m_tick, to.m_position ) )
					return { };
				const demos::gate_t* entry = portal_near( gates, own, from.m_tick, from.m_position );
				const demos::gate_t* exit  = portal_near( gates, own, from.m_tick, to.m_position );
				if( !entry || !exit || entry == exit )
					return { };
				return { entry, exit };
			};
			const auto key = []( const pair_t& pair ) {
				return pair_t{ std::min( pair.first, pair.second ), std::max( pair.first, pair.second ) };
			};
			for( std::size_t index = 1; index < moments.size( ); ++index ) {
				const pair_t pair = trip_through( index );
				if( !pair.first || std::find( used.begin( ), used.end( ), key( pair ) ) != used.end( ) )
					continue;
				used.push_back( key( pair ) );
				const std::int32_t   k    = moments[ index - 1 ].m_tick;
				const demos::gate_t* ends = closing( pair.first, pair.second, k );
				if( !ends )
					continue;
				link_t link       = make( link_kind_t::portal, link_side_t::hold, std::max( pair.first->m_open, pair.second->m_open ), k );
				link.m_end        = ends->m_close;
				link.m_gates[ 0 ] = *pair.first;
				link.m_gates[ 1 ] = *pair.second;
				finish( demo, link, shot_act( demo, *ends, link.m_end ) );
				// the trips the recording's runner made through it up to b, this one too.
				link.m_uses = 0;
				for( std::size_t later = index; link.m_block >= 0 && later < moments.size( ) && moments[ later - 1 ].m_tick <= link.m_block; ++later )
					link.m_uses += key( trip_through( later ) ) == key( pair ) ? 1 : 0;
				out.push_back( link );
			}
		}

		// ---- 3, 4, 5: gates ----------------------------------------------------

		// a bridge or funnel projector's: the first tick from its opening the
		// partner used what it projects, before it closed; -1 for none.
		std::int32_t first_carried( const replay_demo_t& demo, const demos::gate_t& gate ) noexcept {
			const std::int32_t own = portal_owner( demo.m_robot );
			for( const demos::carrier_use_t& use : demo.m_carriers ) {
				if( use.m_player == own && use.m_projector == gate.m_entity && use.m_tick >= gate.m_open && ( gate.m_close < 0 || use.m_tick < gate.m_close ) )
					return use.m_tick;
			}
			return none;
		}

		// a door's sequences up to c, when the partner met it, so open then:
		// gates_from takes a door's next sequence for its closing, and an
		// open idle after the opening animation isn't one (Propulsion
		// Crushers' @exit_door: open 1 at 1202, 2 at 1310, the partner
		// through at 1381).
		void values_until( const replay_demo_t& demo, demos::gate_t& gate, std::int32_t c ) noexcept {
			for( const demos::gate_change_t& change : demo.m_gate_changes ) {
				const std::int64_t* begin = gate.m_values;
				const std::int64_t* end   = begin + gate.m_value_count;
				if( change.m_entity == gate.m_entity && change.m_prop == demos::gate_prop_t::sequence && change.m_prop == gate.m_prop && change.m_tick > gate.m_open &&
				    change.m_tick <= c && gate.m_value_count < 4 && std::find( begin, end, change.m_value ) == end )
					gate.m_values[ gate.m_value_count++ ] = change.m_value;
			}
		}

		// the join's met input leads to the gate (sources: behind( io, gate )).
		bool opens( const demos::map_io_t& io, const demos::gate_t& gate, const std::vector< std::size_t >& sources, const track_meeting_t& meeting ) noexcept {
			const demos::map_io_entity_t* target = named( io, meeting.m_target );
			return target && ( is_gate_entity( gate, *target ) ||
			                   std::find( sources.begin( ), sources.end( ), static_cast< std::size_t >( target - io.m_entities.data( ) ) ) != sources.end( ) );
		}

		// the straight line between two places goes through the entity's box.
		bool crosses( const demos::map_io_entity_t& entity, const vector_t& from, const vector_t& to ) noexcept {
			float enter = 0.0f;
			float leave = 1.0f;
			for( float vector_t::* axis : { &vector_t::m_x, &vector_t::m_y, &vector_t::m_z } ) {
				const float along = to.*axis - from.*axis;
				const float low   = entity.m_mins.*axis - from.*axis;
				const float high  = entity.m_maxs.*axis - from.*axis;
				if( along == 0.0f ) {
					if( low > 0.0f || high < 0.0f )
						return false;
					continue;
				}
				enter = std::max( enter, std::min( low / along, high / along ) );
				leave = std::min( leave, std::max( low / along, high / along ) );
			}
			return entity.m_box && enter <= leave;
		}

		// the partner's first portal shot through a fizzler while it was off:
		// the command's tick, before until (-1: no end); -1 for none.
		std::int32_t first_shot( const replay_demo_t& demo, const demos::map_io_t& io, const demos::gate_t& gate, std::int32_t until ) noexcept {
			if( gate.m_kind != demos::gate_kind_t::fizzler )
				return none;
			for( const partner_outcome_t& shot : demo.m_outcomes ) {
				const std::int32_t act = shot.m_kind == outcome_kind_t::portal ? press_act( demo, shot.m_portal == 2 ? button_attack2 : button_attack, shot.m_tick ) : none;
				path_t             at{ };
				if( act < gate.m_open || ( gate.m_close >= 0 && act >= gate.m_close ) || ( until >= 0 && act >= until ) || !path_at( demo.m_moments, act, at ) )
					continue;
				const vector_t eye{ at.m_position.m_x, at.m_position.m_y, at.m_position.m_z + eye_height };
				if( std::any_of( io.m_entities.begin( ), io.m_entities.end( ), [ & ]( const demos::map_io_entity_t& entity ) {
					    return is_gate_entity( gate, entity ) && crosses( entity, eye, shot.m_position );
				    } ) )
					return act;
			}
			return none;
		}

		void gate_links( replay_demo_t& demo, const demos::map_io_t& io, const demos::robot_track_t* runner, std::vector< link_t >& out ) {
			std::vector< activation_t > found;
			for( const demos::gate_t& gate : demo.m_gates ) {
				if( !waited_gate( gate.m_kind ) )
					continue;
				const std::vector< std::size_t > sources = behind( io, gate );
				const volume_t                   volume  = volume_of( gate, &io );

				// 3: the partner meets a gate it didn't open after it opened,
				// shoots through the fizzler, or uses the bridge or funnel of
				// a projector switched on.
				const bool         projector = gate.m_kind == demos::gate_kind_t::projector;
				std::int32_t       c         = gate.m_open <= demo.m_run_start ? none : projector ? first_carried( demo, gate )
				                                                                                  : first_meet( demo.m_moments, volume, gate.m_open, -1 );
				const std::int32_t shot      = gate.m_open <= demo.m_run_start ? none : first_shot( demo, io, gate, c );
				if( shot >= 0 )
					c = shot;
				if( c >= 0 ) {
					// a join's met input leads to it: the join's.
					const bool joins = std::any_of( demo.m_meetings.begin( ), demo.m_meetings.end( ), [ & ]( const track_meeting_t& meeting ) {
						return opens( io, gate, sources, meeting );
					} );
					// who opened it: the last activation of its sources, the
					// runner's in a tie. not the partner's own.
					activations( io, sources, demo, runner, gate.m_open + outcome_late, found );
					std::int32_t last = none;
					for( const activation_t& one : found )
						last = std::max( last, one.m_tick );
					const bool runners = std::any_of( found.begin( ), found.end( ), [ & ]( const activation_t& one ) {
						return one.m_runner && one.m_tick >= last - outcome_late;
					} );
					if( !joins && ( found.empty( ) || runners ) ) {
						link_t link       = make( link_kind_t::gate, link_side_t::wait, gate.m_open, c );
						link.m_gates[ 0 ] = gate;
						link.m_volume     = volume;
						values_until( demo, link.m_gates[ 0 ], c );
						finish( demo, link, c );
						// a fizzler is off at once, with no swing to wait out; not 0, so
						// it is watched from its opening on and seen off counts, though
						// it is on again by b (a quick step on Gel Maze's button).
						if( shot >= 0 )
							link.m_lag = std::min( link.m_lag, 1 );
						out.push_back( link );
					}
				}

				if( !runner || projector )
					continue;
				for( const partner_outcome_t& outcome : demo.m_outcomes ) {
					const std::int32_t q = outcome.m_tick;
					if( !partner_presses( outcome ) || !leads_to( io, sources, outcome.m_name, outcome.m_position ) )
						continue;

					// 4: a floor button the partner stands on while the runner
					// passes the gate it holds open.
					if( outcome.m_kind == outcome_kind_t::press ) {
						const std::int32_t e = held_until( demo, outcome );
						const std::int32_t k = e >= 0 && gate.m_open >= q && gate.m_open <= e ? first_meet( runner->m_moments, volume, q, e + 1 ) : none;
						if( k >= 0 ) {
							link_t link       = make( link_kind_t::gate, link_side_t::hold, gate.m_open, k );
							link.m_end        = e;
							link.m_gates[ 0 ] = gate;
							link.m_volume     = volume;
							finish( demo, link, e - outcome_early );
							out.push_back( link );
						}
						continue;
					}

					// 5: a timed gate the partner opens for the runner.
					if( gate.m_open < q || gate.m_open > q + settle_cap || gate.m_close < 0 )
						continue;
					const bool                   ended_by_partner = std::any_of( demo.m_outcomes.begin( ), demo.m_outcomes.end( ), [ & ]( const partner_outcome_t& one ) {
                        return std::abs( one.m_tick - gate.m_close ) <= outcome_late;
                    } );
					const std::int32_t           k                = ended_by_partner ? none : first_meet( runner->m_moments, volume, gate.m_open, gate.m_close );
					const demos::track_moment_t* there            = moment_at( runner->m_moments, q );
					if( k < 0 || !there )
						continue;
					link_t link       = make( link_kind_t::gate, link_side_t::ready, gate.m_open, k );
					link.m_gates[ 0 ] = gate;
					link.m_volume     = volume;
					link.m_place      = gate.m_position;
					link.m_reach      = apart( there->m_position, gate.m_position );
					finish( demo, link, q );
					out.push_back( link );
				}
			}
		}

		// ---- 6: joins ----------------------------------------------------------------

		void join_links( replay_demo_t& demo, const demos::map_io_t* io, std::vector< link_t >& out ) {
			const std::int32_t last = demo.m_commands.empty( ) ? demo.m_run_start : demo.m_commands.back( ).m_tick;
			for( std::size_t index = 0; index < demo.m_meetings.size( ); ++index ) {
				const track_meeting_t& meeting = demo.m_meetings[ index ];
				std::int32_t           c       = last + 1;
				for( const demos::demo_moment_t& moment : demo.m_moments ) {
					if( moment.m_tick > meeting.m_meet && !in_box( meeting.m_box, moment.m_position ) ) {
						c = moment.m_tick;
						break;
					}
				}
				// the partner meets a door the join opens before it leaves the box:
				// it uses the join there, and stands before the door, not with its
				// hull through one our game hasn't opened (Cooperative Polarity's
				// @exit_door on the box's edge, #1546). not when it stood on no
				// ground in the box before it.
				for( std::size_t gate = 0; io && gate < demo.m_gates.size( ); ++gate ) {
					const demos::gate_t& door = demo.m_gates[ gate ];
					if( door.m_kind != demos::gate_kind_t::door || door.m_open <= demo.m_run_start || !opens( *io, door, behind( *io, door ), meeting ) )
						continue;
					const std::int32_t meets = first_meet( demo.m_moments, volume_of( door, io ), std::max( door.m_open, meeting.m_meet ), c );
					if( meets >= 0 && block_tick( demo, meets, meeting.m_arrive ) >= 0 )
						c = meets;
				}
				link_t link    = make( link_kind_t::join, link_side_t::wait, meeting.m_meet, c );
				link.m_meeting = static_cast< std::int32_t >( index );
				finish( demo, link, c, meeting.m_arrive );
				// an exit stands in its box from the track's last tick.
				if( meeting.m_kind == meetings::kind_t::exit ) {
					link.m_block  = last;
					link.m_loiter = loiter_from( demo, last, lowest( demo, c, meeting.m_arrive ) );
					link.m_lag    = std::min( std::max( last - link.m_made, 0 ), settle_cap );
				}
				out.push_back( link );
			}
		}

		// ---- 7: presses that need every robot's --------------------------------------

		// a button (its targetname and place) is one of a press group's: by
		// name, or by place for an unnamed one.
		bool of_group( const meetings::meeting_t& group, const char* name, const vector_t& position ) noexcept {
			return std::any_of( group.m_presses.begin( ), group.m_presses.end( ), [ & ]( const meetings::press_t& press ) {
				return name[ 0 ] ? equal_without_case( press.m_entity, name ) : apart( press.m_position, position ) <= button_reach;
			} );
		}

		// the map's button at a place, which tells those of one name apart;
		// null for none.
		const demos::map_io_entity_t* button_at( const demos::map_io_t& io, const vector_t& position ) noexcept {
			const auto found = std::find_if( io.m_entities.begin( ), io.m_entities.end( ), [ & ]( const demos::map_io_entity_t& entity ) {
				return demos::is_button( entity.m_class_name ) && apart( entity.m_origin, position ) <= button_reach;
			} );
			return found == io.m_entities.end( ) ? nullptr : &*found;
		}

		// how long a press of a group's button lasts, in ticks: the group's
		// window, or that button's own timer when it has none.
		std::int32_t press_lasts( const demos::map_io_t& io, const meetings::meeting_t& group, const vector_t& position ) noexcept {
			const demos::map_io_entity_t* button = group.m_window < 0.0f ? button_at( io, position ) : nullptr;
			const std::string*            delay  = button ? demos::map_value( *button, "Delay" ) : nullptr;
			double                        seconds{ };
			return seconds_ticks( delay && parse_decimal( *delay, seconds ) ? static_cast< float >( seconds ) : std::max( group.m_window, 0.0f ) );
		}

		// the entity that hears the runner's press: the group's logic. one
		// without a name (a listener) goes by its buttons', so the branch it
		// listens to that this button sets; empty for none.
		const char* press_target( const demos::map_io_t& io, const meetings::meeting_t& group, const demos::press_change_t& press ) noexcept {
			if( !equal_without_case( group.m_logic, press.m_name ) )
				return group.m_logic.c_str( );
			const demos::map_io_entity_t* button = button_at( io, press.m_position );
			for( std::size_t at = 0; button && at < button->m_output_count; ++at ) {
				const demos::map_io_output_t& output = io.m_outputs[ button->m_first_output + at ];
				if( equal_without_case( output.m_output, "OnPressed" ) && equal_without_case( output.m_input, "SetValue" ) )
					return output.m_target.c_str( );
			}
			return "";
		}

		// a press group's link for the partner's press at q of one of its
		// buttons, when the runner pressed another of them so that the group
		// fired: its last button down at q, or pressed within the window after
		// (both held at once with no window: before the partner's comes up).
		void press_link( replay_demo_t& demo, const demos::map_io_t& io, const demos::robot_track_t& runner, const partner_outcome_t& outcome,
		                 const meetings::meeting_t& group, std::vector< link_t >& out ) {
			const std::int32_t q    = outcome.m_tick;
			const std::int32_t ours = press_lasts( io, group, outcome.m_position );
			std::int32_t       up   = std::numeric_limits< std::int32_t >::max( );  // the partner's button comes up
			for( const demos::press_change_t& change : demo.m_presses ) {
				if( !change.m_down && change.m_entity == outcome.m_entity && change.m_tick > q ) {
					up = change.m_tick;
					break;
				}
			}
			const demos::press_change_t* chosen = nullptr;
			for( std::size_t index = 0; index < runner.m_presses.size( ); ++index ) {
				const demos::press_change_t& press = runner.m_presses[ index ];
				// by entity: a group's buttons can share one name.
				if( !press.m_down || press.m_entity == outcome.m_entity || !of_group( group, press.m_name, press.m_position ) )
					continue;
				std::int32_t released = std::numeric_limits< std::int32_t >::max( );
				for( std::size_t later = index + 1; later < runner.m_presses.size( ); ++later ) {
					if( !runner.m_presses[ later ].m_down && runner.m_presses[ later ].m_entity == press.m_entity ) {
						released = runner.m_presses[ later ].m_tick;
						break;
					}
				}
				const bool down_at_q = press.m_tick <= q && ( released > q || q - press.m_tick <= press_lasts( io, group, press.m_position ) );
				const bool after_q   = press.m_tick > q && ( ours > 0 ? press.m_tick - q <= ours : press.m_tick < up );
				if( down_at_q || ( after_q && !chosen ) )
					chosen = &press;
			}
			if( !chosen )
				return;
			link_t link = make( link_kind_t::press, link_side_t::wait, chosen->m_tick, q );
			copy_text( link.m_target, sizeof( link.m_target ), press_target( io, group, *chosen ) );
			link.m_window = group.m_window;
			finish( demo, link, q );
			// pressed only after the block tick: the partner goes once the runner
			// is as near its button as the run's was at that tick.
			const std::int32_t from = link.m_block >= 0 ? link.m_block : q;
			if( chosen->m_tick > from ) {
				const demos::track_moment_t* there = moment_at( runner.m_moments, from );
				link.m_place                       = chosen->m_position;
				link.m_reach                       = there ? apart( there->m_position, chosen->m_position ) : -1.0f;
			}
			out.push_back( link );
		}

		void press_links( replay_demo_t& demo, const meetings::meetings_t& meetings, const demos::map_io_t& io, const demos::robot_track_t& runner,
		                  std::vector< link_t >& out ) {
			for( const meetings::meeting_t& group : meetings.m_meetings ) {
				if( group.m_kind != meetings::kind_t::both_press || group.m_presses.size( ) < 2 )
					continue;
				for( const partner_outcome_t& outcome : demo.m_outcomes ) {
					if( partner_presses( outcome ) && of_group( group, outcome.m_name, outcome.m_position ) )
						press_link( demo, io, runner, outcome, group, out );
				}
			}
			// twin levers the runner pressed its half of (press_pairs).
			std::vector< press_pair_t > pairs;
			press_pairs( demo, pairs );
			for( const press_pair_t& pair : pairs ) {
				if( !pair.m_theirs )
					continue;
				link_t link       = make( link_kind_t::press, link_side_t::wait, pair.m_other.m_open, pair.m_use );
				link.m_gates[ 0 ] = pair.m_other;
				copy_text( link.m_target, sizeof( link.m_target ), pair.m_other.m_name );
				if( pair.m_other.m_open > pair.m_use ) {
					const demos::track_moment_t* there = moment_at( runner.m_moments, pair.m_use );
					link.m_place                       = pair.m_other.m_position;
					link.m_reach                       = there ? apart( there->m_position, pair.m_other.m_position ) : -1.0f;
				}
				finish( demo, link, pair.m_use );
				out.push_back( link );
			}
		}

		// ---- 8: objects ----------------------------------------------------------------

		void object_links( replay_demo_t& demo, std::vector< link_t >& out ) {
			for( const partner_held_t& held : demo.m_held ) {
				if( held.m_from <= demo.m_run_start || held.m_path.empty( ) )
					continue;
				std::int32_t brought = none;
				for( const demos::taken_t& taken : demo.m_taken ) {
					if( taken.m_entity == held.m_entity && taken.m_tick < held.m_from )
						brought = taken.m_tick;
				}
				const bool ours_since = std::any_of( demo.m_held.begin( ), demo.m_held.end( ), [ & ]( const partner_held_t& one ) {
					return one.m_entity == held.m_entity && one.m_from > brought && one.m_from < held.m_from;
				} );
				if( ours_since )
					continue;
				// or the world brought it on its own clock (a dropper on a
				// timer from the map's spawn, which our game runs off the run's
				// start by its own load) and it lay where the partner took it
				// for catch_lead ticks: Catapult Catch's cube, at the run's
				// 507 and in a test drive at 626.
				std::int32_t tick{ };
				vector_t     place{ };
				if( brought < 0 && !catch_hold( demo, held, tick, place ) ) {
					for( const demos::demo_moment_t& point : held.m_coming ) {
						if( apart( point.m_position, held.m_path.front( ).m_position ) <= match_reach ) {
							brought = point.m_tick;
							break;
						}
					}
					if( brought > held.m_from - catch_lead )
						brought = none;
				}
				if( brought < 0 )
					continue;
				link_t link  = make( link_kind_t::object, link_side_t::wait, brought, held.m_from );
				link.m_place = held.m_path.front( ).m_position;
				finish( demo, link, held.m_from );
				out.push_back( link );
			}
		}

		// ---- 9: contact ----------------------------------------------------------------

		// two hulls at feet touch: under two half widths apart across, under
		// a hull's height up or down.
		bool touch( const vector_t& one, const vector_t& other ) noexcept {
			return std::fabs( one.m_x - other.m_x ) < hull_half * 2.0f && std::fabs( one.m_y - other.m_y ) < hull_half * 2.0f &&
			       std::fabs( one.m_z - other.m_z ) < hull_height;
		}

		void contact_links( replay_demo_t& demo, const demos::robot_track_t& runner, const demos::robot_track_t* partner, const demos::robot_track_t* seen,
		                    std::vector< link_t >& out ) {
			const std::int32_t runner_entity  = portal_owner( runner.m_robot );
			const std::int32_t partner_entity = portal_owner( demo.m_robot );

			// the partner on the runner: a wait from the stretch's first tick;
			// and a touch in the air, a wait for the runner to be as far along.
			// tick by tick: a guest's moments are 3 or 4 ticks apart.
			const std::int32_t first = demo.m_moments.empty( ) ? 0 : std::max( demo.m_moments.front( ).m_tick, demo.m_run_start + 1 );
			const std::int32_t last  = demo.m_moments.empty( ) ? -1 : demo.m_moments.back( ).m_tick;
			bool               on{ }, bumping{ };
			for( std::int32_t tick = first; partner && tick <= last; ++tick ) {
				path_t at{ };
				path_at( demo.m_moments, tick, at );
				const std::int32_t           ground = demos::ground_at( *partner, tick );
				const demos::track_moment_t* theirs = moment_at( runner.m_moments, tick );
				const bool                   now_on = ground == runner_entity && theirs;
				if( now_on && !on ) {
					// the runner's place from the packets the ground came in: a
					// guest's own show it some ticks late (Advanced Polarity).
					const demos::track_moment_t* under = seen ? moment_at( seen->m_moments, tick ) : nullptr;
					link_t                       link  = make( link_kind_t::contact, link_side_t::wait, tick, tick );
					link.m_place                       = ( under ? under : theirs )->m_position;
					finish( demo, link, tick );
					out.push_back( link );
				}
				on = now_on;

				const bool now_bumping = theirs && ground < 0 && demos::funnel_at( *partner, tick ) < 0 && touch( at.m_position, theirs->m_position );
				if( now_bumping && !bumping ) {
					link_t link  = make( link_kind_t::contact, link_side_t::wait, tick, tick );
					link.m_place = theirs->m_position;
					finish( demo, link, tick );
					const demos::track_moment_t* before = link.m_block >= 0 ? moment_at( runner.m_moments, link.m_block ) : nullptr;
					link.m_reach                        = before ? apart( before->m_position, theirs->m_position ) : -1.0f;
					out.push_back( link );
				}
				bumping = now_bumping;
			}

			// the runner on the partner: a hold from the stretch's first tick
			// until the partner moves away from where it stood.
			for( std::size_t index = 0; index < runner.m_grounds.size( ); ++index ) {
				const demos::track_ground_t& ground = runner.m_grounds[ index ];
				if( ground.m_entity != partner_entity || ground.m_tick <= demo.m_run_start )
					continue;
				const std::int32_t k   = ground.m_tick;
				const std::int32_t off = index + 1 < runner.m_grounds.size( ) ? runner.m_grounds[ index + 1 ].m_tick : std::numeric_limits< std::int32_t >::max( );
				path_t             stood{ };
				if( !path_at( demo.m_moments, k, stood ) )
					continue;
				std::int32_t e = none;
				for( const demos::demo_moment_t& moment : demo.m_moments ) {
					if( moment.m_tick >= off && apart( moment.m_position, stood.m_position ) > hull_half ) {
						e = moment.m_tick;
						break;
					}
				}
				if( e < 0 )
					continue;
				link_t link  = make( link_kind_t::contact, link_side_t::hold, k, k );
				link.m_end   = e;
				link.m_place = stood.m_position;
				finish( demo, link, e );
				out.push_back( link );
			}
		}

		// ---- 10: carriers --------------------------------------------------------------

		// a bridge or funnel out of the other robot's portals: the partner on
		// the runner's waits for the runner's pair; the runner on the
		// partner's holds the partner's pair, once a placement.
		void carrier_links( replay_demo_t& demo, std::vector< link_t >& out ) {
			const std::int32_t                                                     own   = portal_owner( demo.m_robot );
			const std::int32_t                                                     other = own == 1 ? 2 : own == 2 ? 1
			                                                                                                       : 0;
			std::vector< std::pair< const demos::gate_t*, const demos::gate_t* > > used;
			for( const demos::carrier_use_t& use : demo.m_carriers ) {
				if( other == 0 || use.m_source < 0 || use.m_tick <= demo.m_run_start )
					continue;
				const demos::gate_t* exit  = gate_of( demo.m_gates, demos::gate_kind_t::portal, use.m_source, use.m_tick );
				const demos::gate_t* entry = exit ? paired( demo.m_gates, *exit, use.m_tick ) : nullptr;
				if( !entry )
					continue;
				if( use.m_player == own && exit->m_owner == other ) {
					link_t link       = make( link_kind_t::carrier, link_side_t::wait, std::max( entry->m_open, exit->m_open ), use.m_tick );
					link.m_gates[ 0 ] = *entry;
					link.m_gates[ 1 ] = *exit;
					link.m_funnel     = use.m_kind == demos::carrier_kind_t::funnel;
					finish( demo, link, link.m_used );
					out.push_back( link );
					continue;
				}
				if( use.m_player != other || exit->m_owner != own )
					continue;
				const std::pair< const demos::gate_t*, const demos::gate_t* > pair{ std::min( entry, exit ), std::max( entry, exit ) };
				if( std::find( used.begin( ), used.end( ), pair ) != used.end( ) )
					continue;
				used.push_back( pair );
				const std::int32_t   k    = use.m_tick;
				const demos::gate_t* ends = closing( entry, exit, k );
				if( !ends )
					continue;
				link_t link       = make( link_kind_t::carrier, link_side_t::hold, std::max( entry->m_open, exit->m_open ), k );
				link.m_end        = ends->m_close;
				link.m_gates[ 0 ] = *entry;
				link.m_gates[ 1 ] = *exit;
				link.m_funnel     = use.m_kind == demos::carrier_kind_t::funnel;
				finish( demo, link, shot_act( demo, *ends, link.m_end ) );
				out.push_back( link );
			}
		}
	}

	// ---- 11: gel ---------------------------------------------------------------------

	namespace {
		// faster across than a robot walks (175): speed gel.
		constexpr float gel_speed{ 280.0f };
		constexpr int   speed_moments{ 6 };
		// a rise this much faster than before: bounce gel. a jump is 222.
		constexpr float        bounce_gain{ 150.0f };
		constexpr std::int32_t gel_look{ 5 };
		constexpr float        jump_cap{ 300.0f };
		constexpr std::int32_t flight_ticks{ 8 };
		// moments further apart than this don't make a step of motion.
		constexpr std::int32_t gel_gap{ 4 };

		bool robot_entity( std::int32_t entity ) noexcept {
			return entity == 1 || entity == 2;
		}

		// the hull at feet meets a trigger_catapult's or trigger_push's box.
		bool pushed( const demos::map_io_t& io, const vector_t& feet ) noexcept {
			for( const demos::map_io_entity_t& entity : io.m_entities ) {
				if( entity.m_box && ( equal_without_case( entity.m_class_name, "trigger_catapult" ) || equal_without_case( entity.m_class_name, "trigger_push" ) ) &&
				    meets( { true, entity.m_mins, entity.m_maxs, {} }, feet ) )
					return true;
			}
			return false;
		}

		bool tripped( const demos::robot_track_t& track, std::int32_t from, std::int32_t to ) noexcept {
			return std::any_of( track.m_trips.begin( ), track.m_trips.end( ), [ & ]( std::int32_t tick ) {
				return tick >= from && tick <= to;
			} );
		}

		float across( const vector_t& velocity ) noexcept {
			return std::hypot( velocity.m_x, velocity.m_y );
		}

		// the gain at index is a bounce: see gel_moves.
		bool bounce( const std::vector< demos::demo_moment_t >& moments, const demos::robot_track_t& track, const demos::map_io_t& io, std::size_t index ) {
			const demos::demo_moment_t& before = moments[ index - 1 ];
			const demos::demo_moment_t& now    = moments[ index ];
			const float                 was    = moment_velocity( moments, index - 1 ).m_z;
			const float                 rise   = moment_velocity( moments, index ).m_z;
			if( was > standing_speed || rise <= bounce_gain )
				return false;
			float top = was;
			for( std::size_t at = index - 1; at-- > 0 && moments[ at ].m_tick >= now.m_tick - gel_look; )
				top = std::max( top, moment_velocity( moments, at ).m_z );
			// a jump off bounce gel goes higher than a jump alone (222).
			bool jump = false;
			for( std::size_t at = index >= 3 ? index - 3 : 0; at <= index; ++at )
				jump |= ( ( moments[ at ].m_buttons | moments[ at ].m_buttons_seen ) & button_jump ) != 0;
			if( rise - top < bounce_gain || ( jump && rise < jump_cap ) || tripped( track, before.m_tick - 3, now.m_tick + 1 ) ||
			    robot_entity( demos::ground_at( track, before.m_tick ) ) )
				return false;
			if( demos::funnel_at( track, before.m_tick ) >= 0 || demos::funnel_at( track, now.m_tick ) >= 0 || pushed( io, before.m_position ) || pushed( io, now.m_position ) )
				return false;
			// then flying up under gravity (10 a tick) for two moments or more.
			int          flying = 0;
			float        last   = rise;
			std::int32_t tick   = now.m_tick;
			for( std::size_t at = index + 1; at < moments.size( ) && moments[ at ].m_tick <= now.m_tick + flight_ticks; ++at ) {
				const float        speed = moment_velocity( moments, at ).m_z;
				const std::int32_t gap   = moments[ at ].m_tick - tick;
				if( gap <= 0 )
					continue;
				const float fall = ( last - speed ) / static_cast< float >( gap );
				// the moment after may still rise: velocities are from the
				// moments around, so a bounce between two shows in both.
				if( at == index + 1 && speed > last && demos::ground_at( track, moments[ at ].m_tick ) < 0 ) {
					last = speed;
					tick = moments[ at ].m_tick;
					continue;
				}
				if( demos::ground_at( track, moments[ at ].m_tick ) >= 0 || speed <= 0.0f || fall < 5.0f || fall > 15.0f )
					return false;
				++flying;
				last = speed;
				tick = moments[ at ].m_tick;
			}
			return flying >= 2;
		}

		// a map sprayer of a name, any of them (a name may be on two) that test
		// holds for.
		template < typename test_t >
		bool any_sprayer( const demos::map_io_t& io, const char* name, test_t test ) {
			return std::any_of( io.m_entities.begin( ), io.m_entities.end( ), [ & ]( const demos::map_io_entity_t& entity ) {
				return equal_without_case( entity.m_class_name, "info_paint_sprayer" ) && equal_without_case( entity.m_target_name, name ) && test( entity );
			} );
		}

		// a sprayer's gel: its PaintType, bounce when unset.
		std::int32_t sprayer_power( const demos::map_io_entity_t& sprayer ) noexcept {
			const std::string* type = demos::map_value( sprayer, "PaintType" );
			return type ? std::atoi( type->c_str( ) ) : bounce_gel;
		}

		// a place in a sprayer's stream: ahead of it, within gate_reach of the
		// line it aims along.
		// shortcut: a straight line; blobs fall, so a portal far under the arc of a sprayer aimed across is missed. Follow the arc when a map needs it.
		bool in_stream( const demos::map_io_entity_t& sprayer, const vector_t& place ) noexcept {
			constexpr float    radians = 3.14159265f / 180.0f;
			const std::string* angles  = demos::map_value( sprayer, "angles" );
			char*              yaw_text{ };
			const float        pitch = angles ? std::strtof( angles->c_str( ), &yaw_text ) : 0.0f;
			const float        yaw   = angles ? std::strtof( yaw_text, nullptr ) : 0.0f;
			const vector_t     aim{ std::cos( pitch * radians ) * std::cos( yaw * radians ), std::cos( pitch * radians ) * std::sin( yaw * radians ), -std::sin( pitch * radians ) };
			const vector_t&    from  = sprayer.m_origin;
			const float        ahead = ( place.m_x - from.m_x ) * aim.m_x + ( place.m_y - from.m_y ) * aim.m_y + ( place.m_z - from.m_z ) * aim.m_z;
			return ahead > 0.0f && apart( place, { from.m_x + aim.m_x * ahead, from.m_y + aim.m_y * ahead, from.m_z + aim.m_z * ahead } ) <= gate_reach;
		}

		// a gel move's source: the last sprayer of its gel switched on before
		// it, and the runner's pair its stream went in through while it ran,
		// the one standing last before it ended or the move came.
		void gel_source( const replay_demo_t& demo, const demos::map_io_t& io, const gel_move_t& move, link_t& link ) {
			const auto its_gel = [ & ]( const demos::map_io_entity_t& sprayer ) {
				return sprayer_power( sprayer ) == move.m_power;
			};
			for( const demos::gate_t& gate : demo.m_gates ) {
				if( gate.m_kind == demos::gate_kind_t::sprayer && gate.m_open < move.m_tick && any_sprayer( io, gate.m_name, its_gel ) )
					link.m_source = gate;
			}
			const demos::gate_t& source = link.m_source;
			if( !source.m_name[ 0 ] )
				return;
			link.m_made                = source.m_open;
			const std::int32_t   own   = portal_owner( demo.m_robot );
			const std::int32_t   other = own == 1 ? 2 : own == 2 ? 1
			                                                     : 0;
			const std::int32_t   end   = source.m_close < 0 || source.m_close > move.m_tick ? move.m_tick : source.m_close;
			const demos::gate_t* entry = nullptr;
			for( const demos::gate_t& gate : demo.m_gates ) {
				const auto aims_at = [ & ]( const demos::map_io_entity_t& sprayer ) {
					return in_stream( sprayer, gate.m_position );
				};
				if( gate.m_kind == demos::gate_kind_t::portal && other != 0 && gate.m_owner == other && gate.m_open < end && ( gate.m_close < 0 || gate.m_close > source.m_open ) &&
				    any_sprayer( io, source.m_name, aims_at ) )
					entry = &gate;
			}
			const demos::gate_t* exit = entry ? paired( demo.m_gates, *entry, ( entry->m_close < 0 || entry->m_close > end ? end : entry->m_close ) - 1 ) : nullptr;
			if( !exit )
				return;
			link.m_gates[ 0 ] = *entry;
			link.m_gates[ 1 ] = *exit;
			link.m_made       = std::max( { source.m_open, entry->m_open, exit->m_open } );
		}

		// 1 before the partner's own press of a button that switched a gel
		// link's sprayer on: the stream's portal the runner placed first,
		// alone (#1521). the sprayer runs for a while only, so pressed before
		// the runner got that far, its gel misses the pair for good (#1531:
		// the map's timer stops it, 2.5 s after Propulsion Retrieval's press,
		// 1.3 s after Vault Entrance's; the recording's close is that timer).
		// a sprayer that never stops needs no wait. when the recording's
		// portal came after the block, an on-time runner would hold the
		// partner up, so the runner on its recorded path at the block minus
		// half the time the stream outlasted the pair frees it too: that late,
		// the pair still stands while the sprayer runs (the place, not the
		// distance to the portal: it is shot from afar, and Retrieval's
		// orange walks away from it).
		void pressed_source( const replay_demo_t& demo, const demos::map_io_t& io, const demos::robot_track_t* runner, const link_t& gel, std::vector< link_t >& out ) {
			const demos::gate_t& source = gel.m_source;
			if( !gel.m_gates[ 1 ].m_name[ 0 ] || source.m_close < 0 )
				return;
			const demos::gate_t&             first   = gel.m_gates[ 0 ].m_open <= gel.m_gates[ 1 ].m_open ? gel.m_gates[ 0 ] : gel.m_gates[ 1 ];
			const std::vector< std::size_t > sources = behind( io, source );
			for( const partner_outcome_t& outcome : demo.m_outcomes ) {
				const std::int32_t q = outcome.m_tick;
				if( !partner_presses( outcome ) || q > source.m_open || q < source.m_open - settle_cap || !leads_to( io, sources, outcome.m_name, outcome.m_position ) )
					continue;
				const bool known = std::any_of( out.begin( ), out.end( ), [ & ]( const link_t& one ) {
					return one.m_kind == link_kind_t::portal && one.m_used == q && one.m_gates[ 0 ].m_entity == first.m_entity && one.m_gates[ 0 ].m_open == first.m_open;
				} );
				if( known )
					continue;
				link_t link       = make( link_kind_t::portal, link_side_t::wait, first.m_open, q );
				link.m_gates[ 0 ] = first;
				finish( demo, link, q );
				const std::int32_t           late  = ( source.m_close - gel.m_made ) / 2;
				const demos::track_moment_t* there = runner && link.m_block >= 0 && first.m_open > link.m_block ? moment_at( runner->m_moments, link.m_block - late ) : nullptr;
				if( there && there->m_tick > demo.m_run_start ) {
					link.m_place = there->m_position;
					link.m_reach = path_reach;
				}
				out.push_back( link );
			}
		}

		void gel_links( replay_demo_t& demo, const demos::map_io_t& io, const demos::robot_track_t& partner, const demos::robot_track_t* runner, std::vector< link_t >& out ) {
			const bool sprayer = std::any_of( io.m_entities.begin( ), io.m_entities.end( ), []( const demos::map_io_entity_t& entity ) {
				return equal_without_case( entity.m_class_name, "info_paint_sprayer" );
			} );
			if( !sprayer )
				return;
			std::vector< gel_move_t > moves;
			gel_moves( demo.m_moments, partner, io, demo.m_run_start, moves );
			for( const gel_move_t& move : moves ) {
				link_t link  = make( link_kind_t::gel, link_side_t::wait, move.m_tick, move.m_tick );
				link.m_place = move.m_place;
				link.m_power = move.m_power;
				gel_source( demo, io, move, link );
				finish( demo, link, move.m_tick );
				out.push_back( link );
				pressed_source( demo, io, runner, link, out );
			}
		}
	}

	void gel_moves( const std::vector< demos::demo_moment_t >& moments, const demos::robot_track_t& track, const demos::map_io_t& io, std::int32_t from,
	                std::vector< gel_move_t >& out ) {
		out.clear( );
		int         running{ };
		std::size_t first{ };
		for( std::size_t index = 1; index <= moments.size( ); ++index ) {
			const bool step = index < moments.size( ) && moments[ index ].m_tick > from && moments[ index ].m_tick - moments[ index - 1 ].m_tick <= gel_gap;
			bool       fast = false;
			if( step ) {
				const std::int32_t was = moments[ index - 1 ].m_tick, now = moments[ index ].m_tick;
				const std::int32_t ground = demos::ground_at( track, now );
				fast                      = demos::ground_at( track, was ) >= 0 && ground >= 0 && !robot_entity( ground ) && demos::funnel_at( track, now ) < 0 &&
				       across( moment_velocity( moments, index ) ) > gel_speed && across( moment_velocity( moments, index ) ) + standing_speed >= across( moment_velocity( moments, index - 1 ) );
			}
			if( fast && running++ == 0 )
				first = index;
			if( !fast ) {
				if( running >= speed_moments )
					out.push_back( { moments[ first ].m_tick, moments[ first ].m_position, speed_gel } );
				running = 0;
			}
			if( step && bounce( moments, track, io, index ) )
				out.push_back( { moments[ index ].m_tick, moments[ index - 1 ].m_position, bounce_gel } );
		}
		std::sort( out.begin( ), out.end( ), []( const gel_move_t& left, const gel_move_t& right ) {
			return left.m_tick < right.m_tick;
		} );
	}

	const char* link_kind_name( link_kind_t kind ) noexcept {
		switch( kind ) {
		case link_kind_t::portal:
			return "portal";
		case link_kind_t::gate:
			return "gate";
		case link_kind_t::join:
			return "join";
		case link_kind_t::press:
			return "press";
		case link_kind_t::object:
			return "object";
		case link_kind_t::contact:
			return "contact";
		case link_kind_t::carrier:
			return "carrier";
		case link_kind_t::gel:
			return "gel";
		}
		return "?";
	}

	const char* link_side_name( link_side_t side ) noexcept {
		switch( side ) {
		case link_side_t::wait:
			return "wait";
		case link_side_t::hold:
			return "hold";
		case link_side_t::ready:
			return "ready";
		}
		return "?";
	}

	bool grounded( const std::vector< demos::demo_moment_t >& moments, std::size_t index ) noexcept {
		const float z = moment_velocity( moments, index ).m_z;
		return std::fabs( z ) <= standing_speed || ( index > 0 && moment_velocity( moments, index - 1 ).m_z < 0.0f && z >= 0.0f );
	}

	std::int32_t block_tick( const replay_demo_t& demo, std::int32_t limit, std::int32_t from ) noexcept {
		const std::int32_t lo = lowest( demo, limit, from );
		for( std::size_t index = demo.m_moments.size( ); index-- > 0; ) {
			const std::int32_t tick = demo.m_moments[ index ].m_tick;
			if( tick >= limit )
				continue;
			if( tick < lo )
				break;
			if( grounded( demo.m_moments, index ) )
				return tick;
		}
		return none;
	}

	void build_links( replay_demo_t& demo, const meetings::meetings_t* meetings, const demos::map_io_t* io, const demos::robot_track_t* runner,
	                  const demos::robot_track_t* partner, const demos::robot_track_t* seen ) {
		std::vector< link_t >& out = demo.m_links;
		out.clear( );
		portal_links( demo, runner, out );
		// kind 6 needs the track's meetings, and the map's entities for its doors; 3, 4, 5 and 7 them too.
		join_links( demo, io, out );
		if( meetings && io ) {
			gate_links( demo, *io, runner, out );
			if( runner )
				press_links( demo, *meetings, *io, *runner, out );
		}
		object_links( demo, out );
		if( runner )
			contact_links( demo, *runner, partner, seen, out );
		carrier_links( demo, out );
		if( io && partner )
			gel_links( demo, *io, *partner, runner, out );
		// a hold is never committed (AT7): in the air from the runner's use
		// until it ended the thing, the partner held nothing.
		out.erase( std::remove_if( out.begin( ), out.end( ),
		                           []( const link_t& link ) {
			                           return link.m_side == link_side_t::hold && link.m_block < 0;
		                           } ),
		           out.end( ) );
		std::stable_sort( out.begin( ), out.end( ), []( const link_t& left, const link_t& right ) {
			return ( left.m_block >= 0 ? left.m_block : left.m_used ) < ( right.m_block >= 0 ? right.m_block : right.m_used );
		} );
	}

	// ---- shared --------------------------------------------------------------------

	const demos::gate_t* portal_near( const std::vector< demos::gate_t >& gates, std::int32_t owner, std::int32_t tick, const vector_t& at ) noexcept {
		const demos::gate_t* nearest = nullptr;
		float                best    = gate_reach;
		for( const demos::gate_t& gate : gates ) {
			if( gate.m_kind != demos::gate_kind_t::portal || gate.m_owner != owner || gate.m_open > tick || ( gate.m_close >= 0 && gate.m_close <= tick ) )
				continue;
			const float away = apart( gate.m_position, at );
			if( away <= best ) {
				best    = away;
				nearest = &gate;
			}
		}
		return nearest;
	}

	volume_t volume_of( const demos::gate_t& gate, const demos::map_io_t* io ) noexcept {
		const demos::map_io_entity_t* entity = io ? named( *io, gate.m_name ) : nullptr;
		if( entity && entity->m_box )
			return { true, entity->m_mins, entity->m_maxs, gate.m_position };
		return { false, { }, { }, gate.m_position };
	}

	std::vector< std::size_t > behind( const demos::map_io_t& io, const demos::gate_t& gate ) {
		std::vector< std::size_t > seen, now, next;
		for( std::size_t index = 0; index < io.m_entities.size( ); ++index ) {
			if( is_gate_entity( gate, io.m_entities[ index ] ) )
				now.push_back( index );
		}
		for( int depth = 0; depth <= max_depth && !now.empty( ); ++depth ) {
			next.clear( );
			for( const std::size_t reached : now ) {
				const std::string& name = io.m_entities[ reached ].m_target_name;
				for( std::size_t owner = 0; owner < io.m_entities.size( ); ++owner ) {
					const demos::map_io_entity_t& sender = io.m_entities[ owner ];
					if( std::find( seen.begin( ), seen.end( ), owner ) != seen.end( ) )
						continue;
					for( std::size_t at = 0; at < sender.m_output_count; ++at ) {
						if( !targets( io.m_outputs[ sender.m_first_output + at ].m_target, name ) )
							continue;
						seen.push_back( owner );
						if( !is_source( sender ) )
							next.push_back( owner );
						break;
					}
				}
			}
			now.swap( next );
		}
		return seen;
	}

	bool leads_to( const demos::map_io_t& io, const std::vector< std::size_t >& sources, const char* name, const vector_t& position ) noexcept {
		return std::any_of( sources.begin( ), sources.end( ), [ & ]( std::size_t index ) {
			return demos::is_button( io.m_entities[ index ].m_class_name ) && same_button( io.m_entities[ index ], name, position );
		} );
	}

	std::int32_t press_act( const replay_demo_t& demo, std::uint32_t button, std::int32_t tick ) noexcept {
		std::int32_t press = none;
		bool         down  = false;
		for( const demos::demo_usercmd_t& command : demo.m_commands ) {
			if( command.m_tick > tick )
				break;
			const bool now = ( command.m_command.m_buttons & button ) != 0;
			if( now && !down && command.m_tick >= tick - outcome_early - shot_span )
				press = command.m_tick;
			down = now;
		}
		return press >= 0 ? press : tick - outcome_early;
	}

	std::int32_t shot_act( const replay_demo_t& demo, const demos::gate_t& portal, std::int32_t tick ) noexcept {
		return press_act( demo, portal.m_portal == 2 ? button_attack2 : button_attack, tick );
	}

	std::int32_t held_until( const replay_demo_t& demo, const partner_outcome_t& press ) noexcept {
		std::int32_t up = none;
		for( const demos::press_change_t& change : demo.m_presses ) {
			if( !change.m_down && change.m_entity == press.m_entity && change.m_tick > press.m_tick ) {
				up = change.m_tick;
				break;
			}
		}
		for( const partner_outcome_t& off : demo.m_outcomes ) {
			if( up >= 0 && ( off.m_kind == outcome_kind_t::release || off.m_kind == outcome_kind_t::pickup ) && std::abs( off.m_tick - up ) <= outcome_late )
				return off.m_tick;
		}
		return none;
	}

	const demos::gate_t* closing( const demos::gate_t* entry, const demos::gate_t* exit, std::int32_t k ) noexcept {
		const demos::gate_t* first = nullptr;
		for( const demos::gate_t* gate : { entry, exit } ) {
			if( gate->m_close >= k && ( !first || gate->m_close < first->m_close ) )
				first = gate;
		}
		return first;
	}

	bool waited_gate( demos::gate_kind_t kind ) noexcept {
		return kind == demos::gate_kind_t::door || kind == demos::gate_kind_t::fizzler || kind == demos::gate_kind_t::mover || kind == demos::gate_kind_t::projector;
	}

	const demos::gate_t* gate_of( const std::vector< demos::gate_t >& gates, demos::gate_kind_t kind, std::int32_t entity, std::int32_t tick ) noexcept {
		for( const demos::gate_t& gate : gates ) {
			if( gate.m_kind == kind && gate.m_entity == entity && gate.m_open <= tick && ( gate.m_close < 0 || gate.m_close > tick ) )
				return &gate;
		}
		return nullptr;
	}

	const demos::gate_t* paired( const std::vector< demos::gate_t >& gates, const demos::gate_t& one, std::int32_t tick ) noexcept {
		for( const demos::gate_t& gate : gates ) {
			if( gate.m_kind == demos::gate_kind_t::portal && gate.m_owner == one.m_owner && gate.m_portal != one.m_portal && gate.m_open <= tick &&
			    ( gate.m_close < 0 || gate.m_close > tick ) )
				return &gate;
		}
		return nullptr;
	}

	const demos::track_moment_t* moment_at( const std::vector< demos::track_moment_t >& moments, std::int32_t tick ) noexcept {
		auto at = std::upper_bound( moments.begin( ), moments.end( ), tick, []( std::int32_t wanted, const demos::track_moment_t& one ) {
			return wanted < one.m_tick;
		} );
		if( at == moments.begin( ) )
			return nullptr;
		--at;
		return tick - at->m_tick <= max_moment_gap ? &*at : nullptr;
	}

	const demos::map_io_entity_t* named( const demos::map_io_t& io, const char* name ) noexcept {
		for( const demos::map_io_entity_t& entity : io.m_entities ) {
			if( equal_without_case( entity.m_target_name, name ) )
				return &entity;
		}
		return nullptr;
	}

	bool targets( const std::string& target, const std::string& name ) noexcept {
		if( target.empty( ) || name.empty( ) )
			return false;
		if( target.back( ) == '*' )
			return starts_without_case( name.c_str( ), target.c_str( ), target.size( ) - 1 );
		return equal_without_case( target, name.c_str( ) );
	}

	bool meets( const volume_t& volume, const vector_t& feet ) noexcept {
		const vector_t low{ feet.m_x - hull_half, feet.m_y - hull_half, feet.m_z };
		const vector_t high{ feet.m_x + hull_half, feet.m_y + hull_half, feet.m_z + hull_height };
		if( volume.m_box )
			return low.m_x <= volume.m_maxs.m_x && high.m_x >= volume.m_mins.m_x && low.m_y <= volume.m_maxs.m_y && high.m_y >= volume.m_mins.m_y &&
			       low.m_z <= volume.m_maxs.m_z && high.m_z >= volume.m_mins.m_z;
		const vector_t nearest{ std::clamp( volume.m_center.m_x, low.m_x, high.m_x ), std::clamp( volume.m_center.m_y, low.m_y, high.m_y ),
		                        std::clamp( volume.m_center.m_z, low.m_z, high.m_z ) };
		return apart( nearest, volume.m_center ) <= gate_reach;
	}

	bool trip( std::int32_t from_tick, const vector_t& from, std::int32_t to_tick, const vector_t& to ) noexcept {
		return to_tick > from_tick && apart( from, to ) * ticks_per_second >= fastest * static_cast< float >( to_tick - from_tick );
	}

	bool same_button( const demos::map_io_entity_t& button, const char* name, const vector_t& position ) noexcept {
		return button.m_target_name.empty( ) || !name[ 0 ] ? apart( button.m_origin, position ) <= button_reach : equal_without_case( button.m_target_name, name );
	}
}
