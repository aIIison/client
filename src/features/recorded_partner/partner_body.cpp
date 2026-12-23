#include "partner_body.h"

#include "console.h"
#include "partner_links.h"
#include "replay.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <iterator>
#include <limits>

// docs/recorded_partner.md, "The partner's body".
namespace p2sr::recorded_partner {
	vector_t place_at( const replay_demo_t& demo, std::int32_t tick ) noexcept {
		path_t path{ };
		path_at( demo.m_moments, tick, path );

		return path.m_position;
	}

	vector_t place_beside( const replay_demo_t& demo, std::int32_t tick, const body_world_t& world ) noexcept {
		const vector_t at = place_at( demo, tick );

		if( world.m_aside_tick < 0 || tick < world.m_aside_tick || tick > world.m_aside_tick + 1 )
			return at;

		const vector_t& off = world.m_aside[ tick - world.m_aside_tick ];

		return { at.m_x + off.m_x, at.m_y + off.m_y, at.m_z + off.m_z };
	}

	namespace {
		constexpr std::int32_t none{ -1 };

		// what a robot stood on at a tick: the packet after it shows it.
		std::int32_t stood_on( const demos::robot_track_t& track, std::int32_t tick ) noexcept {
			return demos::ground_at( track, tick + 1 );
		}

		bool open_at( const demos::gate_t& gate, std::int32_t tick ) noexcept {
			return gate.m_open <= tick && ( gate.m_close < 0 || gate.m_close > tick );
		}

		// the other robot's player.
		std::int32_t other_player( const replay_demo_t& demo ) noexcept {
			return 3 - portal_owner( demo.m_robot );
		}

		// ---- what the recording needed (the loader thread) ------------------------------

		body_item_t make( body_item_kind_t kind, std::int32_t first, std::int32_t last ) noexcept {
			body_item_t item{ };
			item.m_kind  = kind;
			item.m_tick  = first;
			item.m_until = last;

			return item;
		}

		// the recorded pair of a trip from one moment to the next: the robot's
		// whose portals are nearest to them.
		void find_pair( const std::vector< demos::gate_t >& gates, const demos::demo_moment_t& from,
		                const demos::demo_moment_t& to, body_item_t& item ) noexcept {
			float best = ( std::numeric_limits< float >::max )( );

			for( const std::int32_t owner : { 1, 2 } ) {
				const demos::gate_t* entry = portal_near( gates, owner, from.m_tick, from.m_position );
				const demos::gate_t* exit  = portal_near( gates, owner, from.m_tick, to.m_position );

				if( !entry || !exit || entry == exit )
					continue;

				const float away = apart( entry->m_position, from.m_position ) +
				                   apart( exit->m_position, to.m_position );

				if( away >= best )
					continue;

				best              = away;
				item.m_gates[ 0 ] = static_cast< std::int32_t >( entry - gates.data( ) );
				item.m_gates[ 1 ] = static_cast< std::int32_t >( exit - gates.data( ) );
			}
		}

		// the partner's portal trips, on the step its path jumps on (path_at's
		// middle of the two moments). from the moments, not m_trips: those come
		// a packet later and count the other robot's too.
		void trip_items( const replay_demo_t& demo, std::vector< body_item_t >& out ) {
			for( std::size_t index = 1; index < demo.m_moments.size( ); ++index ) {
				const demos::demo_moment_t& from = demo.m_moments[ index - 1 ];
				const demos::demo_moment_t& to   = demo.m_moments[ index ];
				path_t                      path{ };

				if( from.m_tick >= to.m_tick || !path_at( demo.m_moments, from.m_tick, path ) || !path.m_portal )
					continue;

				const std::int32_t tick = from.m_tick + ( to.m_tick - from.m_tick + 1 ) / 2;
				body_item_t        item = make( body_item_kind_t::trip, tick, tick );

				find_pair( demo.m_gates, from, to, item );

				if( item.m_gates[ 0 ] < 0 )
					console_detail( "[p2sr] recorded partner: its jump at run tick %d isn't checked: the recording has "
					                "no portals there\n",
					                tick );

				out.push_back( item );
			}
		}

		// the body at a tick is in front of a portal's plane, all of it.
		bool clear_of_plane( const replay_demo_t& demo, std::int32_t tick, const demos::gate_t& gate ) noexcept {
			const vector_t               normal = forward_of( gate.m_angles );
			const vector_t               at     = place_at( demo, tick );
			const demos::runner_state_t* state  = demos::runner_at( demo.m_runner_states, tick );
			const float                  height = state && state->m_ducked ? ducked_height : player_height;
			const float                  front  = ( at.m_x - gate.m_position.m_x ) * normal.m_x +
			                    ( at.m_y - gate.m_position.m_y ) * normal.m_y +
			                    ( at.m_z - gate.m_position.m_z ) * normal.m_z;

			return front >= hull_half * ( std::fabs( normal.m_x ) + std::fabs( normal.m_y ) ) +
			                    height * std::max( -normal.m_z, 0.0f ) - 0.1f;
		}

		// a trip's m_clear, m_clear_after and m_stand. between the trips before and after
		// it: beyond them the path is elsewhere.
		void clear_ticks( const replay_demo_t& demo, std::size_t index, body_item_t& trip ) noexcept {
			if( trip.m_gates[ 0 ] < 0 )
				return;

			const auto   is_trip = []( const body_item_t& item ) { return item.m_kind == body_item_kind_t::trip; };
			std::int32_t first{ }, last{ static_cast< std::int32_t >( demo.m_on_ground.size( ) ) - 1 };

			for( std::size_t before = 0; before < index; ++before )
				first = is_trip( demo.m_items[ before ] ) ? demo.m_items[ before ].m_tick : first;

			for( std::size_t after = demo.m_items.size( ); --after > index; )
				last = is_trip( demo.m_items[ after ] ) ? demo.m_items[ after ].m_tick - 1 : last;

			const demos::gate_t& entry = demo.m_gates[ static_cast< std::size_t >( trip.m_gates[ 0 ] ) ];
			const demos::gate_t& exit  = demo.m_gates[ static_cast< std::size_t >( trip.m_gates[ 1 ] ) ];

			for( std::int32_t tick = trip.m_tick - 1; tick >= first && trip.m_clear < 0; --tick )
				trip.m_clear = clear_of_plane( demo, tick, entry ) ? tick : none;

			trip.m_clear_after = trip.m_tick;

			while( trip.m_clear_after < last && !clear_of_plane( demo, trip.m_clear_after, exit ) )
				++trip.m_clear_after;

			for( std::int32_t tick = trip.m_clear; tick >= 0 && trip.m_stand < 0; --tick ) {
				const bool in_other = std::any_of( demo.m_items.begin( ),
				                                   demo.m_items.begin( ) + static_cast< std::ptrdiff_t >( index ),
				                                   [ & ]( const body_item_t& item ) {
					                                   return is_trip( item ) && item.m_clear >= 0 &&
					                                          tick > item.m_clear && tick <= item.m_clear_after;
				                                   } );
				trip.m_stand        = demo.m_on_ground[ static_cast< std::size_t >( tick ) ] && !in_other ? tick : none;
			}
		}

