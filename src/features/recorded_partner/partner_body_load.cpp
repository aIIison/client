#include "partner_body.h"

#include "console.h"
#include "partner_links.h"
#include "replay.h"
#include "runner_way.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <iterator>
#include <limits>

// what the partner's path needed of the world, found once in the recording, on
// the loader thread (docs/recorded_partner.md, "The partner's body").
namespace p2sr::recorded_partner {
	namespace {
		// defined with their items below.
		void           find_rests( replay_demo_t& demo, const demos::robot_track_t& partner, std::int32_t last );
		void           needed_shots( replay_demo_t& demo, const body_item_t& trip );
		void           find_acts( replay_demo_t& demo );
		void           trip_items( const replay_demo_t& demo, std::vector< body_item_t >& out );
		void           clear_ticks( const replay_demo_t& demo, std::size_t index, body_item_t& trip ) noexcept;
		void           gate_items( const replay_demo_t& demo, std::int32_t last, std::vector< body_item_t >& out );
		void           floor_items( const replay_demo_t& demo, const demos::robot_track_t& partner, std::int32_t last,
		                            std::vector< body_item_t >& items );
		void           funnel_items( const replay_demo_t& demo, std::int32_t last, std::vector< body_item_t >& items );
		body_verdict_t item_verdict( const replay_demo_t& demo, body_item_t& item, std::int32_t takeoff,
		                             const demos::robot_track_t* runner ) noexcept;
		void           judge_flight( replay_demo_t& demo, flight_t& flight, const demos::robot_track_t& partner,
		                             const demos::robot_track_t* runner, std::int32_t last );
	}

	void build_body( replay_demo_t& demo, const demos::robot_track_t& partner, const demos::robot_track_t* runner ) {
		std::vector< body_item_t >& items = demo.m_items;
		items.clear( );
		demo.m_runner_moments.clear( );

		if( runner )
			demo.m_runner_moments = runner->m_moments;

		// when is it on the ground, and when does it fly?
		on_ground_ticks( demo.m_moments, partner, demo.m_on_ground );

		const std::int32_t last = last_tick( demo );
		find_rests( demo, partner, last );
		flights_from( demo.m_on_ground, demo.m_flights );

		// what does it go through, past, on and in?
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

		find_acts( demo );

		// outside a flight, trusted is what the runner made only as it got there.
		for( body_item_t& item : items )
			item.m_verdict = item_verdict( demo, item, item.m_tick - 1, runner );

		for( flight_t& flight : demo.m_flights )
			judge_flight( demo, flight, partner, runner, last );
	}

	// -- on the ground, and off it --

	namespace {
		// what a robot stood on at a tick: the packet after it shows it.
		std::int32_t stood_on( const demos::robot_track_t& track, std::int32_t tick ) noexcept {
			return demos::ground_at( track, tick + 1 );
		}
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
			const bool before = on_ground[ tick - 1 ];
			const bool now    = on_ground[ tick ];

