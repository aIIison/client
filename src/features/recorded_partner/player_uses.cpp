#include "player_uses.h"

#include "replay.h"

#include "console.h"
#include "live_read.h"
#include "runner_touches.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <limits>

// the partner goes back in its run for a player who needs another try with something it made
// (docs/recorded_partner.md, "The player's next try").
namespace p2sr::recorded_partner {
	// -- in the run --

	namespace {
		// a dropper lets its object go this many ticks after the press at most.
		constexpr std::int32_t drops_within{ 120 };

		// an object of the run's last fall out of a dropper before a tick; null for none.
		const partner_fall_t* dropped_before( const replay_demo_t& demo, std::int32_t entity, std::int32_t until ) noexcept {
			const partner_fall_t* last = nullptr;

			for( const partner_fall_t& fall : demo.m_falls ) {
				if( fall.m_entity == entity && !fall.m_lay && !fall.m_path.empty( ) && fall.m_path.front( ).m_tick < until )
					last = &fall;
			}

			return last;
		}

		// the partner's press that set it falling at a tick; -1 when it wasn't its.
		std::int32_t given_at( const replay_demo_t& demo, std::int32_t fell ) noexcept {

			// the last press before that, unless the runner was at another since. a dropper moves like a button too.
			const partner_outcome_t* press = nullptr;

			for( const partner_outcome_t& outcome : demo.m_outcomes ) {
				const bool presses = outcome.m_kind == outcome_kind_t::press || outcome.m_kind == outcome_kind_t::use;

				if( presses && outcome.m_tick <= fell && outcome.m_tick >= fell - drops_within )
					press = &outcome;
			}

			if( !press )
				return none;

			const bool theirs = std::any_of(
			    demo.m_presses.begin( ), demo.m_presses.end( ), [ & ]( const demos::press_change_t& change ) {
				    return change.m_down && change.m_entity != press->m_entity && change.m_tick > press->m_tick &&
				           change.m_tick <= fell &&
				           away_at( demo.m_runner_moments, change.m_tick, change.m_position ) <= ready_reach;
			    } );

			return theirs ? none : press->m_tick;
		}

		// the tick an object of the run was no more; the largest one when it stayed.
		std::int32_t ended_at( const replay_demo_t& demo, const touch_t& touch ) noexcept {
			for( const demos::object_place_t& one : demo.m_objects ) {
				if( one.m_entity == touch.m_entity && one.m_event == demos::object_event_t::gone &&
				    one.m_place.m_tick > touch.m_first )
					return one.m_place.m_tick;
			}

			return ( std::numeric_limits< std::int32_t >::max )( );
		}
	}

	void add_given( const replay_demo_t& demo, std::vector< touch_t >& touches ) {
		for( const demos::taken_t& taken : demo.m_taken ) {
			const auto same = [ & ]( const touch_t& touch ) {
				return touch.m_kind == thing_kind_t::object && touch.m_entity == taken.m_entity && touch.m_first <= taken.m_tick;
			};

			// out of the partner's hands, or taken before.
			if( std::any_of( touches.begin( ), touches.end( ), same ) )
				continue;

			const partner_fall_t* const fall = dropped_before( demo, taken.m_entity, taken.m_tick );

			if( !fall )
				continue;

			touch_t one{ };
			one.m_kind   = thing_kind_t::object;
			one.m_given  = true;
			one.m_first  = taken.m_tick;
			one.m_last   = taken.m_tick;
			one.m_made   = given_at( demo, fall->m_path.front( ).m_tick );
			one.m_timed  = fall->m_path.back( ).m_tick >= taken.m_tick - max_step;
			one.m_end    = one.m_timed ? taken.m_tick + 1 : none;
			one.m_entity = taken.m_entity;

			if( one.m_made >= 0 && runner_place( demo.m_runner_moments, taken.m_tick, one.m_place ) )
				touches.push_back( one );
		}
	}

	void find_uses( replay_demo_t& demo, const std::vector< touch_t >& touches,
	                const std::vector< bool >& runner_stands ) {
		demo.m_uses.clear( );

		if( demo.m_runner_moments.empty( ) )
			return;

		const std::int32_t first = std::max( demo.m_run_start, demo.m_runner_moments.front( ).m_tick );
		const std::int32_t last  = demo.m_runner_moments.back( ).m_tick;

		// the runner's own pair has no act of the partner's that made it.
		for( const touch_t& touch : touches ) {
			if( touch.m_made < 0 )
				continue;

			std::int32_t landing = touch.m_last + 1;

			while( landing < last && !on_ground_at( runner_stands, landing ) )
				++landing;

			demo.m_uses.push_back( { touch, first, std::min( landing, last ) } );
		}

		std::stable_sort( demo.m_uses.begin( ), demo.m_uses.end( ), []( const use_t& left, const use_t& right ) {
			return left.m_touch.m_first < right.m_touch.m_first;
		} );

		// each begins where they had landed from one before it.
		for( use_t& use : demo.m_uses ) {
			for( const use_t& before : demo.m_uses ) {
				if( before.m_landing <= use.m_touch.m_first && before.m_landing < use.m_landing )
					use.m_from = std::max( use.m_from, before.m_landing );
			}
		}
	}