		// the linked pair whose portal the partner is in at a tick, the near one
		// first: within portal_zone of it, it may stand on what is at the other.
		void pair_at( const replay_demo_t& demo, std::int32_t tick, std::int32_t ( &pair )[ 2 ] ) noexcept {
			const vector_t at   = place_at( demo, tick );
			float          best = portal_zone;

			pair[ 0 ] = pair[ 1 ] = none;

			for( std::int32_t owner = 1; owner <= 2; ++owner ) {
				const demos::gate_t* near = portal_near( demo.m_gates, owner, tick, at );
				const demos::gate_t* other =
				    near && apart( near->m_position, at ) <= best ? paired( demo.m_gates, *near, tick ) : nullptr;

				if( !other )
					continue;

				best      = apart( near->m_position, at );
				pair[ 0 ] = static_cast< std::int32_t >( near - demo.m_gates.data( ) );
				pair[ 1 ] = static_cast< std::int32_t >( other - demo.m_gates.data( ) );
			}
		}

		// the partner's use of a bridge or a funnel at a tick, in m_carriers;
		// -1 for none.
		std::int32_t carrier_at( const replay_demo_t& demo, demos::carrier_kind_t kind, std::int32_t tick ) noexcept {
			for( std::size_t index = 0; index < demo.m_carriers.size( ); ++index ) {
				const demos::carrier_use_t& use = demo.m_carriers[ index ];

				if( use.m_player == portal_owner( demo.m_robot ) && use.m_kind == kind && use.m_tick <= tick &&
				    ( use.m_until < 0 || use.m_until > tick ) )
					return static_cast< std::int32_t >( index );
			}

			return none;
		}

		// when something was made, and by the partner itself.
		struct made_t {
			bool         m_known;
			std::int32_t m_tick;
			bool         m_own;
		};

		// a stretch's: the pair it came out of, as it stood then, and its
		// projector switched on (one that never changed was on from the start).
		made_t carrier_made( const replay_demo_t& demo, const demos::carrier_use_t& use ) noexcept {
			made_t               made{ true, ( std::numeric_limits< std::int32_t >::min )( ), false };
			const demos::gate_t* source = nullptr;

			for( const demos::gate_t& gate : demo.m_gates ) {
				if( gate.m_kind == demos::gate_kind_t::portal && gate.m_entity == use.m_source &&
				    open_at( gate, use.m_tick ) )
					source = &gate;
			}

			if( use.m_source >= 0 && !source )
				return { };

			for( const demos::gate_t& gate : demo.m_gates ) {
				const bool pair = source && gate.m_kind == demos::gate_kind_t::portal &&
				                  gate.m_owner == source->m_owner;

				if( !open_at( gate, use.m_tick ) || gate.m_open <= made.m_tick ||
				    ( !pair && ( gate.m_kind != demos::gate_kind_t::projector || gate.m_entity != use.m_projector ) ) )
					continue;

				made.m_tick = gate.m_open;
				made.m_own  = pair && gate.m_owner == portal_owner( demo.m_robot );
			}

			return made;
		}

		// the plan's table: made before the takeoff, the run's partner saw it;
		// after it, it trusted the runner for it, unless it made it itself.
		body_verdict_t verdict_of( const made_t& made, std::int32_t takeoff, body_item_t& item ) noexcept {
			if( !made.m_known )
				return body_verdict_t::ignored;

			item.m_trusted_until = made.m_tick;

			if( made.m_tick <= takeoff )
				return body_verdict_t::required;

			return made.m_own ? body_verdict_t::ignored : body_verdict_t::trusted;
		}

		// what a door or moving part was set going by: its own press or use in the air is its own business.
		body_verdict_t state_verdict( const replay_demo_t& demo, std::int32_t takeoff, body_item_t& item ) noexcept {
			const std::int32_t made = demo.m_gate_changes[ static_cast< std::size_t >( item.m_state ) ].m_tick;
			const bool         own  = std::any_of(
                demo.m_outcomes.begin( ), demo.m_outcomes.end( ), [ & ]( const partner_outcome_t& outcome ) {
                    return ( outcome.m_kind == outcome_kind_t::press || outcome.m_kind == outcome_kind_t::use ) &&
                           outcome.m_tick > takeoff && outcome.m_tick <= made;
                } );

			return verdict_of( { true, made, own }, takeoff, item );
		}

		body_verdict_t verdict_of( const replay_demo_t& demo, body_item_t& item, std::int32_t takeoff,
		                           const demos::robot_track_t* runner ) noexcept {
			const bool of_pair = item.m_kind == body_item_kind_t::trip ||
			                     ( item.m_kind == body_item_kind_t::floor && item.m_gates[ 0 ] >= 0 );

			switch( of_pair ? body_item_kind_t::trip : item.m_kind ) {
			case body_item_kind_t::trip: {
				if( item.m_gates[ 0 ] < 0 )
					return body_verdict_t::ignored;

				const demos::gate_t& entry = demo.m_gates[ static_cast< std::size_t >( item.m_gates[ 0 ] ) ];
				const demos::gate_t& exit  = demo.m_gates[ static_cast< std::size_t >( item.m_gates[ 1 ] ) ];
				return verdict_of(
				    { true, std::max( entry.m_open, exit.m_open ), entry.m_owner == portal_owner( demo.m_robot ) },
				    takeoff, item );
			}
			case body_item_kind_t::funnel:
			case body_item_kind_t::floor: {
				if( item.m_carrier >= 0 )
					return verdict_of(
					    carrier_made( demo, demo.m_carriers[ static_cast< std::size_t >( item.m_carrier ) ] ), takeoff,
					    item );

				if( item.m_state >= 0 )
					return state_verdict( demo, takeoff, item );

				// on the runner: required when they stood there already.
				if( !item.m_on_runner || !runner )
					return body_verdict_t::ignored;

				item.m_trusted_until = item.m_tick;

				const demos::track_moment_t* before = moment_at( runner->m_moments, takeoff );
				const demos::track_moment_t* under  = moment_at( runner->m_moments, item.m_tick );

				if( !before || !under )
					return body_verdict_t::ignored;

				return apart( before->m_position, under->m_position ) <= loiter_reach ? body_verdict_t::required
				                                                                      : body_verdict_t::trusted;
			}
			case body_item_kind_t::gate:
				return state_verdict( demo, takeoff, item );
			}

			return body_verdict_t::ignored;
		}

		// what set the moving part going that carried an entity to where it is at
		// a tick: its last change to moving, in m_gate_changes; -1 for none.
		std::int32_t moved_by( const replay_demo_t& demo, const demos::robot_track_t& partner, std::int32_t entity,
		                       std::int32_t tick ) noexcept {
			std::int32_t last{ none };

			for( std::size_t index = 0;
			     index < demo.m_gate_changes.size( ) && demo.m_gate_changes[ index ].m_tick <= tick; ++index ) {
				const demos::gate_change_t& change = demo.m_gate_changes[ index ];

				if( change.m_kind == demos::gate_kind_t::mover && change.m_value != 0 &&
				    demos::hangs_on( partner, entity, change.m_entity ) )
					last = static_cast< std::int32_t >( index );
			}

			return last;
		}

