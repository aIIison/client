#include "partner_relations.h"

#include "given_objects.h"
#include "player_size.h"
#include "replay.h"
#include "runner_touches.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <utility>

// the ties: which touches of the runner's the partner waits for, and how each
// is played against our runner (docs/recorded_partner.md, "Ties").
namespace p2sr::recorded_partner {
	namespace {
		constexpr const char* why_kept{ "nothing to wait for: made before the runner's flight, not ended after it" };
		constexpr const char* why_flew{ "no ground under the partner before its act" };

		// the runner's side is against the partner's this near it, in units.
		constexpr float side_reach{ 2.0f };

		// defined with the ties below.
		void add_ties( const touch_scan_t& scan, const touch_t& touch, std::vector< tie_t >& ties,
		               std::vector< untied_t >* untied );
		void add_beside( const touch_scan_t& scan, std::vector< tie_t >& ties );

		demos::demo_moment_t demo_moment_of( const demos::track_moment_t& one ) noexcept {
			demos::demo_moment_t moment{ };
			moment.m_tick     = one.m_tick;
			moment.m_position = one.m_position;

			return moment;
		}
	}

	// -- finding them --

	void build_relations( replay_demo_t& demo, const demos::map_io_t* io, const demos::robot_track_t& runner,
	                      const demos::robot_track_t& partner, std::vector< untied_t >* untied ) {
		demo.m_ties.clear( );
		demo.m_uses.clear( );

		touch_scan_t scan{ demo, runner, partner, portal_owner( demo.m_robot ) };

		if( scan.m_own == 0 )
			return;

		// when does the runner stand?
		std::vector< demos::demo_moment_t > moments( runner.m_moments.size( ) );
		std::transform( runner.m_moments.begin( ), runner.m_moments.end( ), moments.begin( ), &demo_moment_of );
		on_ground_ticks( moments, runner, scan.m_runner_stands );

		// what do they touch, and what does the partner owe them for it?
		find_touches( scan, io );
		std::vector< touch_t > used = scan.m_touches;
		add_given( demo, used );
		find_uses( demo, used, scan.m_runner_stands );
		std::vector< tie_t > ties;

		// what it drops for them to catch waits for them, what comes to lie there doesn't.
		for( const touch_t& touch : used ) {
			if( !touch.m_given || touch.m_timed )
				add_ties( scan, touch, ties, untied );
		}

		add_beside( scan, ties );

		std::stable_sort( ties.begin( ), ties.end( ),
		                  []( const tie_t& left, const tie_t& right ) { return left.m_block < right.m_block; } );
		demo.m_ties = std::move( ties );
	}

	namespace {
		// -- when the two stand --

		// the partner's last standing tick in [from, until); -1 for none.
		std::int32_t last_standing( const touch_scan_t& scan, std::int32_t from, std::int32_t until ) noexcept {
			for( std::int32_t tick = until - 1; tick >= from; --tick ) {
				if( on_ground_at( scan.m_demo, tick ) )
					return tick;
			}

			return none;
		}

		// the runner could wait there: on the ground, or hanging still. the packet after a tick shows where it was on it.
		bool could_wait( const touch_scan_t& scan, std::int32_t tick ) noexcept {
			return on_ground_at( scan.m_runner_stands, tick ) || was_still( scan.m_runner.m_moments, tick + 1 );
		}

		// the runner's last tick before the flight it was in at tick, or landed from then, where it could wait; -1 when
		// it stood or walked. a touch's tick is its packet's, which shows the tick before it.
		std::int32_t takeoff( const touch_scan_t& scan, std::int32_t tick ) noexcept {
			std::int32_t from = tick - 2;

			if( could_wait( scan, from ) )
				return none;

			while( from > 0 && !could_wait( scan, from ) )
				--from;

			return from > 0 ? from : none;
		}

		// its first tick on the ground after tick; -1 for none.
		std::int32_t landing( const touch_scan_t& scan, std::int32_t tick ) noexcept {
			while( ++tick <= scan.m_runner.m_moments.back( ).m_tick ) {
				if( on_ground_at( scan.m_runner_stands, tick ) )
					return tick;
			}

			return none;
		}