	std::int32_t next_use( const replay_demo_t& demo, std::int32_t used_to ) noexcept {
		for( std::size_t index = 0; index < demo.m_uses.size( ); ++index ) {
			if( demo.m_uses[ index ].m_touch.m_first > used_to )
				return static_cast< std::int32_t >( index );
		}

		return none;
	}

	std::int32_t done_by( const replay_demo_t& demo, std::int32_t tick ) noexcept {
		std::int32_t done = none;

		for( const use_t& use : demo.m_uses ) {
			if( use.m_landing <= tick )
				done = std::max( done, use.m_touch.m_first );
		}

		return done;
	}

	// -- how far our runner is --

	namespace {
		// the first and the last tick the run's runner was near a place; -1 never.
		struct near_ticks_t {
			std::int32_t m_first{ -1 };
			std::int32_t m_last{ -1 };
		};

		near_ticks_t near_ticks( const replay_demo_t& demo, const vector_t& place ) noexcept {
			near_ticks_t found{ };

			for( const demos::track_moment_t& moment : demo.m_runner_moments ) {
				if( apart( moment.m_position, place ) > ready_reach )
					continue;

				found.m_first = found.m_first < 0 ? moment.m_tick : found.m_first;
				found.m_last  = moment.m_tick;
			}

			return found;
		}

		// they stand where the run's had just landed, and not under it.
		bool landed( const replay_demo_t& demo, std::int32_t landing, const vector_t& place ) noexcept {
			return std::any_of( demo.m_runner_moments.begin( ), demo.m_runner_moments.end( ),
			                    [ & ]( const demos::track_moment_t& moment ) {
				                    return moment.m_tick >= landing && moment.m_tick <= landing + landing_ticks &&
				                           apart( moment.m_position, place ) <= ready_reach &&
				                           place.m_z >= moment.m_position.m_z - landing_climb;
			                    } );
		}

		// the last one that shares a use's landing: its first tick, and the last tick of any of them.
		struct landing_uses_t {
			std::int32_t m_first;
			std::int32_t m_last;
		};

		landing_uses_t uses_of_landing( const replay_demo_t& demo, const use_t& one ) noexcept {
			landing_uses_t found{ one.m_touch.m_first, one.m_touch.m_last };

			for( const use_t& use : demo.m_uses ) {
				if( use.m_landing != one.m_landing )
					continue;

				found.m_first = std::max( found.m_first, use.m_touch.m_first );
				found.m_last  = std::max( found.m_last, use.m_touch.m_last );
			}

			return found;
		}

		// what is known of the next use is about another one now.
		void set_used_to( next_try_t& next, std::int32_t used_to ) noexcept {
			next.m_used_to  = used_to;
			next.m_touching = false;
			next.m_touched  = false;
			next.m_sign     = none;
			next.m_since    = none;
			next.m_tries    = 0;
		}

		// the last use the run's runner had begun by a tick; -1 for none.
		std::int32_t begun_by( const replay_demo_t& demo, std::int32_t tick ) noexcept {
			std::int32_t begun = none;

			for( const use_t& use : demo.m_uses ) {
				if( use.m_touch.m_first <= tick )
					begun = std::max( begun, use.m_touch.m_first );
			}

			return begun;
		}

		// the last use ours has begun: of the next ones too, once they touched them.
		std::int32_t begun( const replay_demo_t& demo, const next_try_t& next ) noexcept {
			const std::int32_t index = next.m_touched ? next_use( demo, next.m_used_to ) : none;

			return index < 0 ? next.m_used_to
			                 : uses_of_landing( demo, demo.m_uses[ static_cast< std::size_t >( index ) ] ).m_first;
		}

		constexpr std::int32_t never{ -2 };

		bool back_there( const replay_demo_t& demo, std::int32_t death, const vector_t& place ) noexcept {
			return std::any_of( demo.m_runner_moments.begin( ), demo.m_runner_moments.end( ),
			                    [ & ]( const demos::track_moment_t& moment ) {
				                    return moment.m_tick > death && moment.m_tick <= death + respawn_most &&
				                           apart( moment.m_position, place ) <= ready_reach;
			                    } );
		}

		// the run's runner came back there from a death of their own, with no more behind them than ours: the last use
		// they had begun by it, or -1 for none; never when they didn't.
		std::int32_t died_there( const replay_demo_t& demo, const vector_t& place, std::int32_t most ) noexcept {
			std::int32_t found = never;

			for( const std::int32_t death : demo.m_runner_deaths ) {
				const std::int32_t done = begun_by( demo, death );

				if( done <= most && back_there( demo, death, place ) )
					found = std::max( found, done );
			}

			return found;
		}