		// the partner's middle was within a gate's on one of the axes its step passes it on.
		bool inside( const replay_demo_t& demo, std::int32_t tick, const demos::gate_t& gate, bool across_x,
		             bool across_y ) noexcept {
			path_t path{ };
			return path_at( demo.m_moments, tick, path ) &&
			       ( ( across_x && std::fabs( path.m_position.m_x - gate.m_position.m_x ) <= hull_half ) ||
			         ( across_y && std::fabs( path.m_position.m_y - gate.m_position.m_y ) <= hull_half ) );
		}

		// the state a door or moving part was in at the item's tick: the change
		// that began it and the tick of the next other one. a door's animation
		// says more than its rate, which only counts until it has one. a door
		// already around the partner as it changed (open idle after opening)
		// let it in before: across is the axes the step passes its middle on.
		void find_state( const replay_demo_t& demo, const demos::gate_t& gate, bool across_x, bool across_y,
		                 body_item_t& item ) {
			const std::vector< demos::gate_change_t >& changes = demo.m_gate_changes;
			std::vector< std::int32_t >                states;
			bool                                       animated{ };

			for( std::size_t index = 0; index < changes.size( ); ++index ) {
				const demos::gate_change_t& change = changes[ index ];

				if( change.m_kind != gate.m_kind || !names_part( gate, change.m_name ) ||
				    ( animated && change.m_prop == demos::gate_prop_t::playback_rate ) )
					continue;

				if( item.m_state >= 0 ) {
					const demos::gate_change_t& state = changes[ static_cast< std::size_t >( item.m_state ) ];

					if( state.m_prop == change.m_prop && state.m_value == change.m_value )
						continue;
				}

				if( change.m_tick > item.m_tick ) {
					item.m_state_end = change.m_tick;
					break;
				}

				item.m_state = static_cast< std::int32_t >( index );
				states.push_back( item.m_state );
				animated = change.m_prop == demos::gate_prop_t::sequence;
			}

			while( states.size( ) > 1 && inside( demo, changes[ static_cast< std::size_t >( states.back( ) ) ].m_tick,
			                                     gate, across_x, across_y ) )
				states.pop_back( );

			if( !states.empty( ) )
				item.m_state = states.back( );
		}

		// the doors and moving parts the partner went past: on a step near one
		// (meets) it passes its middle, along either axis. which of its states
		// let it through only this says: a gate's m_open and m_close take turns
		// with the changes, so an airlock door first seen as it is shut counts as
		// open until it opens.
		void gate_items( const replay_demo_t& demo, std::int32_t last, std::vector< body_item_t >& out ) {
			for( std::size_t index = 0; index < demo.m_gates.size( ); ++index ) {
				const demos::gate_t& gate = demo.m_gates[ index ];
				const auto           same = [ & ]( const demos::gate_t& one ) {
                    return one.m_kind == gate.m_kind && std::strcmp( one.m_name, gate.m_name ) == 0;
				};

				// one opening of each is enough: its states are its changes'.
				if( ( gate.m_kind != demos::gate_kind_t::door && gate.m_kind != demos::gate_kind_t::mover ) ||
				    std::any_of( demo.m_gates.data( ), &gate, same ) )
					continue;

				const vector_t& middle = gate.m_position;
				path_t          from{ }, to{ };

				path_at( demo.m_moments, 0, to );

				for( std::int32_t tick = 1; tick <= last; ++tick ) {
					from = to;
					path_at( demo.m_moments, tick, to );

					const bool across_x = ( from.m_position.m_x < middle.m_x ) != ( to.m_position.m_x < middle.m_x );
					const bool across_y = ( from.m_position.m_y < middle.m_y ) != ( to.m_position.m_y < middle.m_y );

					if( ( !across_x && !across_y ) || from.m_portal ||
					    !meets( { false, { }, { }, middle }, to.m_position ) )
						continue;

					body_item_t item  = make( body_item_kind_t::gate, tick, tick );
					item.m_gates[ 0 ] = static_cast< std::int32_t >( index );
					find_state( demo, gate, across_x, across_y, item );

					if( item.m_state >= 0 )
						out.push_back( item );
				}
			}
		}

		// ---- our game (every server tick) ----------------------------------------------------

		// the body on a step of the track, against some entities: lifted over
		// steps and floors, narrower than the player for the track's own error.
		// what it starts in never holds it, nor hides the others. solid: it
		// starts in one of them.
		struct way_t {
			bool m_blocked;
			bool m_solid;
		};

		struct body_sweep_t {
			const body_world_t& m_world;
			const vector_t&     m_from;
			const vector_t&     m_to;
			vector_t            m_mins;
			vector_t            m_maxs;

			way_t against( const std::int32_t* only, std::size_t count ) const noexcept {
				sweep_t hit{ };

				if( count == 0 ||
				    !m_world.m_sweep( m_world.m_context, m_from, m_to, m_mins, m_maxs, only, count, none, hit ) )
					return { };

				return { hit.m_hit && !hit.m_start_solid, hit.m_start_solid };
			}
		};

		way_t sweep_body( const replay_demo_t& demo, std::int32_t tick, const vector_t& from, const vector_t& to,
		                  float lift, const body_entities_t& entities, const body_world_t& world ) noexcept {
			const demos::runner_state_t* state = demos::runner_at( demo.m_runner_states, tick );
			const body_sweep_t           sweep{ world,
                                      from,
                                      to,
			                                    { -body_half, -body_half, lift },
			                                    { body_half, body_half, state && state->m_ducked ? body_top_ducked : body_top } };
			way_t                        way = sweep.against( entities.m_indices, entities.m_count );

			for( std::size_t index = 0;
			     way.m_solid && !way.m_blocked && entities.m_count > 1 && index < entities.m_count; ++index )
				way.m_blocked = sweep.against( entities.m_indices + index, 1 ).m_blocked;

			return way;
		}

		// ours is as the run's was, for as long, so it is as far along. a door's
		// rate of 0 is said of a shut one too.
		bool as_in_run( const demos::gate_change_t& state, std::int32_t age, const body_world_t& world ) noexcept {
			return ( state.m_prop != demos::gate_prop_t::playback_rate || state.m_value != 0 ) &&
			       world.m_gate_open( world.m_context, state, age );
		}

		// what a step passes can be swept: it is no trip, and no portal is near,
		// whose hole the sweep doesn't know.
		bool can_sweep( const replay_demo_t& demo, std::int32_t tick, const body_world_t& world ) noexcept {
			path_t from{ };
			return path_at( demo.m_moments, tick - 1, from ) && !from.m_portal &&
			       !world.m_portal_near( world.m_context, place_beside( demo, tick - 1, world ), portal_zone ) &&
			       !world.m_portal_near( world.m_context, place_beside( demo, tick, world ), portal_zone );
		}

