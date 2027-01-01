#include "runner_touches.h"

#include "player_size.h"
#include "replay.h"
#include "runner_way.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <iterator>

// where the run's runner went through, on, in or against what the partner made, or took
// what it held (docs/recorded_partner.md, "Ties").
namespace p2sr::recorded_partner {
	namespace {
		// a track's error, in units: deeper than this in a thing's box, it is inside it.
		constexpr float box_slack{ 2.0f };

		// defined with their things below.
		void portal_touches( touch_scan_t& scan );
		void carrier_touches( touch_scan_t& scan );
		void stands_on_partner( touch_scan_t& scan );
		void hits( touch_scan_t& scan );
		void gate_touches( touch_scan_t& scan, const demos::map_io_t& io );
		void object_touches( touch_scan_t& scan );
	}

	void find_touches( touch_scan_t& scan, const demos::map_io_t* io ) {
		portal_touches( scan );
		carrier_touches( scan );
		stands_on_partner( scan );
		hits( scan );

		if( io )
			gate_touches( scan, *io );

		object_touches( scan );
	}

	// -- one thing or two --

	namespace {
		bool same_gate( const demos::gate_t& one, const demos::gate_t& other ) noexcept {
			return one.m_entity == other.m_entity && one.m_open == other.m_open;
		}

		bool same_gates( const demos::gate_t& one, const demos::gate_t& two, const touch_t& other ) noexcept {
			return same_gate( one, other.m_gates[ 0 ] ) && same_gate( two, other.m_gates[ 1 ] );
		}

		// one is over before the other's thing is ended.
		bool overlap( const touch_t& one, const touch_t& other ) noexcept {
			const touch_t& earlier = one.m_first <= other.m_first ? one : other;
			return earlier.m_end < 0 || std::max( one.m_first, other.m_first ) < earlier.m_end;
		}
	}

	bool same_thing( const touch_t& one, const touch_t& other ) noexcept {
		if( one.m_kind != other.m_kind )
			return false;

		if( one.m_kind == thing_kind_t::body )
			return overlap( one, other );

		if( one.m_entity != other.m_entity || one.m_made != other.m_made )
			return false;

		// either way through the pair.
		return same_gates( one.m_gates[ 0 ], one.m_gates[ 1 ], other ) ||
		       same_gates( one.m_gates[ 1 ], one.m_gates[ 0 ], other );
	}

	namespace {
		// -- when the partner came, and went --

		// the first tick after tick the partner is more than hull_half from
		// where it was at it; -1 never.
		std::int32_t moved_away( const replay_demo_t& demo, std::int32_t tick, const vector_t& place ) noexcept {
			for( const demos::demo_moment_t& moment : demo.m_moments ) {
				if( moment.m_tick > tick && apart( moment.m_position, place ) > hull_half )
					return moment.m_tick;
			}

			return none;
		}

		// the first tick of its stay within hull_half of place at tick; -1 since
		// the start.
		std::int32_t arrived( const replay_demo_t& demo, std::int32_t tick, const vector_t& place ) noexcept {
			for( std::size_t index = demo.m_moments.size( ); index-- > 1; ) {
				const demos::demo_moment_t& before = demo.m_moments[ index - 1 ];

				if( before.m_tick < tick && apart( before.m_position, place ) > hull_half )
					return demo.m_moments[ index ].m_tick;
			}

			return none;
		}

		// -- making a touch --

		touch_t make_touch( const touch_scan_t& scan, thing_kind_t kind, std::int32_t first,
		                    std::int32_t last ) noexcept {
			touch_t one{ };
			one.m_kind   = kind;
			one.m_first  = first;
			one.m_last   = last;
			one.m_made   = none;
			one.m_end    = none;
			one.m_entity = none;

			// where was the partner?
			path_t at{ };
			path_at( scan.m_demo.m_moments, first, at );
			one.m_place = at.m_position;

			return one;
		}

		// the partner's portal that took one of the runner's down: placed on
		// it, on the tick it goes. null when something else did (its own next
		// shot, a fizzler).
		const demos::gate_t* placed_over( const touch_scan_t& scan, const demos::gate_t& gone ) noexcept {
			for( const demos::gate_t& gate : scan.m_demo.m_gates ) {
				if( gate.m_kind != demos::gate_kind_t::portal || gate.m_owner != scan.m_own )
					continue;

				if( gate.m_open == gone.m_close && serves( gone, gate.m_position ) )
					return &gate;
			}

			return nullptr;
		}