			// it takes off, or lands.
			if( before && !now ) {
				flight_t flight{ };
				flight.m_takeoff = static_cast< std::int32_t >( tick ) - 1;
				flight.m_landing = none;
				out.push_back( flight );
			}
			else if( !before && now && !out.empty( ) )
				out.back( ).m_landing = static_cast< std::int32_t >( tick );
		}
	}

	bool names_part( const demos::gate_t& gate, const char* name ) noexcept {
		const std::size_t length = std::strlen( gate.m_name );

		if( std::strncmp( name, gate.m_name, length ) != 0 )
			return false;

		// all of the name, or a door's up to its last '-'.
		return !name[ length ] ||
		       ( gate.m_kind == demos::gate_kind_t::door && std::strrchr( name, '-' ) == name + length );
	}

	std::int32_t part_of( const replay_demo_t& demo, const body_item_t& item ) noexcept {
		if( item.m_kind == body_item_kind_t::gate )
			return item.m_gates[ 0 ];

		if( item.m_state < 0 )
			return none;

		// a floor's own gates are the portals it is seen through.
		const demos::gate_change_t& state = state_of( demo, item );

		for( std::size_t index = 0; index < demo.m_gates.size( ); ++index ) {
			if( demo.m_gates[ index ].m_kind == state.m_kind && names_part( demo.m_gates[ index ], state.m_name ) )
				return static_cast< std::int32_t >( index );
		}

		return none;
	}

	namespace {
		// a crouch is over within this many ticks.
		constexpr std::int32_t crouch_most{ 30 };

		bool wants_crouch( const replay_demo_t& demo, std::int32_t tick ) noexcept {
			const demos::demo_usercmd_t* command = demos::usercmd_at( demo.m_commands, tick );

			return command && ( command->m_command.m_buttons & sdk::IN_DUCK ) != 0;
		}

		// it isn't halfway into a crouch or out of one: its command and the packet say the same about it, or its key has
		// been like that for long. in a portal's hole the packets never show the crouch.
		bool settled( const replay_demo_t& demo, const demos::robot_track_t& partner, std::int32_t tick ) noexcept {
			const demos::track_moment_t* moment = moment_at( partner.m_moments, tick );
			const bool                   wants  = wants_crouch( demo, tick );

			if( !moment || moment->m_ducked == wants )
				return moment != nullptr;

			for( std::int32_t before = tick - crouch_most; before < tick; ++before ) {
				if( wants_crouch( demo, before ) != wants )
					return false;
			}

			return true;
		}

		// still in a funnel, which ends at a wall.
		bool still_in_funnel( const replay_demo_t& demo, const demos::robot_track_t& partner, std::int32_t tick ) noexcept {
			const float moved = apart( place_at( demo, tick - max_step ), place_at( demo, tick ) );

			return demos::funnel_at( partner, tick + 1 ) >= 0 &&
			       moved * ticks_per_second < standing_speed * static_cast< float >( max_step );
		}

		// still in a portal's hole, in which nothing is under it.
		bool still_in_hole( const replay_demo_t& demo, const demos::robot_track_t& partner, std::int32_t tick ) noexcept {
			const vector_t place = place_at( demo, tick );

			// the packet after a tick shows where it was on it.
			return was_still( partner.m_moments, tick + 1 ) &&
			       ( portal_near( demo.m_gates, 1, tick, place ) || portal_near( demo.m_gates, 2, tick, place ) );
		}

		// off the ground either can hold it still: it can wait there as on the ground, but not halfway into a crouch, which
		// would go on without it.
		void find_rests( replay_demo_t& demo, const demos::robot_track_t& partner, std::int32_t last ) {
			demo.m_rests.assign( demo.m_on_ground.size( ), false );
			std::int32_t stood = 0;

			for( std::int32_t tick = max_step; tick <= last; ++tick ) {
				if( on_ground_at( demo, tick ) ) {
					stood = tick;
					continue;
				}

				// just off the ground it hasn't moved yet either.
				const bool in_hole = tick - stood > still_ticks && still_in_hole( demo, partner, tick );

				if( !settled( demo, partner, tick ) || ( !in_hole && !still_in_funnel( demo, partner, tick ) ) )
					continue;

				demo.m_rests[ static_cast< std::size_t >( tick ) ]     = true;
				demo.m_on_ground[ static_cast< std::size_t >( tick ) ] = true;
			}
		}

		// the ticks before its shots and uses.
		void find_acts( replay_demo_t& demo ) {
			demo.m_acts.clear( );

			for( std::size_t index = 0; index < demo.m_commands.size( ); ++index ) {
				const demos::usercmd_t* before = index > 0 ? &demo.m_commands[ index - 1 ].m_command : nullptr;

				if( fires( demo.m_commands[ index ].m_command, before ) )
					demo.m_acts.push_back( demo.m_commands[ index ].m_tick - 1 );
			}
		}

		body_item_t make_item( body_item_kind_t kind, std::int32_t first, std::int32_t last ) noexcept {
			body_item_t item{ };
			item.m_kind  = kind;
			item.m_tick  = first;
			item.m_until = last;

			return item;
		}

		std::int32_t index_of( const replay_demo_t& demo, const demos::gate_t& gate ) noexcept {
			return static_cast< std::int32_t >( &gate - demo.m_gates.data( ) );
		}

		// -- the trips --

		// the recorded pair of a trip from one moment to the next: the robot's
		// whose portals are nearest to them.
		void find_pair( const replay_demo_t& demo, const demos::demo_moment_t& from, const demos::demo_moment_t& to,
		                body_item_t& item ) noexcept {
			float best = ( std::numeric_limits< float >::max )( );

			for( const std::int32_t owner : { 1, 2 } ) {
				const demos::gate_t* entry = portal_near( demo.m_gates, owner, from.m_tick, from.m_position );
				const demos::gate_t* exit  = portal_near( demo.m_gates, owner, from.m_tick, to.m_position );

				if( !entry || !exit || entry == exit )
					continue;

				const float away = apart( entry->m_position, from.m_position ) +
				                   apart( exit->m_position, to.m_position );

				if( away >= best )
					continue;

				best              = away;
				item.m_gates[ 0 ] = index_of( demo, *entry );
				item.m_gates[ 1 ] = index_of( demo, *exit );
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
				body_item_t        item = make_item( body_item_kind_t::trip, tick, tick );

				find_pair( demo, from, to, item );

				if( item.m_gates[ 0 ] < 0 )
					console_detail( "[p2sr] recorded partner: its jump at run tick %d isn't checked: the recording has "
					                "no portals there\n",
					                tick );

				out.push_back( item );
			}
		}

		// each of its own portals a trip goes through is needed by then: that
		// portal's last shot before the trip.
		void needed_shots( replay_demo_t& demo, const body_item_t& trip ) {
			for( const std::int32_t index : trip.m_gates ) {
				if( index < 0 )
					continue;

				const demos::gate_t& gate = demo.m_gates[ static_cast< std::size_t >( index ) ];

				if( gate.m_owner != portal_owner( demo.m_robot ) )
					continue;

				partner_outcome_t* placed = nullptr;

				for( partner_outcome_t& outcome : demo.m_outcomes ) {
					if( outcome.m_kind == outcome_kind_t::portal && outcome.m_portal == gate.m_portal &&
					    outcome.m_tick < trip.m_tick )
						placed = &outcome;
				}

				if( placed && placed->m_needed < 0 )
					placed->m_needed = trip.m_tick;
			}
		}

		// the body at a tick is in front of a portal's plane, all of it.
		bool clear_of_plane( const replay_demo_t& demo, std::int32_t tick, const demos::gate_t& gate ) noexcept {
			const vector_t               normal = forward_of( gate.m_angles );
			const vector_t               at     = place_at( demo, tick );
			const demos::runner_state_t* state  = demos::runner_at( demo.m_runner_states, tick );
			const float                  height = state && state->m_ducked ? ducked_height : player_height;

			// how far in front are its feet, and how far does it reach toward the plane?
			const float front = ( at.m_x - gate.m_position.m_x ) * normal.m_x +
			                    ( at.m_y - gate.m_position.m_y ) * normal.m_y +
			                    ( at.m_z - gate.m_position.m_z ) * normal.m_z;

			return front >= hull_half * ( std::fabs( normal.m_x ) + std::fabs( normal.m_y ) ) +
			                    height * std::max( -normal.m_z, 0.0f ) - 0.1f;
		}

		// at a tick it is in the portals of one of the trips before an item.
		bool in_trip_before( const replay_demo_t& demo, std::size_t index, std::int32_t tick ) noexcept {
			for( std::size_t before = 0; before < index; ++before ) {
				const body_item_t& item = demo.m_items[ before ];

				if( item.m_kind != body_item_kind_t::trip || item.m_clear < 0 )
					continue;

				if( tick > item.m_clear && tick <= item.m_clear_after )
					return true;
			}

			return false;
		}

		// a trip's m_clear, m_clear_after and m_stand.
		void clear_ticks( const replay_demo_t& demo, std::size_t index, body_item_t& trip ) noexcept {
			if( trip.m_gates[ 0 ] < 0 )
				return;

			// between the trips before and after it: beyond them the path is elsewhere.
			std::int32_t first{ };
			std::int32_t last{ last_tick( demo ) };

			for( std::size_t before = 0; before < index; ++before ) {
				if( demo.m_items[ before ].m_kind == body_item_kind_t::trip )
					first = demo.m_items[ before ].m_tick;
			}

			for( std::size_t after = demo.m_items.size( ); --after > index; ) {
				if( demo.m_items[ after ].m_kind == body_item_kind_t::trip )
					last = demo.m_items[ after ].m_tick - 1;
			}

			// when was it last clear of the entry?
			for( std::int32_t tick = trip.m_tick - 1; tick >= first && trip.m_clear < 0; --tick ) {
				if( clear_of_plane( demo, tick, entry_of( demo, trip ) ) )
					trip.m_clear = tick;
			}

			// when is it first clear of the exit?
			trip.m_clear_after = trip.m_tick;

			while( trip.m_clear_after < last && !clear_of_plane( demo, trip.m_clear_after, exit_of( demo, trip ) ) )
				++trip.m_clear_after;

			// and where can it wait before it?
			for( std::int32_t tick = trip.m_clear; tick >= 0 && trip.m_stand < 0; --tick ) {
				if( on_ground_at( demo, tick ) && !in_trip_before( demo, index, tick ) )
					trip.m_stand = tick;
			}
		}

		// -- the doors and moving parts --

		// the axes a step passes a gate's middle on.
		struct passed_t {
			bool m_x;
			bool m_y;
		};

		// on the step to a tick it falls straight down from where it stood.
		bool falls_straight( const replay_demo_t& demo, std::int32_t tick ) noexcept {
			std::int32_t stood = tick;

			while( stood > 0 && !on_ground_at( demo, stood ) )
				--stood;

			const vector_t from = place_at( demo, stood );
			const vector_t to   = place_at( demo, tick );

			return to.m_z < from.m_z && std::fabs( to.m_x - from.m_x ) <= 1.0f && std::fabs( to.m_y - from.m_y ) <= 1.0f;
		}

		// the partner's middle was within a gate's on one of the axes its step passes it on.
		bool inside( const replay_demo_t& demo, std::int32_t tick, const vector_t& middle,
		             const passed_t& passed ) noexcept {
			path_t path{ };

			if( !path_at( demo.m_moments, tick, path ) )
				return false;

			if( passed.m_x && std::fabs( path.m_position.m_x - middle.m_x ) <= hull_half )
				return true;

			return passed.m_y && std::fabs( path.m_position.m_y - middle.m_y ) <= hull_half;
		}

		// the state a door or moving part was in at the item's tick: the change
		// that began it and the tick of the next other one.
		void find_state( const replay_demo_t& demo, const demos::gate_t& gate, const vector_t& middle,
		                 const passed_t& passed, body_item_t& item ) {
			const std::vector< demos::gate_change_t >& changes = demo.m_gate_changes;
			std::vector< std::int32_t >                states;
			bool                                       animated{ };

			for( std::size_t index = 0; index < changes.size( ); ++index ) {
				const demos::gate_change_t& change = changes[ index ];

				if( change.m_kind != gate.m_kind || !names_part( gate, change.m_name ) )
					continue;

				// a door's animation says more than its rate, which only counts until it has one.
				if( animated && change.m_prop == demos::gate_prop_t::playback_rate )
					continue;

				// the same state again.
				if( item.m_state >= 0 ) {
					const demos::gate_change_t& state = state_of( demo, item );

					if( state.m_prop == change.m_prop && state.m_value == change.m_value )
						continue;
				}

				// the next one, after it went past.
				if( change.m_tick > item.m_tick ) {
					item.m_state_end = change.m_tick;
					break;
				}

				item.m_state = static_cast< std::int32_t >( index );
				states.push_back( item.m_state );
				animated = change.m_prop == demos::gate_prop_t::sequence;
			}

			// a door already around the partner as it changed (open idle after opening)
			// let it in before.
			while( states.size( ) > 1 ) {
				const demos::gate_change_t& newest = changes[ static_cast< std::size_t >( states.back( ) ) ];

				if( !inside( demo, newest.m_tick, middle, passed ) )
					break;

				states.pop_back( );
			}

			if( !states.empty( ) )
				item.m_state = states.back( );
		}

		// a gate of its kind and name came before it.
		bool named_before( const replay_demo_t& demo, const demos::gate_t& gate ) noexcept {
			return std::any_of( demo.m_gates.data( ), &gate, [ & ]( const demos::gate_t& one ) {
				return one.m_kind == gate.m_kind && std::strcmp( one.m_name, gate.m_name ) == 0;
			} );
		}

		// where a gate is gone past: its middle. some maps have two end doors of one name, one behind the other (Flings,
		// Laser Crusher, Multifling), and nothing is halfway between them: then each one's.
		std::vector< vector_t > middles_of( const replay_demo_t& demo, const demos::gate_t& gate ) {
			if( gate.m_kind != demos::gate_kind_t::door )
				return { gate.m_position };

			std::vector< vector_t >     middles;
			std::vector< std::int32_t > seen;

			for( const demos::gate_change_t& change : demo.m_gate_changes ) {
				// a door in parts has a name for each of them, and its middle is between those.
				if( change.m_kind != gate.m_kind || std::strcmp( change.m_name, gate.m_name ) != 0 )
					continue;

				// it is zero when the packets didn't say.
				const bool known = change.m_position.m_x != 0.0f || change.m_position.m_y != 0.0f ||
				                   change.m_position.m_z != 0.0f;

				if( !known || std::find( seen.begin( ), seen.end( ), change.m_entity ) != seen.end( ) )
					continue;

				seen.push_back( change.m_entity );
				middles.push_back( change.m_position );
			}

			if( middles.empty( ) )
				middles.push_back( gate.m_position );

			return middles;
		}

		// the times the partner went past a door or moving part: on a step near its middle (meets) it passes that, or falls
		// through a floor that opened. which of its states let it through only this says: m_open and m_close take turns with
		// the changes, so an airlock door first seen as it is shut counts as open until it opens.
		void add_passes( const replay_demo_t& demo, const demos::gate_t& gate, const vector_t& middle, std::int32_t last,
		                 std::vector< body_item_t >& out ) {
			volume_t around{ };
			around.m_center = middle;

			path_t from{ };
			path_t to{ };
			path_at( demo.m_moments, 0, to );

			for( std::int32_t tick = 1; tick <= last; ++tick ) {
				from = to;
				path_at( demo.m_moments, tick, to );

				// does this step pass its middle?
				passed_t passed{ };
				passed.m_x = ( from.m_position.m_x < middle.m_x ) != ( to.m_position.m_x < middle.m_x );
				passed.m_y = ( from.m_position.m_y < middle.m_y ) != ( to.m_position.m_y < middle.m_y );

				const bool dropped = gate.m_kind == demos::gate_kind_t::mover && from.m_position.m_z >= middle.m_z &&
				                     to.m_position.m_z < middle.m_z && falls_straight( demo, tick );

				if( !passed.m_x && !passed.m_y && !dropped )
					continue;

				if( from.m_portal || !meets( around, to.m_position ) )
					continue;

				body_item_t item  = make_item( body_item_kind_t::gate, tick, tick );
				item.m_gates[ 0 ] = index_of( demo, gate );
				item.m_dropped    = dropped;
				find_state( demo, gate, middle, passed, item );

				if( item.m_state >= 0 )
					out.push_back( item );
			}
		}

		// the doors and moving parts the partner went past.
		void gate_items( const replay_demo_t& demo, std::int32_t last, std::vector< body_item_t >& out ) {
			for( const demos::gate_t& gate : demo.m_gates ) {
				if( gate.m_kind != demos::gate_kind_t::door && gate.m_kind != demos::gate_kind_t::mover )
					continue;

				// one opening of each is enough: its states are its changes'.
				if( named_before( demo, gate ) )
					continue;

				for( const vector_t& middle : middles_of( demo, gate ) )
					add_passes( demo, gate, middle, last, out );
			}
		}

		// -- the floors and funnels --

		// the linked pair whose portal the partner is in at a tick, the near one
		// first: within portal_zone of it, it may stand on what is at the other.
		void pair_at( const replay_demo_t& demo, std::int32_t tick, std::int32_t ( &pair )[ 2 ] ) noexcept {
			const vector_t at   = place_at( demo, tick );
			float          best = portal_zone;

			pair[ 0 ] = none;
			pair[ 1 ] = none;

			for( const std::int32_t owner : { 1, 2 } ) {
				const demos::gate_t* near = portal_near( demo.m_gates, owner, tick, at );

				if( !near || apart( near->m_position, at ) > best )
					continue;

				const demos::gate_t* other = paired( demo.m_gates, *near, tick );

				if( !other )
					continue;

				best      = apart( near->m_position, at );
				pair[ 0 ] = index_of( demo, *near );
				pair[ 1 ] = index_of( demo, *other );
			}
		}

		// the partner's use of a bridge or a funnel at a tick, in m_carriers;
		// -1 for none.
		std::int32_t carrier_at( const replay_demo_t& demo, demos::carrier_kind_t kind, std::int32_t tick ) noexcept {
			for( std::size_t index = 0; index < demo.m_carriers.size( ); ++index ) {
				const demos::carrier_use_t& use = demo.m_carriers[ index ];

				if( use.m_player != portal_owner( demo.m_robot ) || use.m_kind != kind )
					continue;

				if( use.m_tick <= tick && ( use.m_until < 0 || use.m_until > tick ) )
					return static_cast< std::int32_t >( index );
			}

			return none;
		}

		// what set the moving part going that carried an entity to where it is at
		// a tick: its last change to moving, in m_gate_changes; -1 for none.
		std::int32_t moved_by( const replay_demo_t& demo, const demos::robot_track_t& partner, std::int32_t entity,
		                       std::int32_t tick ) noexcept {
			std::int32_t last{ none };

			for( std::size_t index = 0; index < demo.m_gate_changes.size( ); ++index ) {
				const demos::gate_change_t& change = demo.m_gate_changes[ index ];

				if( change.m_tick > tick )
					break;

				if( change.m_kind == demos::gate_kind_t::mover && change.m_value != 0 &&
				    demos::hangs_on( partner, entity, change.m_entity ) )
					last = static_cast< std::int32_t >( index );
			}

			return last;
		}

		// an entity is a door, or a leaf of one.
		bool of_door( const replay_demo_t& demo, std::int32_t entity ) noexcept {
			return std::any_of( demo.m_gate_changes.begin( ), demo.m_gate_changes.end( ),
			                    [ & ]( const demos::gate_change_t& change ) {
				                    return change.m_entity == entity && change.m_kind == demos::gate_kind_t::door;
			                    } );
		}

		// the floors: one item for each stretch on the same one. without the
		// host's demo a guest's ground is as old as its last packet, so its last
		// ticks may already be on the next.
		void floor_items( const replay_demo_t& demo, const demos::robot_track_t& partner, std::int32_t last,
		                  std::vector< body_item_t >& items ) {
			// the stretch it is in, what that is on and the portal it is seen through.
			std::size_t  floor{ };
			std::int32_t under{ };
			std::int32_t through{ none };

			for( std::int32_t tick = 0; tick <= last; ++tick ) {
				// 0 is the world.
				std::int32_t ground = on_ground_at( demo, tick ) ? stood_on( partner, tick ) : 0;
				std::int32_t pair[ 2 ]{ none, none };

				// under a door's leaf is the floor of its doorway: the door itself is a gate it asks for.
				if( ground > 0 && of_door( demo, ground ) )
					ground = 0;

				if( ground > 0 )
					pair_at( demo, tick, pair );

				// a new one begins.
				if( ground > 0 && ( ground != under || pair[ 0 ] != through ) ) {
					body_item_t item  = make_item( body_item_kind_t::floor, tick, tick );
					item.m_gates[ 0 ] = pair[ 0 ];
					item.m_gates[ 1 ] = pair[ 1 ];
					item.m_on_runner  = ground == 3 - portal_owner( demo.m_robot );
					item.m_state      = moved_by( demo, partner, ground, tick );

					floor = items.size( );
					items.push_back( item );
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

		// -- when something was made --

		// and by the partner itself.
		struct made_t {
			bool         m_known;
			std::int32_t m_tick;
			bool         m_own;
		};

		// a stretch's: the pair it came out of, as it stood then, and its
		// projector switched on (one that never changed was on from the start).
		made_t carrier_made( const replay_demo_t& demo, const demos::carrier_use_t& use ) noexcept {
			const demos::gate_t* source = nullptr;

			// the portal it came out of.
			for( const demos::gate_t& gate : demo.m_gates ) {
				if( gate.m_kind == demos::gate_kind_t::portal && gate.m_entity == use.m_source &&
				    open_at( gate, use.m_tick ) )
					source = &gate;
			}

			if( use.m_source >= 0 && !source )
				return { };

			made_t made{ };
			made.m_known = true;
			made.m_tick  = ( std::numeric_limits< std::int32_t >::min )( );

			// the latest of the pair and the projector.
			for( const demos::gate_t& gate : demo.m_gates ) {
				const bool of_pair = source && gate.m_kind == demos::gate_kind_t::portal &&
				                     gate.m_owner == source->m_owner;
				const bool projector = gate.m_kind == demos::gate_kind_t::projector && gate.m_entity == use.m_projector;

				if( !of_pair && !projector )
					continue;

				if( !open_at( gate, use.m_tick ) || gate.m_open <= made.m_tick )
					continue;

				made.m_tick = gate.m_open;
				made.m_own  = of_pair && gate.m_owner == portal_owner( demo.m_robot );
			}

			return made;
		}

		void funnel_items( const replay_demo_t& demo, std::int32_t last, std::vector< body_item_t >& items ) {
			for( std::size_t index = 0; index < demo.m_carriers.size( ); ++index ) {
				const demos::carrier_use_t& use = demo.m_carriers[ index ];

				if( use.m_player != portal_owner( demo.m_robot ) || use.m_kind != demos::carrier_kind_t::funnel )
					continue;

				const std::int32_t until = use.m_until < 0 ? last : use.m_until - 1;
				body_item_t        item  = make_item( body_item_kind_t::funnel, use.m_tick, until );

				if( carrier_made( demo, use ).m_known )
					item.m_carrier = static_cast< std::int32_t >( index );
				else
					console_detail( "[p2sr] recorded partner: its funnel at run tick %d isn't checked: the recording "
					                "hasn't its portal\n",
					                use.m_tick );

				items.push_back( item );
			}
		}

		// -- whether it waits for it --

		// the plan's table: made before the takeoff, the run's partner saw it;
		// after it, it trusted the runner for it, unless it made it itself.
		body_verdict_t made_verdict( const made_t& made, std::int32_t takeoff, body_item_t& item ) noexcept {
			if( !made.m_known )
				return body_verdict_t::ignored;

			item.m_trusted_until = made.m_tick;

			if( made.m_tick <= takeoff )
				return body_verdict_t::required;

			return made.m_own ? body_verdict_t::ignored : body_verdict_t::trusted;
		}

		// a pair's: made by the later of the two.
		body_verdict_t pair_verdict( const replay_demo_t& demo, std::int32_t takeoff, body_item_t& item ) noexcept {
			if( item.m_gates[ 0 ] < 0 )
				return body_verdict_t::ignored;

			const demos::gate_t& entry = entry_of( demo, item );
			const demos::gate_t& exit  = exit_of( demo, item );
			made_t               made{ };
			made.m_known = true;
			made.m_tick  = std::max( entry.m_open, exit.m_open );
			made.m_own   = entry.m_owner == portal_owner( demo.m_robot );

			return made_verdict( made, takeoff, item );
		}

		// what a door or moving part was set going by: its own press or use in the air is its own business.
		body_verdict_t state_verdict( const replay_demo_t& demo, std::int32_t takeoff, body_item_t& item ) noexcept {
			made_t made{ };
			made.m_known = true;
			made.m_tick  = state_of( demo, item ).m_tick;

			for( const partner_outcome_t& outcome : demo.m_outcomes ) {
				if( outcome.m_kind != outcome_kind_t::press && outcome.m_kind != outcome_kind_t::use )
					continue;

				made.m_own |= outcome.m_tick > takeoff && outcome.m_tick <= made.m_tick;
			}

			return made_verdict( made, takeoff, item );
		}

		// the last of the two to do something in the air, up to a tick, is itself: it pressed, used or shot something, and
		// the runner placed no portal after that.
		bool brings_itself( const replay_demo_t& demo, std::int32_t takeoff, std::int32_t tick ) noexcept {
			std::int32_t own{ none };
			std::int32_t theirs{ none };

			for( const partner_outcome_t& outcome : demo.m_outcomes ) {
				const bool acts = outcome.m_kind == outcome_kind_t::press || outcome.m_kind == outcome_kind_t::use ||
				                  outcome.m_kind == outcome_kind_t::portal;

				if( acts && outcome.m_tick > takeoff && outcome.m_tick <= tick )
					own = std::max( own, outcome.m_tick );
			}

			for( const demos::gate_t& gate : demo.m_gates ) {
				if( gate.m_kind == demos::gate_kind_t::portal && gate.m_owner != portal_owner( demo.m_robot ) &&
				    gate.m_open <= tick )
					theirs = std::max( theirs, gate.m_open );
			}

			return own >= 0 && theirs <= own;
		}

		// on the runner: required when they stood there already. of any other floor the recording doesn't say when it
		// came, so one that isn't there is the runner's until it lands on it, unless the partner may bring it in the air.
		body_verdict_t runner_verdict( const replay_demo_t& demo, std::int32_t takeoff, const demos::robot_track_t* runner,
		                               body_item_t& item ) noexcept {
			if( !runner )
				return body_verdict_t::ignored;

			item.m_trusted_until = item.m_tick;

			if( !item.m_on_runner ) {
				const bool theirs = item.m_kind == body_item_kind_t::floor && !brings_itself( demo, takeoff, item.m_tick );
				return theirs ? body_verdict_t::trusted : body_verdict_t::ignored;
			}

			const demos::track_moment_t* before = moment_at( runner->m_moments, takeoff );
			const demos::track_moment_t* under  = moment_at( runner->m_moments, item.m_tick );

			if( !before || !under )
				return body_verdict_t::ignored;

			const bool there = apart( before->m_position, under->m_position ) <= loiter_reach;

			return there ? body_verdict_t::required : body_verdict_t::trusted;
		}

		body_verdict_t item_verdict( const replay_demo_t& demo, body_item_t& item, std::int32_t takeoff,
		                             const demos::robot_track_t* runner ) noexcept {
			// through a pair, or on a floor seen through one.
			if( item.m_kind == body_item_kind_t::trip ||
			    ( item.m_kind == body_item_kind_t::floor && item.m_gates[ 0 ] >= 0 ) )
				return pair_verdict( demo, takeoff, item );

			if( item.m_kind == body_item_kind_t::gate )
				return state_verdict( demo, takeoff, item );

			// in a funnel or on a bridge, on a moving part, or on the runner.
			if( item.m_carrier >= 0 ) {
				const demos::carrier_use_t& use = demo.m_carriers[ static_cast< std::size_t >( item.m_carrier ) ];
				return made_verdict( carrier_made( demo, use ), takeoff, item );
			}

			if( item.m_state >= 0 )
				return state_verdict( demo, takeoff, item );

			return runner_verdict( demo, takeoff, runner, item );
		}

		// the index of the first item on a tick or later.
		std::size_t first_item( const std::vector< body_item_t >& items, std::int32_t tick ) noexcept {
			const auto at = std::find_if( items.begin( ), items.end( ),
			                              [ & ]( const body_item_t& item ) { return item.m_tick >= tick; } );

			return static_cast< std::size_t >( at - items.begin( ) );
		}

		// what a jump needs is judged from its takeoff, where the runner may still have it to make.
		void judge_flight( replay_demo_t& demo, flight_t& flight, const demos::robot_track_t& partner,
		                   const demos::robot_track_t* runner, std::int32_t last ) {
			std::vector< body_item_t >&  items = demo.m_items;
			const demos::track_moment_t* there = runner ? moment_at( runner->m_moments, flight.m_takeoff ) : nullptr;

			// its needs: those from its takeoff to its landing.
			const std::int32_t lands = flight.m_landing < 0 ? last : flight.m_landing;
			const std::size_t  end   = first_item( items, lands + 1 );

			flight.m_first_item = first_item( items, flight.m_takeoff + 1 );
			flight.m_item_count = end - flight.m_first_item;

			for( std::size_t index = flight.m_first_item; index < end; ++index ) {
				body_item_t& item = items[ index ];
				item.m_verdict    = item_verdict( demo, item, flight.m_takeoff, runner );

				// how long had it been so?
				if( item.m_state >= 0 )
					item.m_state_age = flight.m_takeoff + 1 - state_of( demo, item ).m_tick;

				// does it land on it?
				if( item.m_kind == body_item_kind_t::gate && flight.m_landing >= 0 )
					item.m_landing = stood_on( partner, flight.m_landing ) == state_of( demo, item ).m_entity;

				if( item.m_verdict != body_verdict_t::trusted || there )
					continue;

				// without the runner's place there, it can't be trusted to them.
				item.m_verdict = body_verdict_t::ignored;
				console_detail( "[p2sr] recorded partner: what it needs at run tick %d isn't checked: the recording "
				                "hasn't the runner at %d\n",
				                item.m_tick, flight.m_takeoff );
			}
		}
	}
}