		// how often the run's runner had touched a thing by one of its touches.
		std::int32_t touches_until( const replay_demo_t& demo, const touch_t& touch ) noexcept {
			const auto count = std::count_if( demo.m_uses.begin( ), demo.m_uses.end( ), [ & ]( const use_t& use ) {
				return use.m_touch.m_first <= touch.m_first && same_thing( use.m_touch, touch );
			} );

			return static_cast< std::int32_t >( count );
		}
	}

	void follow_uses( const replay_demo_t& demo, const player_state_t& runner, std::int32_t track,
	                  next_try_t& next ) noexcept {
		const vector_t&    place = runner.m_position;
		const near_ticks_t at    = near_ticks( demo, place );

		if( !runner.m_grounded || at.m_first < 0 )
			return;

		// the run had them all behind it whenever it was here.
		std::int32_t       done  = std::max( next.m_used_to, done_by( demo, at.m_first ) );
		const std::int32_t index = next_use( demo, next.m_used_to );

		// or they landed from the next one, or got there without it.
		if( index >= 0 ) {
			const use_t&         use    = demo.m_uses[ static_cast< std::size_t >( index ) ];
			const landing_uses_t shared = uses_of_landing( demo, use );
			const bool           by_it  = next.m_touched || at.m_first > shared.m_last;

			if( by_it && landed( demo, use.m_landing, place ) )
				done = std::max( done, shared.m_first );
		}

		// but the run never came back here after those.
		const std::int32_t most = done_by( demo, at.m_last );

		if( most < next.m_used_to ) {
			set_used_to( next, most );
			next.m_lost = track;
		}
		else if( std::min( done, most ) > next.m_used_to )
			set_used_to( next, std::min( done, most ) );
	}

	namespace {
		bool before_use( const replay_demo_t& demo, const use_t& use, const player_state_t& runner ) noexcept {
			return was_near( demo.m_runner_moments, use.m_from, use.m_touch.m_first, runner.m_position, ready_reach );
		}
	}

	void drop_given( const replay_demo_t& demo, std::int32_t entity, std::int32_t ours, next_try_t& next ) noexcept {
		for( const use_t& use : demo.m_uses ) {
			if( !use.m_touch.m_given || use.m_touch.m_entity != entity )
				continue;

			next.m_object = ours;
			next.m_given  = use.m_touch.m_made;
			next.m_gone   = false;
		}
	}

	bool not_caught( const touch_t& touch, std::int32_t track, const vector_t& place ) noexcept {
		return touch.m_timed && track > touch.m_first && apart( place, touch.m_place ) > own_reach;
	}

	void take_given( const replay_demo_t& demo, const player_state_t& runner, std::int32_t ours,
	                 next_try_t& next ) noexcept {
		if( ours == next.m_object )
			return;

		next.m_object = ours;
		next.m_given  = none;
		next.m_gone   = false;

		for( const use_t& use : demo.m_uses ) {
			if( use.m_touch.m_given && before_use( demo, use, runner ) )
				next.m_given = use.m_touch.m_made;
		}
	}

	void follow_gone( const replay_demo_t& demo, const player_state_t& runner, std::int32_t track,
	                  next_try_t& next ) noexcept {
		std::int32_t before = none;

		for( const use_t& use : demo.m_uses ) {
			const touch_t& touch = use.m_touch;

			if( !touch.m_given || touch.m_made != next.m_given ) {
				before = touch.m_first;
				continue;
			}

			const bool past = next.m_used_to >= touch.m_first || next.m_touched;

			if( past && waits_for( demo, use, runner ) &&
			    near_ticks( demo, runner.m_position ).m_last < ended_at( demo, touch ) ) {
				set_used_to( next, before );
				next.m_lost = track;
			}

			return;
		}
	}

	// the earliest time the run was there: one that is too early costs nothing, as only the next use that is gone counts.
	void follow_respawn( const replay_demo_t& demo, const vector_t& place, std::int32_t track,
	                     next_try_t& next ) noexcept {
		const near_ticks_t at    = near_ticks( demo, place );
		const std::int32_t first = at.m_first < 0 ? none : done_by( demo, at.m_first );
		const std::int32_t had   = begun( demo, next );
		const std::int32_t died  = died_there( demo, place, had );

		// a death as in the run costs them nothing.
		const bool as_run = died == had;
		set_used_to( next, std::max( first, died ) );

		if( !as_run )
			next.m_lost = track;
	}