		// a door or moving part lets the partner by: ours is as in the run, or
		// not in its way on any step of the flight in_way asks about it. one it
		// lands on must have come.
		bool lets_by( const replay_demo_t& demo, const body_item_t& item, const body_world_t& world ) noexcept {
			const demos::gate_change_t& state = demo.m_gate_changes[ static_cast< std::size_t >( item.m_state ) ];

			if( as_in_run( state, item.m_state_age, world ) )
				return true;

			if( state.m_kind == demos::gate_kind_t::mover && item.m_landing )
				return false;

			for( std::int32_t tick = state.m_tick + std::max( item.m_state_age, 0 ); tick <= item.m_tick; ++tick ) {
				if( !can_sweep( demo, tick, world ) )
					continue;

				const way_t way = sweep_body( demo, tick, place_at( demo, tick - 1 ), place_at( demo, tick ), body_lift,
				                              world.m_gate_entities[ item.m_gates[ 0 ] ], world );

				if( way.m_blocked || ( way.m_solid && tick == item.m_tick ) )
					return false;
			}

			return true;
		}

		// the recorded pair is there: some robot's serves it, or one the partner's way
		// goes through beside its path does.
		bool pair_there( const replay_demo_t& demo, const body_item_t& item, const body_world_t& world ) noexcept {
			const demos::gate_t& entry = demo.m_gates[ static_cast< std::size_t >( item.m_gates[ 0 ] ) ];
			const demos::gate_t& exit  = demo.m_gates[ static_cast< std::size_t >( item.m_gates[ 1 ] ) ];
			vector_t             in{ }, out{ };

			return world.m_pair_serves( world.m_context, entry, exit ) ||
			       ( world.m_way_free && world.m_pair_shift &&
			         world.m_pair_shift( world.m_context, entry, exit, in, out ) );
		}
	}

	bool floor_below( const replay_demo_t& demo, std::int32_t tick, float depth, bool with_world,
	                  const body_world_t& world ) noexcept {
		// a hull as wide as the player and the track's error: its last unit on an
		// edge holds it. starting in something says nothing, that may be a door
		// beside it or the column of the button it stands on: then a narrower one.
		// a floor that takes it up is still under the place it leaves: it
		// moves in the same tick (Propulsion Retrieval's plates, 12 a tick).
		const vector_t feet = place_beside( demo, tick, world );
		path_t         before{ };
		const bool     rises = path_at( demo.m_moments, tick - 1, before ) && !before.m_portal &&
		                   before.m_position.m_z < feet.m_z;
		const vector_t from = raised( feet, floor_over ),
		               to{ feet.m_x, feet.m_y, ( rises ? before.m_position.m_z : feet.m_z ) - depth };

		for( const float half : { hull_half + ( hull_half - body_half ), hull_half, body_half } ) {
			sweep_t hit{ };

			if( !world.m_sweep( world.m_context, from, to, { -half, -half, 0.0f }, { half, half, 1.0f }, nullptr,
			                    with_world ? 0 : 1, portal_owner( demo.m_robot ), hit ) )
				return true;

			if( !hit.m_start_solid )
				return hit.m_hit;
		}

		return true;
	}

	body_reason_t missing( const replay_demo_t& demo, const body_item_t& item, std::int32_t tick,
	                       const body_world_t& world ) noexcept {
		bool          there{ true };
		body_reason_t reason{ body_reason_t::none };

		switch( item.m_kind ) {
		case body_item_kind_t::trip:
			reason = body_reason_t::portals;
			there  = item.m_gates[ 0 ] < 0 || pair_there( demo, item, world );
			break;

		case body_item_kind_t::funnel:
			reason = body_reason_t::funnel;
			there  = item.m_carrier < 0 ||
			        world.m_carrier_serves( world.m_context,
			                                demo.m_carriers[ static_cast< std::size_t >( item.m_carrier ) ] );
			break;

		case body_item_kind_t::floor: {
			// what isn't the world: with it, a hull as wide as the player would
			// start in the wall it stands at.
			const demos::carrier_use_t* bridge =
			    item.m_carrier < 0 ? nullptr : &demo.m_carriers[ static_cast< std::size_t >( item.m_carrier ) ];
			reason = body_reason_t::floor;
			// a bridge out of a portal lies as far off the run's as that portal, which is near enough.
			there = floor_below( demo, tick, bridge ? floor_under : floor_over, false, world ) ||
			        ( bridge && bridge->m_source >= 0 && world.m_carrier_serves( world.m_context, *bridge ) ) ||
			        ( item.m_gates[ 0 ] >= 0 && pair_there( demo, item, world ) );
			break;
		}
		case body_item_kind_t::gate:
			reason = body_reason_t::door;
			there  = lets_by( demo, item, world );
			break;
		}

		return there ? body_reason_t::none : reason;
	}

	bool step_free( const replay_demo_t& demo, std::int32_t tick, const vector_t& from, const vector_t& to,
	                const body_world_t& world, std::int32_t* met ) noexcept {
		if( !can_sweep( demo, tick, world ) )
			return true;

		const demos::runner_state_t* state = demos::runner_at( demo.m_runner_states, tick );
		sweep_t                      hit{ };

		if( !world.m_sweep( world.m_context, from, to, { -body_half, -body_half, body_lift },
		                    { body_half, body_half, state && state->m_ducked ? body_top_ducked : body_top }, nullptr, 0,
		                    portal_owner( demo.m_robot ), hit ) )
			return true;

		if( met )
			*met = hit.m_entity;

		return ( !hit.m_hit && !hit.m_start_solid ) || hit.m_entity == world.m_runner_entity ||
		       ( hit.m_entity >= 0 && hit.m_entity == world.m_held_entity );
	}

	namespace {
		// the run's robots touched there, in the air: going on through the
		// runner is what the recording did.
		bool touched( const replay_demo_t& demo, std::int32_t tick ) noexcept {
			const demos::track_moment_t* one = moment_at( demo.m_runner_moments, tick );

			if( !one || ( demo.m_on_ground[ static_cast< std::size_t >( tick ) ] && !rests_at( demo, tick ) ) )
				return false;

			const demos::track_moment_t* two =
			    one + 1 < demo.m_runner_moments.data( ) + demo.m_runner_moments.size( ) ? one + 1 : one;
			const float    part = two->m_tick > one->m_tick && two->m_tick - one->m_tick <= max_step
			                          ? static_cast< float >( tick - one->m_tick ) /
                                         static_cast< float >( two->m_tick - one->m_tick )
			                          : 0.0f;
			const vector_t at   = place_at( demo, tick );
			const auto     near = [ & ]( float from, float to, float place, float size ) {
                return std::fabs( from + ( to - from ) * part - place ) <= size + robots_touch;
			};

			return near( one->m_position.m_x, two->m_position.m_x, at.m_x, 2.0f * hull_half ) &&
			       near( one->m_position.m_y, two->m_position.m_y, at.m_y, 2.0f * hull_half ) &&
			       near( one->m_position.m_z, two->m_position.m_z, at.m_z, hull_height );
		}