		// a sync's block: the partner's first tick on a floor in the runner's
		// flight before its act, else on the flight's takeoff; -1 for neither.
		std::int32_t sync_block( const touch_scan_t& scan, std::int32_t from, std::int32_t act ) noexcept {
			for( std::int32_t tick = from + 1; tick < act; ++tick ) {
				if( on_floor( scan.m_demo, tick ) )
					return tick;
			}

			return on_floor( scan.m_demo, from ) ? from : none;
		}

		// -- a touch's ties --

		tie_t make_tie( tie_kind_t kind, const touch_t& touch, std::int32_t block, std::int32_t end ) noexcept {
			tie_t one{ };
			one.m_kind    = kind;
			one.m_touch   = touch;
			one.m_block   = block;
			one.m_end     = end;
			one.m_takeoff = none;
			one.m_landing = none;

			return one;
		}

		// how late the runner may be for what the partner makes: as long as it lasted after the touch, but never so late
		// that they are still where a bridge comes.
		std::int32_t slack_for( const touch_scan_t& scan, const tie_t& tie ) noexcept {
			const touch_t&     touch = tie.m_touch;
			const std::int32_t there = last_in_place( scan, touch, tie.m_block );
			std::int32_t       slack = ( std::numeric_limits< std::int32_t >::max )( );

			if( touch.m_end >= 0 )
				slack = touch.m_end - touch.m_last;

			return there < 0 ? slack : std::min( slack, touch.m_made - there );
		}

		void add_tie( const touch_scan_t& scan, tie_t one, std::vector< tie_t >& ties ) {
			const touch_t touch = one.m_touch;

			// a pair's touch is all its trips the tie is about: up to where the
			// partner stands for a keep, else up to the pair's end.
			std::int32_t until = one.m_block;

			if( one.m_kind != tie_kind_t::keep )
				until = touch.m_end < 0 ? ( std::numeric_limits< std::int32_t >::max )( ) : touch.m_end;

			for( const touch_t& later : scan.m_touches ) {
				if( touch.m_kind == thing_kind_t::portals && later.m_first <= until && same_thing( later, touch ) )
					one.m_touch.m_last = std::max( one.m_touch.m_last, later.m_last );
			}

			one.m_landing = landing( scan, one.m_touch.m_last );
			one.m_slack   = slack_for( scan, one );
			ties.push_back( one );
		}

		// the runner's earlier trips through the pair of a touch.
		struct trips_before_t {
			bool m_any;          // at all
			bool m_same_flight;  // in this flight
			bool m_since_stand;  // since the partner stood
		};

		trips_before_t trips_before( const touch_scan_t& scan, const touch_t& touch, std::int32_t from,
		                             std::int32_t stood ) noexcept {
			trips_before_t trips{ };

			if( touch.m_kind != thing_kind_t::portals )
				return trips;

			for( const touch_t& one : scan.m_touches ) {
				if( one.m_first >= touch.m_first || !same_thing( one, touch ) )
					continue;

				trips.m_any = true;
				trips.m_same_flight |= one.m_first > from;
				trips.m_since_stand |= one.m_first > stood;
			}

			return trips;
		}

		// how often they went through its pair up to a tick; 0 for another thing.
		std::int32_t trips_until( const touch_scan_t& scan, const touch_t& touch, std::int32_t tick ) noexcept {
			if( touch.m_kind != thing_kind_t::portals )
				return 0;

			const auto trips = std::count_if(
			    scan.m_touches.begin( ), scan.m_touches.end( ),
			    [ & ]( const touch_t& one ) { return one.m_first <= tick && same_thing( one, touch ); } );

			return static_cast< std::int32_t >( trips );
		}

		// an object the partner had let go of as the runner took it.
		bool let_go_before( const replay_demo_t& demo, const touch_t& touch ) noexcept {
			if( touch.m_kind != thing_kind_t::object )
				return false;

			return std::none_of( demo.m_held.begin( ), demo.m_held.end( ), [ & ]( const partner_held_t& held ) {
				return held.m_entity == touch.m_entity && held.m_from <= touch.m_first && held.m_to >= touch.m_first;
			} );
		}