	void follow_wait( const player_state_t& runner, next_try_t& next ) noexcept {
		next.m_uses_it = next.m_touching || ( next.m_uses_it && !runner.m_grounded );

		if( runner.m_grounded ) {
			next.m_waits_at = runner.m_position;
			return;
		}

		if( apart( runner.m_position, next.m_waits_at ) <= ready_reach )
			return;

		next.m_waits_at = runner.m_position;
		next.m_since    = none;
	}

	bool waits_for( const replay_demo_t& demo, const use_t& use, const player_state_t& runner ) noexcept {
		return runner.m_grounded && before_use( demo, use, runner );
	}

	// where it is in doubt whether they still need it they are off that way, and the partner goes.
	bool uses_again( const replay_demo_t& demo, const next_try_t& next, const tie_t& tie, const tie_state_t& state,
	                 const player_state_t& runner ) noexcept {
		const touch_t&     touch = tie.m_touch;
		const std::int32_t index = next_use( demo, next.m_used_to );

		if( index < 0 || tie.m_kind != tie_kind_t::keep || !state.m_touched )
			return false;

		// is it the next one?
		const use_t& use = demo.m_uses[ static_cast< std::size_t >( index ) ];

		if( use.m_touch.m_first == touch.m_first && use.m_touch.m_kind == touch.m_kind )
			return !next.m_touched && waits_for( demo, use, runner );

		// or one after it, past a landing? a pair counts its trips itself.
		if( use.m_landing > touch.m_first || touch.m_kind == thing_kind_t::portals )
			return false;

		return state.m_starts < touches_until( demo, touch ) &&
		       was_near( demo.m_runner_moments, use.m_from, touch.m_first, runner.m_position, ready_reach );
	}

	void keep_signs_before( next_try_t& next, std::int32_t tick ) noexcept {
		next.m_sign = std::min( next.m_sign, tick - 1 );
		next.m_lost = std::min( next.m_lost, tick - 1 );

		// its press gives them another.
		if( next.m_given >= tick ) {
			next.m_object = none;
			next.m_given  = none;
			next.m_gone   = false;
		}
	}

	std::int32_t need_ticks( const next_try_t& next, std::int32_t made ) noexcept {
		if( std::max( next.m_sign, next.m_lost ) >= made )
			return need_tried;

		return next.m_tries < player_tries ? need_waited : need_rested;
	}

	// -- each server tick --

	void Replay::respawned( std::int32_t slot ) noexcept {
		// as the level starts, or a savestate is loaded, nobody died.
		if( slot == 1 - m_slot && m_last_tick >= 0 && recovers( ) )
			m_recovery.m_next.m_respawned = true;
	}

	void Replay::watch_uses( std::int32_t server_tick ) {
		next_try_t& next = m_recovery.m_next;

		if( !recovers( ) || m_demo.m_uses.empty( ) || !m_watched.m_known )
			return;

		if( next.m_respawned ) {
			next.m_respawned = false;
			follow_respawn( m_demo, m_watched.m_position, whole_tick( ), next );
			console_detail( "[p2sr] %s: the runner is back from a death, done with its things up to run tick %d\n",
			                m_name, next.m_used_to );
		}

		watch_next_use( server_tick );
		follow_wait( m_watched, next );

		// how far are they?
		if( !m_watched.m_grounded || ( next.m_looked >= 0 && server_tick - next.m_looked < uses_every ) )
			return;

		const std::int32_t before = next.m_used_to;
		next.m_looked             = server_tick;
		follow_uses( m_demo, m_watched, whole_tick( ), next );

		if( next.m_gone )
			follow_gone( m_demo, m_watched, whole_tick( ), next );

		if( next.m_used_to != before )
			console_detail( "[p2sr] %s: the runner is done with its things up to run tick %d, not %d (server tick %d)\n",
			                m_name, next.m_used_to, before, server_tick );
	}

	// do they touch what they use next? each time is another try.
	void Replay::watch_next_use( std::int32_t server_tick ) {
		next_try_t&        next  = m_recovery.m_next;
		const std::int32_t index = next_use( m_demo, next.m_used_to );
		const std::int32_t ran   = std::max( server_tick - m_track_tick, 1 );
		bool               now   = false;

		if( index < 0 )
			return;

		const std::int32_t landing = m_demo.m_uses[ static_cast< std::size_t >( index ) ].m_landing;

		for( std::size_t at = static_cast< std::size_t >( index ); at < m_demo.m_uses.size( ) && !now; ++at ) {
			const use_t& use = m_demo.m_uses[ at ];

			now = use.m_landing == landing && use.m_touch.m_made <= whole_tick( ) &&
			      touches( use.m_touch, next.m_touching, ran );
		}

		if( now && !next.m_touching ) {
			next.m_touched = true;
			next.m_sign    = whole_tick( );
			next.m_tries   = 0;
		}

		next.m_touching = now;
	}

	// -- is it there? --