		// a pair of portals; without an entry there is none.
		struct pair_t {
			const demos::gate_t* m_entry;
			const demos::gate_t* m_exit;
		};

		// the pair a bridge or funnel out of a source portal came through; no source: none.
		pair_t source_pair( const touch_scan_t& scan, std::int32_t source, std::int32_t tick ) noexcept {
			if( source < 0 )
				return { nullptr, nullptr };

			const std::vector< demos::gate_t >& gates = scan.m_demo.m_gates;
			const demos::gate_t*                exit  = gate_of( gates, demos::gate_kind_t::portal, source, tick );

			return { exit ? paired( gates, *exit, tick ) : nullptr, exit };
		}

		// a touch of a pair, or of what comes out of its exit: made by the
		// shot of the later of the two, ended by the next shot of either. the
		// runner's own pair the partner only ends, by a portal placed over one.
		touch_t pair_touch( const touch_scan_t& scan, thing_kind_t kind, std::int32_t first, std::int32_t last,
		                    const pair_t& pair ) noexcept {
			const demos::gate_t& entry = *pair.m_entry;
			const demos::gate_t& exit  = *pair.m_exit;
			touch_t              one   = make_touch( scan, kind, first, last );

			one.m_gates[ 0 ] = entry;
			one.m_gates[ 1 ] = exit;

			// the partner's own.
			if( entry.m_owner == scan.m_own ) {
				const demos::gate_t& later = entry.m_open > exit.m_open ? entry : exit;
				const demos::gate_t* ends  = closing( &entry, &exit, first );

				one.m_made = shot_act( scan.m_demo, later, later.m_open );
				one.m_end  = ends ? shot_act( scan.m_demo, *ends, ends->m_close ) : none;

				return one;
			}

			// the runner's: the first of the two, though the runner had moved the other since.
			for( const demos::gate_t* gone : { &entry, &exit } ) {
				const demos::gate_t* over = placed_over( scan, *gone );

				if( !over )
					continue;

				const std::int32_t act = shot_act( scan.m_demo, *over, over->m_open );

				if( one.m_end < 0 || act < one.m_end )
					one.m_end = act;
			}

			return one;
		}

		touch_t body_touch( const touch_scan_t& scan, std::int32_t first, std::int32_t last ) noexcept {
			touch_t one = make_touch( scan, thing_kind_t::body, first, last );
			one.m_made  = std::min( arrived( scan.m_demo, first, one.m_place ), first );
			one.m_end   = moved_away( scan.m_demo, first, one.m_place );

			return one;
		}

		// -- keeping it --

		// the runner stood on nothing from one tick to another.
		bool in_air( const demos::robot_track_t& runner, std::int32_t from, std::int32_t until ) noexcept {
			for( std::int32_t tick = from; tick < until; ++tick ) {
				if( demos::ground_at( runner, tick ) >= 0 )
					return false;
			}

			return true;
		}

		// the runner's own pair is a thing of the partner's only when it ends it.
		bool partners( const touch_scan_t& scan, const touch_t& one ) noexcept {
			return one.m_gates[ 0 ].m_owner == 0 || one.m_gates[ 0 ].m_owner == scan.m_own || one.m_end >= 0;
		}

		// a touch goes on with one known already.
		bool joins( const touch_scan_t& scan, const touch_t& known, const touch_t& one ) noexcept {
			const std::int32_t from  = std::min( known.m_last, one.m_last );
			const std::int32_t until = std::max( known.m_first, one.m_first );
			const bool         near  = until <= from + hit_gap;

			// of the same thing, with no other ground between the two (a hop on it, a bump and then a stand).
			const bool hops = one.m_kind != thing_kind_t::gate && one.m_kind != thing_kind_t::object;

			const bool same = same_thing( known, one );

			if( same && near )
				return true;

			if( same && hops && in_air( scan.m_runner, from, until ) )
				return true;

			// a body's or an object's joins one just before it in any case: a body moves,
			// and both demos have a handover, some ticks apart.
			const bool loose = one.m_kind == thing_kind_t::body || one.m_kind == thing_kind_t::object;

			const bool alike = known.m_kind == one.m_kind && known.m_entity == one.m_entity;

			return near && loose && alike;
		}

		void add( touch_scan_t& scan, const touch_t& one ) {
			if( one.m_first <= scan.m_demo.m_run_start || !partners( scan, one ) )
				return;

			// with one it goes on with.
			for( touch_t& known : scan.m_touches ) {
				if( !joins( scan, known, one ) )
					continue;

				if( one.m_first < known.m_first ) {
					known.m_first = one.m_first;
					known.m_place = one.m_place;
				}

				known.m_last = std::max( known.m_last, one.m_last );
				known.m_hit  = known.m_hit && one.m_hit;
				return;
			}

			// or as a new one.
			scan.m_touches.push_back( one );
		}