		// the runner is in the way of a step of the track. asked near a portal
		// too: only what the portal is on can't be swept there. they have no step
		// to climb, so down to its feet, unless the run's partner stood on them.
		// out of a portal it is there at once; else an overlap ends by the
		// partner going on. they move on in the same tick: one flying ahead as
		// fast is in nobody's way. one who comes at it is, only where its own step
		// goes into them.
		bool runner_blocks( const replay_demo_t& demo, std::int32_t tick, const body_world_t& world ) noexcept {
			if( !world.m_players_collide || touched( demo, tick ) )
				return false;

			bool trips{ }, on_runner{ };

			for( const body_item_t& item : demo.m_items ) {
				if( item.m_tick > tick )
					break;

				trips |= item.m_until >= tick && item.m_kind == body_item_kind_t::trip;
				on_runner |= item.m_until >= tick && item.m_on_runner;
			}

			const auto hits = [ & ]( const vector_t& to ) {
				const way_t way = sweep_body( demo, tick, trips ? to : place_beside( demo, tick - 1, world ), to,
				                              on_runner ? body_lift : 0.0f, { &world.m_runner_entity, 1 }, world );
				return way.m_blocked || ( trips && way.m_solid );
			};
			const vector_t to = place_beside( demo, tick, world ), moves = world.m_runner.m_velocity;

			return hits( to ) && hits( { to.m_x - moves.m_x / ticks_per_second, to.m_y - moves.m_y / ticks_per_second,
			                             to.m_z - moves.m_z / ticks_per_second } );
		}

		// a light bridge is in the way of the body from one place to another, or
		// a door or moving part while the recording had it as the partner went
		// past it (before that it may push against it). a door as far along as
		// the run's is no more in its way than that one was.
		body_reason_t in_way( const replay_demo_t& demo, std::int32_t tick, const vector_t& from, const vector_t& to,
		                      const body_world_t& world ) noexcept {
			if( sweep_body( demo, tick, from, to, body_lift, world.m_bridges, world ).m_blocked )
				return body_reason_t::bridge;

			for( const body_item_t& item : demo.m_items ) {
				if( item.m_kind != body_item_kind_t::gate )
					continue;

				const demos::gate_change_t& state = demo.m_gate_changes[ static_cast< std::size_t >( item.m_state ) ];

				if( state.m_tick <= tick && ( item.m_state_end < 0 || item.m_state_end > tick ) &&
				    !( state.m_kind == demos::gate_kind_t::door && as_in_run( state, tick - state.m_tick, world ) ) &&
				    sweep_body( demo, tick, from, to, body_lift, world.m_gate_entities[ item.m_gates[ 0 ] ], world )
				        .m_blocked )
					return body_reason_t::door;
			}

			return body_reason_t::none;
		}
	}

	const char* body_reason_name( body_reason_t reason ) noexcept {
		switch( reason ) {
		case body_reason_t::none:
			break;
		case body_reason_t::portals:
			return "portals";
		case body_reason_t::runner:
			return "runner";
		case body_reason_t::door:
			return "door";
		case body_reason_t::bridge:
			return "bridge";
		case body_reason_t::floor:
			return "floor";
		case body_reason_t::funnel:
			return "funnel";
		case body_reason_t::ready:
			return "ready";
		case body_reason_t::keep:
			return "keep";
		case body_reason_t::sync:
			return "sync";
		case body_reason_t::aside:
			return "aside";
		}

		return "none";
	}

	bool names_part( const demos::gate_t& gate, const char* name ) noexcept {
		const std::size_t length = std::strlen( gate.m_name );
		return std::strncmp( name, gate.m_name, length ) == 0 &&
		       ( !name[ length ] ||
		         ( gate.m_kind == demos::gate_kind_t::door && std::strrchr( name, '-' ) == name + length ) );
	}

	bool was_near( const std::vector< demos::track_moment_t >& moments, std::int32_t from, std::int32_t to,
	               const vector_t& place, float reach ) noexcept {
		const demos::track_moment_t* one = moment_at( moments, from );

		if( !one )
			return false;

		const demos::track_moment_t* end = moments.data( ) + moments.size( );

		for( ; one != end && one->m_tick <= to; ++one ) {
			if( apart( one->m_position, place ) <= reach )
				return true;
		}

		return false;
	}

	// the runner's moments are a tick later than the partner's own of the same
	// packet (in all 96 record demos): with the partner on a tick of its track, the
	// run's runner was where theirs has them on the next.
	constexpr std::int32_t runner_lag{ 1 };

	bool runner_place( const std::vector< demos::track_moment_t >& moments, std::int32_t tick,
	                   vector_t& place ) noexcept {
		tick += runner_lag;

		const demos::track_moment_t* from = moment_at( moments, tick );

		if( !from )
			return false;

		place = from->m_position;

		const demos::track_moment_t* to = from + 1;

		if( to == moments.data( ) + moments.size( ) || to->m_tick - from->m_tick > max_moment_gap )
			return true;

		const float part = static_cast< float >( tick - from->m_tick ) /
		                   static_cast< float >( to->m_tick - from->m_tick );
		const auto between = [ &place ]( const vector_t& start, const vector_t& end, float share ) {
			place = { start.m_x + ( end.m_x - start.m_x ) * share, start.m_y + ( end.m_y - start.m_y ) * share,
			          start.m_z + ( end.m_z - start.m_z ) * share };
		};

		if( !tripped( *from, *to ) )
			between( from->m_position, to->m_position, part );
		else if( to->m_trip ) {
			// into the one portal and on from the other.
			const float before = apart( from->m_position, to->m_entry );
			const float after  = apart( to->m_exit, to->m_position );
			const float way    = part * ( before + after );

			if( way < before )
				between( from->m_position, to->m_entry, way / before );
			else if( after > 0.0f )
				between( to->m_exit, to->m_position, ( way - before ) / after );
		}

		return true;
	}

	std::int32_t known_at( const std::vector< demos::track_moment_t >& moments, std::int32_t tick ) noexcept {
		const demos::track_moment_t* one = moment_at( moments, tick + runner_lag );
		return one ? one->m_tick - runner_lag : tick;
	}

	float away_at( const std::vector< demos::track_moment_t >& moments, std::int32_t tick,
	               const vector_t& place ) noexcept {
		vector_t there{ };
		return runner_place( moments, tick, there ) ? apart( there, place ) : std::numeric_limits< float >::max( );
	}

	std::int32_t along( const std::vector< demos::track_moment_t >& moments, std::int32_t first, std::int32_t last,
	                    const vector_t& place ) noexcept {
		std::int32_t found{ none };
		float        nearest{ ready_reach };

		for( std::int32_t tick = first; tick <= last; ++tick ) {
			const float away = away_at( moments, tick, place );

			if( away <= nearest ) {
				nearest = away;
				found   = tick;
			} else if( away > ready_reach && found >= 0 )
				break;
		}

		return found;
	}

	namespace {
		// how near they came to a place, from the tick first up to end.
		float nearest( const std::vector< demos::track_moment_t >& moments, std::int32_t first, std::int32_t end,
		               const vector_t& place ) noexcept {
			float away = std::numeric_limits< float >::max( );

			for( std::int32_t tick = first; tick < end; ++tick )
				away = std::min( away, away_at( moments, tick, place ) );

			return away;
		}
	}

	bool got_to( const std::vector< demos::track_moment_t >& moments, std::int32_t from, std::int32_t last,
	             const vector_t& place, float spare ) noexcept {
		return nearest( moments, from, last + 1, place ) <=
		       nearest( moments, from - static_cast< std::int32_t >( ticks_per_second ), from, place ) + spare;
	}