	namespace {
		// the tick of its track the partner stands at, and where.
		struct stand_at_t {
			std::int32_t m_tick;
			vector_t     m_at;
		};

		// at rest, on its way for them where it left, else on its track.
		stand_at_t stands_at( const way_back_t& way, const stand_at_t& on_track ) noexcept {
			if( way.m_phase == way_phase_t::rests )
				return { way.m_target, way.m_at };

			return way.m_use >= 0 ? stand_at_t{ way.m_left_tick, way.m_left } : on_track;
		}
	}

	// one that can't be read counts as there: the partner never goes back for that.
	bool Replay::use_there( std::size_t index ) {
		const touch_t& touch = m_demo.m_uses[ index ].m_touch;

		switch( touch.m_kind ) {
		case thing_kind_t::portals:
		case thing_kind_t::bridge:
		case thing_kind_t::funnel:
			return pair_there( touch );

		// one it still keeps for them is as it was made.
		case thing_kind_t::gate: {
			const demos::gate_t& gate = touch.m_gates[ 0 ];
			std::int64_t         value{ };

			return still_kept( touch ) ||
			       !read_field( m_sources, m_game.m_use_live[ index ].m_index, field_name( gate.m_prop ), value ) ||
			       opens_with( gate, value );
		}
		case thing_kind_t::body: {
			const stand_at_t stand = stands_at( m_way, { whole_tick( ), m_player_at } );
			const bool       stays = touch.m_end < 0 || stand.m_tick < touch.m_end;

			const bool there = stays && apart( stand.m_at, touch.m_place ) <= hull_half;

			return there || still_kept( touch );
		}
		case thing_kind_t::object: {
			server_entity_t found{ };

			// up to when they took it, it is on its way or lies there.
			if( touch.m_given )
				return !m_recovery.m_next.m_gone || touch.m_made != m_recovery.m_next.m_given;

			return !m_sources.m_entity ||
			       ( read_entity( m_sources, our_object( touch.m_entity ), found ) && carriable( found.m_class ) );
		}
		}

		return true;
	}

	// its pair, or one that stands a little beside the run's.
	bool Replay::pair_there( const touch_t& touch ) {
		const demos::gate_t& entry = touch.m_gates[ 0 ];
		const demos::gate_t& exit  = touch.m_gates[ 1 ];
		vector_t             in{ };
		vector_t             out{ };

		if( !entry.m_name[ 0 ] || !exit.m_name[ 0 ] || portals_serve( m_slot, entry, exit ) )
			return true;

		return portals_shift( m_slot, entry, exit, in, out ) &&
		       std::max( apart( in, { } ), apart( out, { } ) ) <= portal_reach;
	}

	// a tie about it still holds the partner before the act that ends it, or will.
	bool Replay::still_kept( const touch_t& touch ) const noexcept {
		for( std::size_t index = 0; index < m_demo.m_ties.size( ); ++index ) {
			const tie_t&       tie   = m_demo.m_ties[ index ];
			const tie_state_t& state = m_tie_states[ index ];
			const bool         about = tie.m_touch.m_kind == touch.m_kind && tie.m_touch.m_first == touch.m_first;

			const bool open = !state.m_over && ( !state.m_touched || state.m_again );

			if( about && open && whole_tick( ) <= last_held( tie ) )
				return true;
		}

		return false;
	}

	// the first one that is gone of a use and those that share its landing, of what the run had made by a tick; -1 none.
	std::int32_t Replay::gone_use( std::int32_t first, std::int32_t made_by ) {
		const std::int32_t landing = m_demo.m_uses[ static_cast< std::size_t >( first ) ].m_landing;

		for( std::size_t index = static_cast< std::size_t >( first ); index < m_demo.m_uses.size( ); ++index ) {
			const use_t& use = m_demo.m_uses[ index ];

			if( use.m_landing == landing && use.m_touch.m_made <= made_by && !use_there( index ) )
				return static_cast< std::int32_t >( index );
		}

		return none;
	}

	// -- when it goes back for them --

	// it may leave its run here: it finishes the step it is in and a carry, but where it stands it may stand for good, also
	// just before an act. what it holds then lies at its feet: it is put there for the pickup, or taken up as it turns back.
	bool Replay::can_leave( ) const noexcept {
		const std::int32_t tick = whole_tick( );

		if( m_ended || m_way.m_phase == way_phase_t::rests )
			return true;

		if( dead_at( m_demo, tick ) )
			return false;

		if( m_rate <= 0.0 )
			return on_ground_at( m_demo, tick );

		// one whose object is lost carries nothing.
		const bool carries = std::any_of(
		    m_demo.m_held.begin( ), m_demo.m_held.end( ),
		    [ & ]( const partner_held_t& held ) { return held.m_from <= tick && tick <= held.m_to && held.m_ours != -1; } );

		if( carries )
			return false;

		const bool acts = std::any_of( m_demo.m_acts.begin( ), m_demo.m_acts.end( ), [ & ]( std::int32_t act ) {
			return act >= tick && act <= tick + act_ahead;
		} );

		return on_floor( m_demo, tick ) && !acts;
	}