		// -- through a pair of portals --

		// the runner's step went through an owner's pair.
		bool portal_touch( touch_scan_t& scan, const demos::track_moment_t& from, const demos::track_moment_t& to,
		                   std::int32_t owner ) {
			const std::vector< demos::gate_t >& gates = scan.m_demo.m_gates;

			// a marked one says where they went in and came out.
			const vector_t& in  = to.m_trip ? to.m_entry : from.m_position;
			const vector_t& out = to.m_trip ? to.m_exit : to.m_position;

			// placed between the runner's two packets, it is only up at the later.
			for( const std::int32_t tick : { from.m_tick, to.m_tick } ) {
				const demos::gate_t* entry = portal_near( gates, owner, tick, in );
				const demos::gate_t* exit  = portal_near( gates, owner, tick, out );

				if( !entry || !exit || entry == exit )
					continue;

				const std::int32_t first = std::max( { from.m_tick, entry->m_open, exit->m_open } );
				const touch_t      one   = pair_touch( scan, thing_kind_t::portals, first, first, { entry, exit } );

				// each trip is one of its own.
				if( first > scan.m_demo.m_run_start && partners( scan, one ) )
					scan.m_touches.push_back( one );

				return true;
			}

			return false;
		}

		void portal_touches( touch_scan_t& scan ) {
			for( std::size_t index = 1; index < scan.m_runner.m_moments.size( ); ++index ) {
				const demos::track_moment_t& from = scan.m_runner.m_moments[ index - 1 ];
				const demos::track_moment_t& to   = scan.m_runner.m_moments[ index ];

				if( !tripped( from, to ) )
					continue;

				// the partner's pair, else the runner's.
				if( !portal_touch( scan, from, to, scan.m_own ) )
					portal_touch( scan, from, to, 3 - scan.m_own );
			}
		}

		// -- the boxes --

		struct box_t {
			vector_t m_mins;
			vector_t m_maxs;
		};

		box_t box_at( const vector_t& feet, bool ducked ) noexcept {
			const float height = ducked ? ducked_height : player_height;
			box_t       box{ };
			box.m_mins = { feet.m_x - hull_half, feet.m_y - hull_half, feet.m_z };
			box.m_maxs = { feet.m_x + hull_half, feet.m_y + hull_half, feet.m_z + height };

			return box;
		}

		bool partner_box( const touch_scan_t& scan, std::int32_t tick, box_t& out ) noexcept {
			path_t                       at{ };
			const demos::track_moment_t* moment = moment_at( scan.m_partner.m_moments, tick );

			if( !moment || !path_at( scan.m_demo.m_moments, tick, at ) )
				return false;

			out = box_at( at.m_position, moment->m_ducked );

			return true;
		}

		bool there_at( const demos::bridge_box_t& bridge, std::int32_t tick ) noexcept {
			return bridge.m_tick <= tick && ( bridge.m_until < 0 || bridge.m_until > tick );
		}

		// the box of the bridge out of a portal.
		bool bridge_box( const touch_scan_t& scan, std::int32_t source, std::int32_t tick, box_t& out ) noexcept {
			for( const demos::bridge_box_t& bridge : scan.m_demo.m_bridges ) {
				if( bridge.m_source != source || !there_at( bridge, tick ) )
					continue;

				out = { bridge.m_mins, bridge.m_maxs };
				return true;
			}

			return false;
		}

		// one is straight above the other.
		bool above( const box_t& one, const box_t& other ) noexcept {
			const bool off_x = one.m_maxs.m_x < other.m_mins.m_x || one.m_mins.m_x > other.m_maxs.m_x;
			const bool off_y = one.m_maxs.m_y < other.m_mins.m_y || one.m_mins.m_y > other.m_maxs.m_y;

			return one.m_mins.m_z >= other.m_maxs.m_z - box_slack && !off_x && !off_y;
		}