	bool in_time( const std::vector< demos::track_moment_t >& moments, std::int32_t tick, std::int32_t last,
	              std::int32_t slack, const player_state_t& runner ) noexcept {
		const vector_t& place = runner.m_position;

		if( !runner.m_known )
			return false;

		slack = std::max( slack, 1 );

		std::int32_t first{ tick };

		while( tick - first < slack && first > 0 && away_at( moments, first, place ) <= ready_reach )
			--first;

		const std::int32_t at = along( moments, first, last, place );

		if( at < 0 || tick - at >= slack )
			return false;

		const auto stood = [ & ]( std::int32_t when ) {
			vector_t before{ };
			return !runner_place( moments, when - 1, before ) ||
			       away_at( moments, when, before ) * ticks_per_second < standing_speed;
		};

		// where the run's waited, one who waits a little short of it is in place.
		if( !got_to( moments, first, last, place, stood( at ) ? loiter_reach : 0.0f ) )
			return false;

		// one who stands behind there, where the run's was moving, isn't on their way.
		return at >= tick || !runner.m_grounded || apart( runner.m_velocity, { } ) >= standing_speed || stood( tick );
	}

	void on_ground_ticks( const std::vector< demos::demo_moment_t >& moments, const demos::robot_track_t& track,
	                      std::vector< bool >& out ) {
		out.clear( );

		if( moments.empty( ) || moments.back( ).m_tick < 0 )
			return;

		out.resize( static_cast< std::size_t >( moments.back( ).m_tick ) + 1 );

		for( std::int32_t tick = std::max( moments.front( ).m_tick, 0 ); tick <= moments.back( ).m_tick; ++tick )
			out[ static_cast< std::size_t >( tick ) ] = stood_on( track, tick ) != -1;
	}

	void flights_from( const std::vector< bool >& on_ground, std::vector< flight_t >& out ) {
		out.clear( );

		for( std::size_t tick = 1; tick < on_ground.size( ); ++tick ) {
			if( on_ground[ tick - 1 ] && !on_ground[ tick ] )
				out.push_back( { static_cast< std::int32_t >( tick ) - 1, none, 0, 0 } );
			else if( !on_ground[ tick - 1 ] && on_ground[ tick ] && !out.empty( ) )
				out.back( ).m_landing = static_cast< std::int32_t >( tick );
		}
	}

	bool rests_at( const replay_demo_t& demo, std::int32_t tick ) noexcept {
		return tick >= 0 && static_cast< std::size_t >( tick ) < demo.m_rests.size( ) &&
		       demo.m_rests[ static_cast< std::size_t >( tick ) ];
	}

	namespace {
		// a funnel that ends at a wall holds it still there: it can wait as on the
		// ground, but not halfway into a crouch, which would go on without it.
		void find_rests( replay_demo_t& demo, const demos::robot_track_t& partner, std::int32_t last ) {
			const auto settled = [ & ]( std::int32_t tick ) {
				const demos::demo_usercmd_t* command = demos::usercmd_at( demo.m_commands, tick );
				const demos::track_moment_t* moment  = moment_at( partner.m_moments, tick );
				return command && moment && ( ( command->m_command.m_buttons & button_duck ) != 0 ) == moment->m_ducked;
			};
			demo.m_rests.assign( demo.m_on_ground.size( ), false );

			for( std::int32_t tick = max_step; tick <= last; ++tick ) {
				if( !demo.m_on_ground[ static_cast< std::size_t >( tick ) ] && settled( tick ) &&
				    demos::funnel_at( partner, tick + 1 ) >= 0 &&
				    apart( place_at( demo, tick - max_step ), place_at( demo, tick ) ) * ticks_per_second <
				        standing_speed * static_cast< float >( max_step ) )
					demo.m_rests[ static_cast< std::size_t >( tick ) ] =
					    demo.m_on_ground[ static_cast< std::size_t >( tick ) ] = true;
			}
		}

		// each of its own portals a trip goes through is needed by then: that
		// portal's last shot before the trip.
		void needed_shots( replay_demo_t& demo, const body_item_t& trip ) {
			for( const std::int32_t index : trip.m_gates ) {
				if( index < 0 ||
				    demo.m_gates[ static_cast< std::size_t >( index ) ].m_owner != portal_owner( demo.m_robot ) )
					continue;

				partner_outcome_t* placed = nullptr;

				for( partner_outcome_t& outcome : demo.m_outcomes ) {
					if( outcome.m_kind == outcome_kind_t::portal &&
					    outcome.m_portal == demo.m_gates[ static_cast< std::size_t >( index ) ].m_portal &&
					    outcome.m_tick < trip.m_tick )
						placed = &outcome;
				}

				if( placed && placed->m_needed < 0 )
					placed->m_needed = trip.m_tick;
			}
		}

		// the floors: one item for each stretch on the same one. without the
		// host's demo a guest's ground is as old as its last packet, so its last
		// ticks may already be on the next.
		void floor_items( const replay_demo_t& demo, const demos::robot_track_t& partner, std::int32_t last,
		                  std::vector< body_item_t >& items ) {
			std::size_t  floor{ };
			std::int32_t under{ };
			std::int32_t through{ none };

			for( std::int32_t tick = 0; tick <= last; ++tick ) {
				const std::int32_t ground =
				    demo.m_on_ground[ static_cast< std::size_t >( tick ) ] ? stood_on( partner, tick ) : 0;
				std::int32_t pair[ 2 ]{ none, none };

				if( ground > 0 )
					pair_at( demo, tick, pair );

				if( ground > 0 && ( ground != under || pair[ 0 ] != through ) ) {
					floor = items.size( );
					items.push_back( make( body_item_kind_t::floor, tick, tick ) );
					std::copy( std::begin( pair ), std::end( pair ), std::begin( items.back( ).m_gates ) );
					items.back( ).m_on_runner = ground == other_player( demo );
					items.back( ).m_state     = moved_by( demo, partner, ground, tick );
				}

				if( ground > 0 ) {
					items[ floor ].m_until = std::max( items[ floor ].m_tick, tick - max_step );

					// a guest's packets have it on the bridge some ticks after it landed there.
					if( items[ floor ].m_carrier < 0 )
						items[ floor ].m_carrier = carrier_at( demo, demos::carrier_kind_t::bridge, tick + 1 );
				}

				under   = ground;
				through = pair[ 0 ];
			}
		}

		void funnel_items( const replay_demo_t& demo, std::int32_t last, std::vector< body_item_t >& items ) {
			for( std::size_t index = 0; index < demo.m_carriers.size( ); ++index ) {
				const demos::carrier_use_t& use = demo.m_carriers[ index ];

				if( use.m_player != portal_owner( demo.m_robot ) || use.m_kind != demos::carrier_kind_t::funnel )
					continue;

				items.push_back(
				    make( body_item_kind_t::funnel, use.m_tick, use.m_until < 0 ? last : use.m_until - 1 ) );

				if( carrier_made( demo, use ).m_known )
					items.back( ).m_carrier = static_cast< std::int32_t >( index );
				else
					console_detail( "[p2sr] recorded partner: its funnel at run tick %d isn't checked: the recording "
					                "hasn't its portal\n",
					                use.m_tick );
			}
		}