	// they stand on it, or on or in what comes out of its pair.
	bool Replay::on_its_things( ) {
		const std::int32_t ground = handle_of( 2 - m_slot, touch_field( thing_kind_t::bridge ) );

		return ground == m_slot + 1 || ( ground >= 0 && from_pair( ground, m_slot ) ) || in_funnel( m_slot );
	}

	// what is gone of a use they wait for; -1 for none.
	std::int32_t Replay::missed_use( std::int32_t use ) {
		const bool waits = use >= 0 && m_watched.m_known &&
		                   before_use( m_demo, m_demo.m_uses[ static_cast< std::size_t >( use ) ], m_watched );

		return waits && !m_recovery.m_next.m_uses_it && !on_its_things( ) ? gone_use( use, whole_tick( ) ) : none;
	}

	// the use they need another try with, once they have needed it for long enough; -1 for none.
	std::int32_t Replay::needed_use( std::int32_t server_tick ) {
		next_try_t&        next = m_recovery.m_next;
		const std::int32_t use  = next_use( m_demo, next.m_used_to );
		const std::int32_t gone = missed_use( use );

		if( gone < 0 ) {
			next.m_since = none;
			return none;
		}

		if( next.m_since < 0 )
			next.m_since = server_tick;

		const std::int32_t made = m_demo.m_uses[ static_cast< std::size_t >( gone ) ].m_touch.m_made;

		const bool long_enough = server_tick - next.m_since + 1 >= need_ticks( next, made );

		// a runner's robot hops and acts nearly all the time, so its step only says when it leaves, not since when they
		// need it.
		return long_enough && can_leave( ) ? use : none;
	}

	// the act of the run that made a thing of its: its shot of the first portal that isn't up now.
	std::int32_t Replay::made_by( const touch_t& touch ) {
		const bool of_pair = touch.m_kind == thing_kind_t::portals || touch.m_kind == thing_kind_t::bridge ||
		                     touch.m_kind == thing_kind_t::funnel;

		if( !of_pair )
			return touch.m_made;

		std::int32_t act = touch.m_made;

		for( const demos::gate_t& gate : touch.m_gates ) {
			if( own_portal_gone( gate ) )
				act = std::min( act, shot_act( m_demo, gate, gate.m_open ) );
		}

		return act;
	}

	// the tick it goes back to for a use: a little before what made all that is gone of it. -1 when it can't.
	std::int32_t Replay::player_target( std::int32_t first ) {
		const std::int32_t landing = m_demo.m_uses[ static_cast< std::size_t >( first ) ].m_landing;
		std::int32_t       act     = ( std::numeric_limits< std::int32_t >::max )( );

		for( std::size_t index = static_cast< std::size_t >( first ); index < m_demo.m_uses.size( ); ++index ) {
			const use_t& use = m_demo.m_uses[ index ];

			if( use.m_landing == landing && use.m_touch.m_made <= whole_tick( ) && !use_there( index ) )
				act = std::min( act, made_by( use.m_touch ) );
		}

		// all of it is back.
		if( act > whole_tick( ) )
			return none;

		// also past a death of its own: they may need what it made before that.
		const std::int32_t target = find_target( whole_tick( ), act - use_lead, first_floor( m_demo, act - use_lead ) );

		return target <= act ? target : none;
	}

	// false when the game refuses to hold it.
	bool Replay::go_for_player( std::int32_t server_tick, const vector_t& at ) {
		const std::int32_t use    = needed_use( server_tick );
		const std::int32_t target = use >= 0 ? player_target( use ) : none;

		// one it can't make again is asked for anew later.
		if( target < 0 ) {
			m_recovery.m_next.m_since = use >= 0 ? none : m_recovery.m_next.m_since;
			return catch_up( server_tick, at );
		}

		const touch_t& touch = m_demo.m_uses[ static_cast< std::size_t >( use ) ].m_touch;
		console_detail( "[p2sr] %s: goes back for the runner's next try with its %s at run tick %d, from track tick %d "
		                "for track tick %d (server tick %d)\n",
		                m_name, thing_kind_name( touch.m_kind ), touch.m_first, whole_tick( ), target, server_tick );

		// where it is now it comes back to, when they make it after all.
		m_way.m_left_tick = m_way.m_phase == way_phase_t::rests ? m_way.m_target : whole_tick( );
		m_way.m_left      = at;
		m_way.m_use       = use;
		m_way.m_target    = target;
		m_way.m_moves     = 0;
		m_way.m_to_rest   = false;

		// nothing of its run would put it back there after that's end.
		m_recovery.m_off_end = m_ended;
		m_recovery.m_end_at  = at;

		++m_way_counts.m_set_off;
		++m_way_counts.m_for_player;
		m_recovery.m_next.m_since = none;
		m_blocked_link            = -1;
		m_placed_known            = false;

		// at rest it has a view already.
		if( m_fell == body_reason_t::none && m_way.m_phase == way_phase_t::none )
			hold_view( );

		m_way.m_left_view = m_view.m_idle_now;

		return begin_way( server_tick, at );
	}