		// a touch's ties, or why it has none. portals are kept once, however
		// often the runner went through them; the trips after its last stand
		// before their end have one ready.
		void add_ties( const touch_scan_t& scan, const touch_t& touch, std::vector< tie_t >& ties,
		               std::vector< untied_t >* untied ) {
			const std::int32_t   from   = takeoff( scan, touch.m_first );
			const std::int32_t   stood  = last_standing( scan, 0, touch.m_end );
			const trips_before_t trips  = trips_before( scan, touch, from, stood );
			const std::size_t    before = ties.size( );

			// the act it did in the air, so with no tick to stand on where a
			// tie needs one: it stands before it jumps.
			std::int32_t flown = none;

			// a gate that closes by itself, or an object they catch: nothing to keep, but it makes it no sooner than they
			// are in time for it.
			if( touch.m_timed )
				flown = touch.m_made;

			// keep: does the partner end it after the touch?
			if( !touch.m_timed && touch.m_end > touch.m_first && !trips.m_since_stand ) {
				if( stood < touch.m_first )
					flown = touch.m_end;
				else if( !trips.m_any ) {
					tie_t keep  = make_tie( tie_kind_t::keep, touch, stood, touch.m_end );
					keep.m_uses = trips_until( scan, touch, stood );
					add_tie( scan, keep, ties );
				}
			}

			// sync: did it make it during the runner's flight?
			const bool made_in_flight = !touch.m_timed && from >= 0 && touch.m_made > from && touch.m_made <= touch.m_first;

			if( made_in_flight && !trips.m_same_flight ) {
				const std::int32_t block = sync_block( scan, from, touch.m_made );

				if( block >= 0 ) {
					tie_t sync     = make_tie( tie_kind_t::sync, touch, block, touch.m_first );
					sync.m_takeoff = from;
					add_tie( scan, sync, ties );
				}

				// the sync covers the partner's own takeoff too.
				flown = block >= 0 ? none : touch.m_made;
			}

			// let go of, and taken by a runner on the ground.
			if( from < 0 && let_go_before( scan.m_demo, touch ) )
				flown = touch.m_made;

			// ready: where did it stand last before that act?
			const std::int32_t block = flown < 0 ? none : last_standing( scan, scan.m_demo.m_run_start + 1, flown );

			if( block >= 0 )
				add_tie( scan, make_tie( tie_kind_t::ready, touch, block, flown ), ties );

			if( untied && !trips.m_any && ties.size( ) == before )
				untied->push_back( { touch, flown < 0 ? why_kept : why_flew } );
		}

		// where one of the two pushed itself along the other, the partner doesn't go on alone.
		void add_beside( const touch_scan_t& scan, std::vector< tie_t >& ties ) {
			for( const touch_t& touch : side_by_side( scan ) )
				add_tie( scan, make_tie( tie_kind_t::beside, touch, touch.m_first, touch.m_first ), ties );
		}
	}

	// -- the ties, played --

	bool of_runner( const replay_demo_t& demo, const touch_t& touch ) noexcept {
		const std::int32_t owner = touch.m_gates[ 0 ].m_owner;

		return owner != 0 && owner == 3 - portal_owner( demo.m_robot );
	}

	std::int32_t there_from( const replay_demo_t& demo, const touch_t& touch ) noexcept {
		if( !of_runner( demo, touch ) )
			return touch.m_made;

		// their own they may use sooner than the run's did: any time since another of theirs was in one of its places.
		const std::int32_t open = std::max( touch.m_gates[ 0 ].m_open, touch.m_gates[ 1 ].m_open );
		std::int32_t       from = demo.m_run_start;

		for( const demos::gate_t& gate : demo.m_gates ) {
			const bool before = gate.m_kind == demos::gate_kind_t::portal && gate.m_owner == touch.m_gates[ 0 ].m_owner &&
			                    gate.m_close >= 0 && gate.m_close <= open;

			if( before && ( serves( gate, touch.m_gates[ 0 ].m_position ) || serves( gate, touch.m_gates[ 1 ].m_position ) ) )
				from = std::max( from, gate.m_close );
		}

		return from;
	}