		// the tick a stand on a thing that ended at last is over: once the
		// runner is on something else, or no longer straight above it.
		template < typename box_of_t >
		std::int32_t over_until( const touch_scan_t& scan, std::int32_t last, const box_of_t& box_of ) {
			const std::vector< demos::track_moment_t >& moments = scan.m_runner.m_moments;

			for( std::size_t index = 1; index < moments.size( ); ++index ) {
				const demos::track_moment_t& now = moments[ index ];

				if( now.m_tick < last )
					continue;

				// on something else, or gone from there?
				if( demos::ground_at( scan.m_runner, now.m_tick ) >= 0 || tripped( moments[ index - 1 ], now ) )
					return now.m_tick;

				box_t thing{ };

				if( !box_of( now.m_tick, thing ) || !above( box_at( now.m_position, now.m_ducked ), thing ) )
					return now.m_tick;

				last = now.m_tick;
			}

			return last;
		}

		// -- on a bridge, in a funnel, on the partner --

		void carrier_touches( touch_scan_t& scan ) {
			for( const demos::carrier_use_t& use : scan.m_demo.m_carriers ) {
				if( use.m_player == scan.m_own )
					continue;

				const pair_t pair = source_pair( scan, use.m_source, use.m_tick );

				if( !pair.m_entry )
					continue;

				const bool   bridge = use.m_kind == demos::carrier_kind_t::bridge;
				std::int32_t first  = use.m_tick;
				std::int32_t last   = use.m_until < 0 ? std::max( scan.m_demo.m_last_server, use.m_tick ) : use.m_until;

				if( bridge ) {
					// its own demo has a packet every 3 or 4 ticks, the ground all of them (take_grounds).
					const std::int32_t under = demos::ground_at( scan.m_runner, use.m_tick );
					const std::int32_t made  = std::max( pair.m_exit->m_open, pair.m_entry->m_open );

					while( under > 0 && first > made && demos::ground_at( scan.m_runner, first - 1 ) == under )
						--first;
				}

				if( bridge && use.m_until >= 0 )
					last = over_until( scan, last, [ & ]( std::int32_t tick, box_t& out ) {
						return bridge_box( scan, use.m_source, tick, out );
					} );

				const thing_kind_t kind = bridge ? thing_kind_t::bridge : thing_kind_t::funnel;
				add( scan, pair_touch( scan, kind, first, last, pair ) );
			}
		}

		// a robot still does something after tick: a shot, a button, an object.
		// after the last act of both, the run is only the way out, and robots
		// that bump or land on each other there don't mean it.
		bool acts_after( const touch_scan_t& scan, std::int32_t tick ) noexcept {
			const replay_demo_t& demo  = scan.m_demo;
			const auto           later = [ tick ]( const auto& one ) { return one.m_tick > tick; };

			if( std::any_of( demo.m_outcomes.begin( ), demo.m_outcomes.end( ), later ) ||
			    std::any_of( demo.m_taken.begin( ), demo.m_taken.end( ), later ) ||
			    std::any_of( scan.m_runner.m_presses.begin( ), scan.m_runner.m_presses.end( ), later ) )
				return true;

			return std::any_of( demo.m_gates.begin( ), demo.m_gates.end( ), [ & ]( const demos::gate_t& gate ) {
				return gate.m_kind == demos::gate_kind_t::portal && gate.m_open > tick;
			} );
		}

		void stands_on_partner( touch_scan_t& scan ) {
			const std::vector< demos::track_ground_t >& grounds = scan.m_runner.m_grounds;

			for( std::size_t index = 0; index < grounds.size( ); ++index ) {
				const std::int32_t first = grounds[ index ].m_tick;

				if( grounds[ index ].m_entity != scan.m_own || !acts_after( scan, first ) )
					continue;

				// until it is on something else, or no longer above.
				std::int32_t last = std::max( scan.m_demo.m_last_server, first );

				if( index + 1 < grounds.size( ) )
					last = over_until( scan, grounds[ index + 1 ].m_tick, [ & ]( std::int32_t tick, box_t& out ) {
						return partner_box( scan, tick, out );
					} );

				add( scan, body_touch( scan, first, last ) );
			}
		}

		// -- against one of them, in the air --

		// the runner's speed on an axis from one moment to another, of its
		// middle: a crouch in the air moves the feet, not the middle.
		float speed_on( float vector_t::* axis, const demos::track_moment_t& from,
		                const demos::track_moment_t& to ) noexcept {
			const box_t one   = box_at( from.m_position, from.m_ducked );
			const box_t other = box_at( to.m_position, to.m_ducked );

			return ( other.m_mins.*axis + other.m_maxs.*axis - one.m_mins.*axis - one.m_maxs.*axis ) * 0.5f *
			       ticks_per_second / static_cast< float >( to.m_tick - from.m_tick );
		}

		// one axis of the runner's box and a thing's: how far apart, and which way the thing is.
		struct side_t {
			float vector_t::* m_axis;
			float             m_gap;
			float             m_toward;
		};