		// the index of the first item on a tick or later.
		std::size_t first_item( const std::vector< body_item_t >& items, std::int32_t tick ) noexcept {
			return static_cast< std::size_t >(
			    std::find_if( items.begin( ), items.end( ),
			                  [ & ]( const body_item_t& item ) { return item.m_tick >= tick; } ) -
			    items.begin( ) );
		}

		// what a jump needs is judged from its takeoff, where the runner may still have it to make.
		void judge_flight( replay_demo_t& demo, flight_t& flight, const demos::robot_track_t& partner,
		                   const demos::robot_track_t* runner, std::int32_t last ) {
			std::vector< body_item_t >&  items = demo.m_items;
			const demos::track_moment_t* there = runner ? moment_at( runner->m_moments, flight.m_takeoff ) : nullptr;

			flight.m_first_item = first_item( items, flight.m_takeoff + 1 );
			flight.m_item_count = first_item( items, ( flight.m_landing < 0 ? last : flight.m_landing ) + 1 ) -
			                      flight.m_first_item;

			for( std::size_t index = flight.m_first_item; index < flight.m_first_item + flight.m_item_count; ++index ) {
				body_item_t& item = items[ index ];
				item.m_verdict    = verdict_of( demo, item, flight.m_takeoff, runner );

				if( item.m_state >= 0 )
					item.m_state_age = flight.m_takeoff + 1 -
					                   demo.m_gate_changes[ static_cast< std::size_t >( item.m_state ) ].m_tick;

				if( item.m_kind == body_item_kind_t::gate && flight.m_landing >= 0 )
					item.m_landing = stood_on( partner, flight.m_landing ) ==
					                 demo.m_gate_changes[ static_cast< std::size_t >( item.m_state ) ].m_entity;

				if( item.m_verdict != body_verdict_t::trusted || there )
					continue;

				item.m_verdict = body_verdict_t::ignored;
				console_detail( "[p2sr] recorded partner: what it needs at run tick %d isn't checked: the recording "
				                "hasn't the runner at %d\n",
				                item.m_tick, flight.m_takeoff );
			}
		}
	}

	void build_body( replay_demo_t& demo, const demos::robot_track_t& partner, const demos::robot_track_t* runner ) {
		std::vector< body_item_t >& items = demo.m_items;
		items.clear( );
		demo.m_runner_moments.clear( );

		if( runner )
			demo.m_runner_moments = runner->m_moments;

		on_ground_ticks( demo.m_moments, partner, demo.m_on_ground );

		const std::int32_t last = static_cast< std::int32_t >( demo.m_on_ground.size( ) ) - 1;
		find_rests( demo, partner, last );
		flights_from( demo.m_on_ground, demo.m_flights );

		trip_items( demo, items );

		for( const body_item_t& trip : items )
			needed_shots( demo, trip );

		gate_items( demo, last, items );
		floor_items( demo, partner, last, items );
		funnel_items( demo, last, items );
		std::stable_sort( items.begin( ), items.end( ), []( const body_item_t& left, const body_item_t& right ) {
			return left.m_tick < right.m_tick;
		} );

		for( std::size_t index = 0; index < items.size( ); ++index ) {
			if( items[ index ].m_kind == body_item_kind_t::trip )
				clear_ticks( demo, index, items[ index ] );
		}

		demo.m_acts.clear( );

		for( std::size_t index = 0; index < demo.m_commands.size( ); ++index ) {
			if( fires( demo.m_commands[ index ].m_command,
			           index > 0 ? &demo.m_commands[ index - 1 ].m_command : nullptr ) )
				demo.m_acts.push_back( demo.m_commands[ index ].m_tick - 1 );
		}

		// outside a flight, trusted is what the runner made only as it got there.
		for( body_item_t& item : items )
			item.m_verdict = verdict_of( demo, item, item.m_tick - 1, runner );

		for( flight_t& flight : demo.m_flights )
			judge_flight( demo, flight, partner, runner, last );
	}

	namespace {
		// the need of a jump that goes through a portal the runner had moved by a tick
		// in it; null for none. what they made with the moved one can't be there before.
		const body_item_t* moved_by( const replay_demo_t& demo, const flight_t& flight, std::int32_t done ) noexcept {
			for( std::size_t index = flight.m_first_item; index < flight.m_first_item + flight.m_item_count; ++index ) {
				const body_item_t& item = demo.m_items[ index ];

				for( const std::int32_t gate : item.m_gates ) {
					if( gate < 0 || item.m_verdict == body_verdict_t::ignored ||
					    demo.m_gates[ static_cast< std::size_t >( gate ) ].m_kind != demos::gate_kind_t::portal )
						continue;

					const std::int32_t close = demo.m_gates[ static_cast< std::size_t >( gate ) ].m_close;

					if( close > flight.m_takeoff && close <= done )
						return &item;
				}
			}

			return nullptr;
		}

		// a light bridge is across the jump's way that the run's runner had ended by
		// then (their next shot, their death), and ours won't have.
		bool bridge_stays( const replay_demo_t& demo, const flight_t& flight, const body_world_t& world ) noexcept {
			const std::int32_t last = flight.m_landing < 0 ? static_cast< std::int32_t >( demo.m_on_ground.size( ) ) - 1
			                                               : flight.m_landing;

			for( const demos::bridge_box_t& bridge : demo.m_bridges ) {
				const bool own = std::any_of( demo.m_gates.begin( ), demo.m_gates.end( ),
				                              [ & ]( const demos::gate_t& gate ) {
					                              return gate.m_owner == portal_owner( demo.m_robot ) &&
					                                     std::abs( gate.m_close - bridge.m_until ) <= outcome_late;
				                              } );

				for( std::int32_t tick = std::max( flight.m_takeoff + 1, bridge.m_until );
				     bridge.m_until >= 0 && !own && tick <= last; ++tick ) {
					const vector_t from = place_at( demo, tick - 1 ), to = place_at( demo, tick );

					if( !meets( { true, bridge.m_mins, bridge.m_maxs, {} }, to ) || !can_sweep( demo, tick, world ) ||
					    !sweep_body( demo, tick, from, to, body_lift, world.m_bridges, world ).m_blocked )
						continue;

					if( bridge.m_until <= flight.m_takeoff ||
					    !in_time( demo.m_runner_moments, flight.m_takeoff - world.m_behind, bridge.m_until,
					              tick - bridge.m_until, world.m_runner ) )
						return true;

					break;
				}
			}

			return false;
		}
	}