	// -- they make it after all --

	bool Replay::made_it( ) {
		const touch_t& touch = m_demo.m_uses[ static_cast< std::size_t >( m_way.m_use ) ].m_touch;

		return m_recovery.m_next.m_used_to >= touch.m_first || gone_use( m_way.m_use, whole_tick( ) ) < 0;
	}

	// it gets back to the place it left, and nothing of its run comes again. false when the game refuses that.
	bool Replay::turn_back( std::int32_t server_tick ) {
		console_detail( "[p2sr] %s: the runner makes it without it, so it goes back to track tick %d (server tick %d)\n",
		                m_name, m_way.m_left_tick, server_tick );

		m_way.m_use       = none;
		m_way.m_turned    = true;
		m_way.m_target    = m_way.m_left_tick;
		const bool unseen = m_way.m_phase == way_phase_t::unseen || m_way.m_phase == way_phase_t::waits;

		if( on_foot( m_way.m_phase ) ) {
			walk_back( server_tick );
			return true;
		}

		if( unseen )
			return arrive( server_tick );

		// it hasn't left yet, or is seen there already.
		if( m_way.m_phase == way_phase_t::fades_in ) {
			start_phase( way_phase_t::fades_out, server_tick );
			show( false );
		}

		return true;
	}

	// it is there again: one that rested rests on, else its run goes on from where it stood.
	void Replay::go_on( std::int32_t server_tick ) {
		take_up_object( m_way.m_left_tick, m_way.m_at, m_way.m_left_view );

		if( m_fell != body_reason_t::none || m_way.m_redo >= 0 ) {
			m_way.m_turned  = false;
			m_way.m_to_rest = true;
			be_there( server_tick );
			return;
		}

		leave_way( );
		set_stand( body_reason_t::none, server_tick );
		m_recovery.m_off_end = false;

		m_asked  = -1.0;
		m_jumped = true;
	}

	// -- they made it after it went back --

	// something they have yet to use stands again, and its run ends that before the tick it left.
	bool Replay::still_theirs( ) {
		const std::int32_t now   = whole_tick( );
		const std::int32_t first = next_use( m_demo, m_recovery.m_next.m_used_to );

		if( first < 0 )
			return false;

		for( std::size_t index = static_cast< std::size_t >( first ); index < m_demo.m_uses.size( ); ++index ) {
			const touch_t& touch = m_demo.m_uses[ index ].m_touch;
			const bool     ends  = touch.m_end > now && touch.m_end <= m_recovery.m_left_tick;

			if( touch.m_made <= now && ends && use_there( index ) )
				return true;
		}

		return false;
	}

	// it stands, or rests, for a thing of our game's, and the runner is done with what it went back for and needs nothing
	// else of its run before the tick it left. one who is only late isn't done with it.
	bool Replay::stands_for_nobody( ) {
		const bool rests  = m_way.m_phase == way_phase_t::rests;
		const bool stands = m_rate <= 0.0 && m_stand != body_reason_t::aside && stand_tie( ) < 0;

		if( ( !rests && !stands ) || m_recovery.m_next.m_used_to < m_recovery.m_left_use )
			return false;

		const std::int32_t use = next_use( m_demo, m_recovery.m_next.m_used_to );

		return use < 0 || ( gone_use( use, m_recovery.m_left_tick ) < 0 && !still_theirs( ) );
	}

	namespace {
		// it is the portal of its that an outcome of the run placed.
		bool placed_by( const demos::gate_t& gate, const partner_outcome_t& outcome, std::int32_t owner ) noexcept {
			return gate.m_kind == demos::gate_kind_t::portal && gate.m_owner == owner &&
			       gate.m_portal == outcome.m_portal && gate.m_open == outcome.m_tick;
		}
	}

	bool lasted( const replay_demo_t& demo, const partner_outcome_t& outcome, std::int32_t tick ) noexcept {
		if( outcome.m_kind == outcome_kind_t::use ) {
			const std::int32_t up = came_up( demo.m_presses, outcome.m_entity, outcome.m_tick );

			return up < 0 || up > tick;
		}

		if( outcome.m_kind != outcome_kind_t::portal )
			return false;

		for( const demos::gate_t& gate : demo.m_gates ) {
			if( placed_by( gate, outcome, portal_owner( demo.m_robot ) ) )
				return gate.m_close < 0 || gate.m_close > tick;
		}

		return false;
	}