	namespace {
		// the runner stands near where the run's was from its landing after a tie's touch on, and nowhere near where it was
		// before. a sync is only about the way there, so for that it is from the touch on.
		bool did_without( const replay_demo_t& demo, const tie_t& tie, const player_state_t& runner ) noexcept {
			if( tie.m_landing < 0 || !runner.m_grounded )
				return false;

			const bool         sync  = tie.m_kind == tie_kind_t::sync;
			const std::int32_t after = sync ? tie.m_touch.m_first : tie.m_landing;
			const std::int32_t until = sync ? tie.m_touch.m_first - 1 : tie.m_touch.m_last;

			const std::vector< demos::track_moment_t >& moments = demo.m_runner_moments;
			const std::int32_t                          first   = moments.front( ).m_tick;
			const std::int32_t                          last    = moments.back( ).m_tick;

			return was_near( moments, after, last, runner.m_position, ready_reach ) &&
			       !was_near( moments, first, until, runner.m_position, ready_reach );
		}

		// the runner is off on a sync's flight, not in a hop before it that comes by there.
		bool took_off( const replay_demo_t& demo, const tie_t& tie, const player_state_t& runner ) noexcept {
			return !runner.m_grounded &&
			       got_to( demo.m_runner_moments, tie.m_takeoff + 1, tie.m_touch.m_first, runner.m_position, 0.0f );
		}

		// they made that flight before the partner was there, and stand at its end, where they wait for what they touch.
		bool made_it_early( const replay_demo_t& demo, const tie_t& tie, const player_state_t& runner ) noexcept {
			const std::vector< demos::track_moment_t >& moments = demo.m_runner_moments;

			return runner.m_grounded && apart( runner.m_velocity, { } ) < standing_speed &&
			       away_at( moments, tie.m_touch.m_first - 1, runner.m_position ) <
			           away_at( moments, tie.m_takeoff, runner.m_position );
		}

		// they stand against the partner, which is where it was on a tick.
		bool stands_against( const replay_demo_t& demo, std::int32_t tick, const player_state_t& runner ) noexcept {
			path_t partner{ };

			if( !runner.m_grounded || apart( runner.m_velocity, { } ) >= standing_speed ||
			    !path_at( demo.m_moments, tick, partner ) )
				return false;

			const vector_t& own    = runner.m_position;
			const vector_t& theirs = partner.m_position;
			const float     across = std::max( std::fabs( own.m_x - theirs.m_x ), std::fabs( own.m_y - theirs.m_y ) );

			return across <= player_width + side_reach && std::fabs( own.m_z - theirs.m_z ) < player_height;
		}

		// they are past a touch: nearer to where it ended than to anywhere the run's runner was before.
		bool went_past( const replay_demo_t& demo, const tie_t& tie, const player_state_t& runner ) noexcept {
			const std::int32_t last  = tie.m_touch.m_last;
			const float        there = away_at( demo.m_runner_moments, last, runner.m_position );

			return std::none_of( demo.m_runner_moments.begin( ), demo.m_runner_moments.end( ),
			                     [ & ]( const demos::track_moment_t& one ) {
				                     return one.m_tick < last && apart( one.m_position, runner.m_position ) < there;
			                     } );
		}

		// where they are on the run's way from one tick to another: on from where they
		// were, not to another part of it that is as near.
		void go_along( const replay_demo_t& demo, const player_state_t& runner, std::int32_t first, std::int32_t last,
		               tie_state_t& state ) noexcept {
			if( state.m_along >= 0 ) {
				first = state.m_along;
				last  = std::min( state.m_along + along_ahead, last );
			}

			state.m_along = along( demo.m_runner_moments, first, last, runner.m_position );
		}
	}