		side_t side_on( float vector_t::* axis, const box_t& own, const box_t& thing ) noexcept {
			const float ahead  = thing.m_mins.*axis - own.m_maxs.*axis;
			const float behind = own.m_mins.*axis - thing.m_maxs.*axis;

			return { axis, std::max( ahead, behind ), ahead >= behind ? 1.0f : -1.0f };
		}

		bool stopped_on( const std::vector< demos::track_moment_t >& moments, std::size_t index, const side_t& side,
		                 bool inside ) noexcept {
			const demos::track_moment_t& now    = moments[ index ];
			const float                  before = speed_on( side.m_axis, moments[ index - 1 ], now );
			float                        toward = side.m_toward;

			// inside it the thing is wherever they were going.
			if( inside )
				toward = before >= 0.0f ? 1.0f : -1.0f;

			const float speed = before * toward;
			float       after = speed;

			// a step may end part of the way into the hit: the slowest within hit_gap.
			for( std::size_t next = index + 1; next < moments.size( ); ++next ) {
				if( moments[ next ].m_tick - now.m_tick > hit_gap || tripped( moments[ next - 1 ], moments[ next ] ) )
					break;

				after = std::min( after, speed_on( side.m_axis, moments[ next - 1 ], moments[ next ] ) * toward );
			}

			return speed >= bump_loss && speed - after >= bump_loss;
		}

		// the runner in the air, stopped at moments[ index ] by a thing of that
		// box: on the axis the two are farthest apart on. inside its box, which
		// is bigger than a bridge not square to the world, on any axis.
		bool hit( const demos::robot_track_t& runner, std::size_t index, const box_t& thing ) noexcept {
			const std::vector< demos::track_moment_t >& moments = runner.m_moments;

			const box_t  own = box_at( moments[ index ].m_position, moments[ index ].m_ducked );
			const side_t sides[ 3 ]{ side_on( &vector_t::m_x, own, thing ), side_on( &vector_t::m_y, own, thing ),
			                         side_on( &vector_t::m_z, own, thing ) };

			// near enough?
			const float gap = std::max( { sides[ 0 ].m_gap, sides[ 1 ].m_gap, sides[ 2 ].m_gap } );

			if( gap > hit_reach )
				return false;

			const bool inside = gap < -box_slack;

			return std::any_of( std::begin( sides ), std::end( sides ), [ & ]( const side_t& side ) {
				return ( inside || !( side.m_gap < gap ) ) && stopped_on( moments, index, side, inside );
			} );
		}

		// the runner is in the air at moments[ index ], its moments around it
		// close and without a trip.
		bool flying( const demos::robot_track_t& runner, std::size_t index ) noexcept {
			const demos::track_moment_t& before = runner.m_moments[ index - 1 ];
			const demos::track_moment_t& now    = runner.m_moments[ index ];
			const demos::track_moment_t& after  = runner.m_moments[ index + 1 ];

			if( now.m_tick - before.m_tick > hit_gap || after.m_tick - now.m_tick > hit_gap )
				return false;

			if( demos::ground_at( runner, now.m_tick ) >= 0 || demos::funnel_at( runner, now.m_tick ) >= 0 )
				return false;

			return !tripped( before, now ) && !tripped( now, after );
		}

		void hits( touch_scan_t& scan ) {
			const demos::robot_track_t& runner = scan.m_runner;

			for( std::size_t index = 1; index + 1 < runner.m_moments.size( ); ++index ) {
				const std::int32_t tick = runner.m_moments[ index ].m_tick;
				const std::int32_t last = runner.m_moments[ index + 1 ].m_tick;

				if( !flying( runner, index ) )
					continue;

				// against a bridge out of a portal.
				for( const demos::bridge_box_t& bridge : scan.m_demo.m_bridges ) {
					if( bridge.m_source < 0 || !there_at( bridge, tick ) ||
					    !hit( runner, index, { bridge.m_mins, bridge.m_maxs } ) )
						continue;

					const pair_t pair = source_pair( scan, bridge.m_source, tick );

					if( !pair.m_entry )
						continue;

					touch_t one = pair_touch( scan, thing_kind_t::bridge, tick, last, pair );
					one.m_hit   = true;
					add( scan, one );
				}

				// against the partner.
				box_t body{ };

				if( partner_box( scan, tick, body ) && hit( runner, index, body ) && acts_after( scan, tick ) ) {
					touch_t one = body_touch( scan, tick, last );
					one.m_hit   = true;
					add( scan, one );
				}
			}
		}
	}