	// the run still had it where it left, and our game hasn't: a shot it made again took its portal from there, or a
	// timed button ran out. what it stands on or carries isn't asked for, as its body does that.
	bool Replay::lost( const partner_outcome_t& outcome ) {
		const button_rest_t* button = rest_of( outcome.m_entity );

		// one the game pressed for it stays down until it is let out.
		const bool stuck = outcome.m_kind == outcome_kind_t::release && button && button->m_forced;

		return ( stuck || lasted( m_demo, outcome, m_recovery.m_left_tick ) ) && !already_so( outcome );
	}

	// the tick it goes on to: where it left, or before the first act since here that it has to do again. with no place to
	// stand on before that, it is where it left too, and the act is done for it (leave_out).
	std::int32_t Replay::ahead_target( ) {
		const std::int32_t left = m_recovery.m_left_tick;

		// it left from a carry: the object is still to be picked up.
		for( const partner_held_t& held : m_demo.m_held ) {
			const bool to_come = whole_tick( ) <= held.m_wait_at && held.m_from <= left && left < held.m_to;

			if( to_come && !held.m_done )
				return held.m_wait_at;
		}

		for( const partner_outcome_t& outcome : m_demo.m_outcomes ) {
			if( outcome.m_tick <= whole_tick( ) || outcome.m_tick >= left || settled( outcome ) || !lost( outcome ) )
				continue;

			const std::int32_t target = find_target( left, outcome.m_tick - use_lead );

			if( target > whole_tick( ) )
				return target;

			break;
		}

		return find_target( left, left );
	}

	// back to about the tick it left for them. false when the game refuses to hold it.
	bool Replay::catch_up( std::int32_t server_tick, const vector_t& at ) {
		std::int32_t& since = m_recovery.m_idle_since;

		if( whole_tick( ) >= m_recovery.m_left_tick ) {
			m_recovery.m_left_tick = none;
			m_recovery.m_left_use  = none;
		}

		if( m_recovery.m_left_tick < 0 || !stands_for_nobody( ) ) {
			since = none;
			return true;
		}

		if( since < 0 )
			since = server_tick;

		if( server_tick - since + 1 < need_tried || !can_leave( ) )
			return true;

		since                     = none;
		const std::int32_t target = ahead_target( );

		if( target <= whole_tick( ) )
			return true;

		console_detail( "[p2sr] %s: the runner is done with what it came back for, so it goes on from track tick %d to "
		                "%d (server tick %d)\n",
		                m_name, whole_tick( ), target, server_tick );

		m_way.m_target  = target;
		m_way.m_moves   = 0;
		m_way.m_to_rest = false;
		m_way.m_turned  = false;
		m_way.m_ahead   = true;
		m_blocked_link  = -1;
		m_placed_known  = false;
		++m_way_counts.m_set_off;

		// at rest it has a view already.
		if( m_fell == body_reason_t::none && m_way.m_phase == way_phase_t::none )
			hold_view( );

		return begin_way( server_tick, at );
	}

	// what it doesn't do again up to a tick was done before it went back. what our game lost of that since is done for it.
	void Replay::leave_out( std::int32_t tick, std::int32_t server_tick ) {
		for( partner_outcome_t& outcome : m_demo.m_outcomes ) {
			if( outcome.m_tick >= tick || settled( outcome ) )
				continue;

			if( lost( outcome ) )
				deliver( outcome, server_tick );
			else
				land_done( outcome, server_tick );
		}

		for( press_pair_t& pair : m_pairs ) {
			if( pair.m_use < tick )
				pair.m_done = true;
		}
	}

	// -- after its run's end --

	follow_t Replay::after_end( std::int32_t server_tick, const vector_t& at ) {
		// its way from there was cut short, by a savestate's load or as it plays in Exact since.
		if( m_recovery.m_off_end ) {
			const vector_t still{ };
			m_recovery.m_off_end  = false;
			m_player_at           = m_recovery.m_end_at;
			m_runner_before_known = false;
			console_detail( "[p2sr] %s: is put back where its run had ended (server tick %d)\n", m_name, server_tick );

			return m_sources.m_teleport( m_sources.m_context, m_slot, &m_player_at, nullptr, &still ) ? follow_t::none
			                                                                                          : fail( );
		}

		// nobody watches the runner then: where they were is old by the time it does again.
		if( !recovers( ) ) {
			m_runner_before_known = false;
			return follow_t::none;
		}

		m_player_at = at;
		look_up_once( );
		watch_hands( );
		watch_uses( server_tick );
		keep_tick( server_tick );

		if( !go_for_player( server_tick, at ) )
			return fail( );

		return m_way.m_phase != way_phase_t::none || go_for_work( server_tick, at ) ? follow_t::none : fail( );
	}
}