	body_reason_t step_blocked( const replay_demo_t& demo, std::int32_t tick, const body_world_t& world ) noexcept {
		const vector_t from = place_beside( demo, tick - 1, world ), to = place_beside( demo, tick, world );

		for( const body_item_t& item : demo.m_items ) {
			if( item.m_tick > tick )
				break;

			// a gate is only looked at before a jump: here its entities are in the way or not.
			if( item.m_until < tick || item.m_kind == body_item_kind_t::gate )
				continue;

			// a moving floor it lands on may come a few ticks later than the
			// run's (Funnel Maze's ramp). a bridge has to be there.
			const bool lands = item.m_kind == body_item_kind_t::floor && item.m_carrier < 0 &&
			                   tick < item.m_tick + max_step && item.m_tick > 0 &&
			                   !demo.m_on_ground[ static_cast< std::size_t >( item.m_tick ) - 1 ];
			const body_reason_t reason = lands ? body_reason_t::none : missing( demo, item, tick, world );

			if( reason == body_reason_t::none )
				continue;

			// the runner had yet to make it: it is trusted for it as at the jump.
			if( !world.m_trusts || item.m_kind == body_item_kind_t::trip || item.m_verdict != body_verdict_t::trusted ||
			    item.m_trusted_until <= tick - world.m_behind ||
			    !in_time( demo.m_runner_moments, tick - 1 - world.m_behind, item.m_trusted_until, 1, world.m_runner ) )
				return reason;
		}

		if( runner_blocks( demo, tick, world ) )
			return body_reason_t::runner;

		return can_sweep( demo, tick, world ) ? in_way( demo, tick, from, to, world ) : body_reason_t::none;
	}

	body_reason_t flight_blocked( const replay_demo_t& demo, const flight_t& flight,
	                              const body_world_t& world ) noexcept {
		for( std::size_t index = flight.m_first_item; index < flight.m_first_item + flight.m_item_count; ++index ) {
			const body_item_t& item = demo.m_items[ index ];

			if( item.m_verdict == body_verdict_t::ignored )
				continue;

			const body_reason_t reason = missing( demo, item, item.m_tick, world );

			// a moving part on its way since as long as the run's will be there.
			// shortcut: ours is "moving" once away from where it started, so a part's second move isn't checked;
			// compare its places if a run falls there.
			if( reason == body_reason_t::none ||
			    ( item.m_kind == body_item_kind_t::floor && item.m_state >= 0 &&
			      as_in_run( demo.m_gate_changes[ static_cast< std::size_t >( item.m_state ) ], item.m_state_age,
			                 world ) ) )
				continue;

			if( item.m_verdict == body_verdict_t::required )
				return reason;

			// they made the one before it for this jump: they are at it, from wherever.
			const body_item_t* before = moved_by( demo, flight, item.m_trusted_until );

			if( before && before->m_verdict == body_verdict_t::trusted &&
			    missing( demo, *before, before->m_tick, world ) == body_reason_t::none )
				continue;

			if( !in_time( demo.m_runner_moments, flight.m_takeoff - world.m_behind, item.m_trusted_until,
			              item.m_tick - item.m_trusted_until, world.m_runner ) )
				return body_reason_t::ready;
		}

		if( bridge_stays( demo, flight, world ) )
			return body_reason_t::bridge;

		// one who moves will have moved on, and one who stood there in the run
		// too was in nobody's way.
		const player_state_t& runner = world.m_runner;

		if( !world.m_players_collide || !runner.m_grounded || apart( runner.m_velocity, { } ) >= standing_speed ||
		    was_near( demo.m_runner_moments, flight.m_takeoff, flight.m_takeoff, runner.m_position, loiter_reach ) )
			return body_reason_t::none;

		const std::int32_t last = flight.m_landing < 0 ? static_cast< std::int32_t >( demo.m_on_ground.size( ) ) - 1
		                                               : flight.m_landing;

		for( std::int32_t tick = flight.m_takeoff + 1; tick <= last; ++tick ) {
			if( apart( place_at( demo, tick ), runner.m_position ) <= ready_reach &&
			    runner_blocks( demo, tick, world ) )
				return body_reason_t::runner;
		}

		return body_reason_t::none;
	}

	body_step_t next_step( const replay_demo_t& demo, std::int32_t tick, const body_world_t& world ) noexcept {
		if( tick < 0 || static_cast< std::size_t >( tick ) + 1 >= demo.m_on_ground.size( ) )
			return { body_choice_t::go, body_reason_t::none };

		const bool    grounded = demo.m_on_ground[ static_cast< std::size_t >( tick ) ];
		body_reason_t reason   = step_blocked( demo, tick + 1, world );

		if( reason == body_reason_t::none && grounded && !demo.m_on_ground[ static_cast< std::size_t >( tick ) + 1 ] ) {
			const auto flight =
			    std::lower_bound( demo.m_flights.begin( ), demo.m_flights.end( ), tick,
			                      []( const flight_t& one, std::int32_t wanted ) { return one.m_takeoff < wanted; } );

			if( flight != demo.m_flights.end( ) && flight->m_takeoff == tick )
				reason = flight_blocked( demo, *flight, world );
		}

		if( reason == body_reason_t::none )
			return { body_choice_t::go, reason };

		return { grounded ? body_choice_t::stand : body_choice_t::release, reason };
	}

	bool floor_there( const replay_demo_t& demo, std::int32_t tick, const body_world_t& world ) noexcept {
		if( tick < 0 || static_cast< std::size_t >( tick ) >= demo.m_on_ground.size( ) ||
		    !demo.m_on_ground[ static_cast< std::size_t >( tick ) ] )
			return true;

		if( rests_at( demo, tick ) )
			return std::none_of( demo.m_items.begin( ), demo.m_items.end( ),
			                     [ & ]( const body_item_t& item ) {
				                     return item.m_kind == body_item_kind_t::funnel && item.m_tick <= tick &&
				                            item.m_until >= tick &&
				                            missing( demo, item, tick, world ) != body_reason_t::none;
			                     } ) ||
			       step_blocked( demo, tick + 1, world ) == body_reason_t::none;

		return std::none_of( demo.m_items.begin( ), demo.m_items.end( ), [ & ]( const body_item_t& item ) {
			return item.m_kind == body_item_kind_t::floor && item.m_tick <= tick && item.m_until + max_step >= tick &&
			       missing( demo, item, tick, world ) != body_reason_t::none;
		} );
	}

	std::int32_t takes_up( const replay_demo_t& demo, std::int32_t tick, std::int32_t last, const vector_t& at,
	                       bool grounded, const body_world_t& world ) noexcept {
		std::int32_t best{ none };
		float        away{ jump_reach };

		last = std::min( last, static_cast< std::int32_t >( demo.m_on_ground.size( ) ) - 1 );

		for( ; tick >= 0 && tick <= last &&
		       ( !demo.m_on_ground[ static_cast< std::size_t >( tick ) ] || rests_at( demo, tick ) );
		     ++tick ) {
			const std::int32_t on = grounded ? tick + 1 : tick;

			if( grounded && ( on > last || !demo.m_on_ground[ static_cast< std::size_t >( on ) ] ) )
				continue;

			const vector_t place = place_at( demo, on );

			if( apart( at, place ) > away || ( grounded && std::fabs( at.m_z - place.m_z ) > floor_under ) )
				continue;

			best = on;
			away = apart( at, place );
		}

		// back on its path, not beside it.
		body_world_t on_path = world;
		on_path.m_aside_tick = none;

		if( best < 0 || next_step( demo, best, on_path ).m_choice != body_choice_t::go )
			return none;

		const vector_t to  = place_at( demo, best );
		const way_t    way = sweep_body( demo, best, at, to, 0.0f, { &world.m_runner_entity, 1 }, world );

		return way.m_blocked || way.m_solid || in_way( demo, best, at, to, world ) != body_reason_t::none ? none : best;
	}
}