	// -- side by side with the partner --

	namespace {
		// how long friction takes at most for what one had of speed as they met.
		constexpr std::int32_t slowed_ticks{ 20 };
		// and a speed that only pushing off something gives, measured over so many ticks.
		constexpr float        pushed_speed{ walk_speed * 1.1f };
		constexpr std::int32_t pushed_ticks{ 6 };

		// both stand, one's side against the other's.
		bool against( const touch_scan_t& scan, const demos::track_moment_t& runner ) noexcept {
			box_t partner{ };

			if( !on_ground_at( scan.m_runner_stands, runner.m_tick ) || !on_ground_at( scan.m_demo, runner.m_tick ) ||
			    !partner_box( scan, runner.m_tick, partner ) )
				return false;

			const box_t own    = box_at( runner.m_position, runner.m_ducked );
			const float across = std::max( side_on( &vector_t::m_x, own, partner ).m_gap,
			                               side_on( &vector_t::m_y, own, partner ).m_gap );

			return std::fabs( across ) <= box_slack && side_on( &vector_t::m_z, own, partner ).m_gap < 0.0f;
		}

		// a robot was pushed along, from a place to another pushed_ticks later.
		bool pushed( const vector_t& from, const vector_t& to ) noexcept {
			const float away = std::hypot( to.m_x - from.m_x, to.m_y - from.m_y );
			return away * ticks_per_second / static_cast< float >( pushed_ticks ) > pushed_speed;
		}

		// one of the two was, between two ticks.
		bool one_pushed( const touch_scan_t& scan, std::int32_t first, std::int32_t last ) noexcept {
			for( std::int32_t tick = first + slowed_ticks; tick + pushed_ticks <= last; ++tick ) {
				path_t   own{ }, own_next{ };
				vector_t place{ }, next{ };

				if( runner_place( scan.m_runner.m_moments, tick, place ) &&
				    runner_place( scan.m_runner.m_moments, tick + pushed_ticks, next ) && pushed( place, next ) )
					return true;

				if( path_at( scan.m_demo.m_moments, tick, own ) &&
				    path_at( scan.m_demo.m_moments, tick + pushed_ticks, own_next ) &&
				    pushed( own.m_position, own_next.m_position ) )
					return true;
			}

			return false;
		}
	}

	std::vector< touch_t > side_by_side( const touch_scan_t& scan ) {
		const std::vector< demos::track_moment_t >& moments = scan.m_runner.m_moments;
		std::vector< touch_t >                      found;

		for( std::size_t index = 0; index < moments.size( ); ) {
			const std::size_t begin = index;

			while( index < moments.size( ) && moments[ index ].m_tick > scan.m_demo.m_run_start &&
			       against( scan, moments[ index ] ) )
				++index;

			// not here.
			if( index == begin ) {
				++index;
				continue;
			}

			// a chance bump is over before anyone gets faster.
			const std::int32_t first = moments[ begin ].m_tick;
			const std::int32_t last  = moments[ index - 1 ].m_tick;

			if( one_pushed( scan, first, last ) )
				found.push_back( body_touch( scan, first, last ) );
		}

		return found;
	}

	std::int32_t last_in_place( const touch_scan_t& scan, const touch_t& touch, std::int32_t from ) noexcept {
		box_t bridge{ };

		if( touch.m_kind != thing_kind_t::bridge ||
		    !bridge_box( scan, touch.m_gates[ 1 ].m_entity, touch.m_first, bridge ) )
			return none;

		for( std::int32_t tick = touch.m_made; tick >= from; --tick ) {
			const demos::track_moment_t* runner = moment_at( scan.m_runner.m_moments, tick );

			// one who stands there is lifted by it.
			if( !runner || demos::ground_at( scan.m_runner, tick ) >= 0 )
				continue;

			const box_t own = box_at( runner->m_position, runner->m_ducked );

			// do the two boxes meet?
			if( side_on( &vector_t::m_x, own, bridge ).m_gap <= 0.0f && side_on( &vector_t::m_y, own, bridge ).m_gap <= 0.0f &&
			    side_on( &vector_t::m_z, own, bridge ).m_gap <= 0.0f )
				return tick;
		}

		return none;
	}

	namespace {
		// -- through a gate it opens --

		// the last tick in a row, from first on, that the runner is in a volume.
		std::int32_t last_met( const demos::robot_track_t& runner, const volume_t& volume,
		                       std::int32_t first ) noexcept {
			std::int32_t last = first;

			for( const demos::track_moment_t& moment : runner.m_moments ) {
				if( moment.m_tick <= first )
					continue;

				if( !meets( volume, moment.m_position ) )
					break;

				last = moment.m_tick;
			}

			return last;
		}