	void follow_tie( const replay_demo_t& demo, const tie_t& tie, const player_state_t& runner, bool touching,
	                 tie_state_t& state ) noexcept {
		// do they touch it?
		const touch_t& touch = tie.m_touch;
		state.m_trips += touching && touch.m_kind == thing_kind_t::portals;
		state.m_starts += touching && !state.m_touching;
		state.m_touching = touching;
		state.m_touched  = state.m_touched || touching;

		if( !runner.m_known )
			return;

		// or did they go on without it?
		state.m_over = state.m_over || ( !touching && did_without( demo, tie, runner ) );

		// how far along are they?
		if( tie.m_kind == tie_kind_t::keep && touching && state.m_along < tie.m_block )
			go_along( demo, runner, touch.m_first, tie.m_block, state );

		if( tie.m_kind != tie_kind_t::sync )
			return;

		if( state.m_along >= 0 || took_off( demo, tie, runner ) || made_it_early( demo, tie, runner ) )
			go_along( demo, runner, tie.m_takeoff, touch.m_first, state );

		// back at the takeoff, or never off it.
		if( runner.m_grounded && state.m_along >= 0 &&
		    away_at( demo.m_runner_moments, tie.m_takeoff, runner.m_position ) <=
		        away_at( demo.m_runner_moments, state.m_along, runner.m_position ) )
			state.m_along = none;
	}

	bool tie_holds( const replay_demo_t& demo, const tie_t& tie, const player_state_t& runner, std::int32_t tick,
	                std::int32_t behind, const tie_state_t& state ) noexcept {
		if( state.m_over || tick < tie.m_block || tick > last_held( tie ) )
			return false;

		const std::vector< demos::track_moment_t >& moments = demo.m_runner_moments;
		const touch_t&                              touch   = tie.m_touch;
		const std::int32_t                          now     = tick - behind;

		switch( tie.m_kind ) {
		case tie_kind_t::keep:
			if( !state.m_touched || state.m_again || state.m_trips < tie.m_uses )
				return true;

			// off it they are done with it, and what they took is theirs.
			if( !state.m_touching || touch.m_kind == thing_kind_t::object )
				return false;

			// still at it, and the run's was no more.
			if( touch.m_kind != thing_kind_t::portals && touch.m_last <= now )
				return true;

			// the run's was too: until they are as far.
			return state.m_along < known_at( moments, now );

		case tie_kind_t::sync:
			// at rest off the ground the two hang there: how far along the runner is their place doesn't say.
			if( rests_at( demo, tick ) || state.m_touched )
				return false;

			// in the run's flight, until they are as far; before it, until they are there.
			if( now > tie.m_takeoff )
				return known_at( moments, now ) > state.m_along;

			return !in_time( moments, known_at( moments, now ), touch.m_first, 1, runner );

		case tie_kind_t::ready:
			return !in_time( moments, now, touch.m_last, tie.m_slack, runner );

		case tie_kind_t::beside:
			if( !runner.m_known )
				return true;

			return !in_time( moments, known_at( moments, now ), touch.m_last, 1, runner ) &&
			       !stands_against( demo, tick, runner ) && !went_past( demo, tie, runner );
		}

		return false;
	}

	std::int32_t standing_tie( const replay_demo_t& demo, const player_state_t& runner, std::int32_t tick,
	                           std::int32_t behind, const std::vector< tie_state_t >& states ) noexcept {
		if( !on_ground_at( demo, tick ) )
			return none;

		const std::size_t count = std::min( demo.m_ties.size( ), states.size( ) );

		for( std::size_t index = 0; index < count; ++index ) {
			if( tie_holds( demo, demo.m_ties[ index ], runner, tick, behind, states[ index ] ) )
				return static_cast< std::int32_t >( index );
		}

		return none;
	}

	// -- the names --

	const char* thing_kind_name( thing_kind_t kind ) noexcept {
		switch( kind ) {
		case thing_kind_t::portals:
			return "portals";
		case thing_kind_t::bridge:
			return "bridge";
		case thing_kind_t::funnel:
			return "funnel";
		case thing_kind_t::gate:
			return "gate";
		case thing_kind_t::body:
			return "body";
		case thing_kind_t::object:
			return "object";
		}

		return "?";
	}

	const char* tie_kind_name( tie_kind_t kind ) noexcept {
		switch( kind ) {
		case tie_kind_t::keep:
			return "keep";
		case tie_kind_t::sync:
			return "sync";
		case tie_kind_t::ready:
			return "ready";
		case tie_kind_t::beside:
			return "beside";
		}

		return "?";
	}
}