		// a gate, what switches it and the place it is met in.
		struct met_gate_t {
			const demos::gate_t&       m_gate;
			std::vector< std::size_t > m_sources;
			volume_t                   m_volume;
		};

		// the partner's act on a gate: when it was, and the ticks between which the gate was open for it.
		struct opening_t {
			std::int32_t m_made;
			std::int32_t m_from;
			std::int32_t m_until;
			std::int32_t m_end;    // the touch's
			bool         m_timed;  // and the touch's
		};

		// how far beside a button something is, in units.
		float beside( const vector_t& at, const vector_t& button ) noexcept {
			return apart( { at.m_x, at.m_y, button.m_z }, button );
		}

		// how far beside a button what lay on it was at most, from one tick to another.
		float lay_beside( const partner_held_t& held, const vector_t& button, std::int32_t from,
		                  std::int32_t until ) noexcept {
			float most = 0.0f;

			for( std::int32_t tick = from; tick <= until; ++tick ) {
				path_t object{ };

				if( path_at( held.m_path, tick, object ) )
					most = std::max( most, beside( object.m_position, button ) );
			}

			return most;
		}

		// the last tick before a press ends at which what the partner holds on the button stays on it while it stands
		// still: a turn takes it off the button only some ticks later. the press's end when it holds nothing there.
		std::int32_t stays_on( const replay_demo_t& demo, const partner_outcome_t& press, std::int32_t until ) noexcept {
			const std::int32_t lies = press.m_tick + outcome_late;
			path_t             player{ };

			for( const partner_held_t& held : demo.m_held ) {
				if( lies >= until || !carries( held, lies ) || !path_at( demo.m_moments, lies, player ) )
					continue;

				// is it on the button, and not the partner's own feet?
				const float reach = lay_beside( held, press.m_position, lies, until );

				if( beside( player.m_position, press.m_position ) <= reach )
					continue;

				for( std::int32_t tick = until; tick >= lies; --tick ) {
					if( on_ground_at( demo, tick ) && path_at( demo.m_moments, tick, player ) &&
					    beside( held_in_front( demo, held, tick, player ), press.m_position ) <= reach )
						return tick;
				}
			}

			return until;
		}

		// it stood on the button: open until it left. false when that didn't open the gate.
		bool held_open( const replay_demo_t& demo, const met_gate_t& met, const partner_outcome_t& press,
		                opening_t& out ) noexcept {
			const std::int32_t release = held_until( demo, press );

			if( release < 0 || met.m_gate.m_open < press.m_tick || met.m_gate.m_open > release )
				return false;

			const std::int32_t left = stays_on( demo, press, release - outcome_early - 1 ) + 1;

			out = { press.m_tick, press.m_tick, release + 1, left, false };
			return true;
		}

		// the partner closed the gate with an act of its.
		bool closed_by_partner( const replay_demo_t& demo, const demos::gate_t& gate ) noexcept {
			return std::any_of(
			    demo.m_outcomes.begin( ), demo.m_outcomes.end( ),
			    [ & ]( const partner_outcome_t& one ) { return std::abs( one.m_tick - gate.m_close ) <= outcome_late; } );
		}

		// it used a button for a gate that closes again after a time. false when that didn't open it.
		bool timed_open( const replay_demo_t& demo, const demos::map_io_t& io, const met_gate_t& met,
		                 const partner_outcome_t& use, opening_t& out ) {
			const demos::gate_t& gate  = met.m_gate;
			std::int32_t         lasts = opens_for( io, met.m_sources, gate, use.m_name, use.m_position );

			// closed by the map's own logic: as long as the run's was open.
			if( lasts < 0 && gate.m_close >= 0 && !closed_by_partner( demo, gate ) )
				lasts = gate.m_close - gate.m_open;

			if( lasts < 0 || gate.m_open < use.m_tick || gate.m_open > use.m_tick + settle_cap )
				return false;

			const std::int32_t closes = gate.m_open + lasts;

			out = { press_act( demo, sdk::IN_USE, use.m_tick ), gate.m_open, closes, closes, true };
			return true;
		}

		// a catcher or relay switches the gate, which a laser has to hit.
		bool opened_by_laser( const demos::map_io_t& io, const met_gate_t& met ) noexcept {
			return std::any_of( met.m_sources.begin( ), met.m_sources.end( ), [ & ]( std::size_t index ) {
				return starts_without_case( io.m_entities[ index ].m_class_name.c_str( ), "prop_laser_" );
			} );
		}

		// the object it had laid down sent the laser on: open until it took that up again. false when it didn't lie there
		// as the gate opened.
		bool laid_open( const replay_demo_t& demo, const met_gate_t& met, const partner_held_t& laid, opening_t& out ) noexcept {
			const std::int32_t opened = met.m_gate.m_open;
			const auto         again  = std::find_if( demo.m_held.begin( ), demo.m_held.end( ), [ & ]( const partner_held_t& held ) {
                return held.m_entity == laid.m_entity && held.m_from > laid.m_to;
            } );

			if( laid.m_to > opened || again == demo.m_held.end( ) || again->m_from <= opened )
				return false;

			const std::int32_t takes = press_act( demo, sdk::IN_USE, again->m_from );

			out = { laid.m_to, opened, takes, takes, false };
			return true;
		}

		// the runner goes through a gate while the partner has it open.
		void add_gate_touch( touch_scan_t& scan, const met_gate_t& met, const opening_t& opened ) {
			const std::int32_t first =
			    first_meet( scan.m_runner.m_moments, met.m_volume, opened.m_from, opened.m_until );

			if( first < 0 )
				return;

			touch_t one      = make_touch( scan, thing_kind_t::gate, first, last_met( scan.m_runner, met.m_volume, first ) );
			one.m_gates[ 0 ] = met.m_gate;
			one.m_volume     = met.m_volume;
			one.m_made       = opened.m_made;
			one.m_end        = opened.m_end;
			one.m_timed      = opened.m_timed;
			add( scan, one );
		}

		void gate_touches( touch_scan_t& scan, const demos::map_io_t& io ) {
			const replay_demo_t& demo = scan.m_demo;

			for( const demos::gate_t& gate : demo.m_gates ) {
				if( !waited_gate( gate.m_kind ) || gate.m_kind == demos::gate_kind_t::projector )
					continue;

				const met_gate_t met{ gate, behind( io, gate ), volume_of( gate, &io ) };

				for( const partner_outcome_t& outcome : demo.m_outcomes ) {
					if( !leads_to( io, met.m_sources, outcome.m_name, outcome.m_position ) )
						continue;

					// did it open the gate, for as long as it stood there or for a time?
					opening_t  opened{ };
					const bool held  = outcome.m_kind == outcome_kind_t::press && held_open( demo, met, outcome, opened );
					const bool timed = outcome.m_kind == outcome_kind_t::use && timed_open( demo, io, met, outcome, opened );

					if( held || timed )
						add_gate_touch( scan, met, opened );
				}

				if( !opened_by_laser( io, met ) )
					continue;

				for( const partner_held_t& laid : demo.m_held ) {
					opening_t opened{ };

					if( laid_open( demo, met, laid, opened ) )
						add_gate_touch( scan, met, opened );
				}
			}
		}

		// -- takes what it holds, or let go of --

		// the partner's hold of an object the runner took at tick, still in
		// hand or let go of and moving then; null for none.
		const partner_held_t* handed( const replay_demo_t& demo, const demos::taken_t& taken ) noexcept {
			const partner_held_t* last = nullptr;

			for( const partner_held_t& held : demo.m_held ) {
				if( held.m_entity == taken.m_entity && held.m_from <= taken.m_tick )
					last = &held;
			}

			if( !last || taken.m_tick <= last->m_to )
				return last;

			// was what it let go of still on its way?
			for( const partner_drop_t& drop : demo.m_drops ) {
				if( drop.m_entity != taken.m_entity || drop.m_from <= last->m_from || drop.m_from > taken.m_tick )
					continue;

				if( taken.m_tick - drop.m_path.back( ).m_tick <= demos::catch_gap )
					return last;
			}

			return nullptr;
		}

		void object_touches( touch_scan_t& scan ) {
			for( const demos::taken_t& taken : scan.m_demo.m_taken ) {
				const partner_held_t* held = handed( scan.m_demo, taken );

				if( !held )
					continue;

				// from its hands, the pickup made it; else the drop.
				const std::int32_t made = taken.m_tick <= held->m_to ? held->m_from : held->m_to;

				touch_t one  = make_touch( scan, thing_kind_t::object, taken.m_tick, taken.m_tick );
				one.m_entity = taken.m_entity;
				one.m_made   = press_act( scan.m_demo, sdk::IN_USE, made );
				one.m_end    = moved_away( scan.m_demo, taken.m_tick, one.m_place );
				add( scan, one );
			}
		}
	}
}
