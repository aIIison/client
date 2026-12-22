#include "partner_relations.h"

#include "replay.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <iterator>
#include <limits>
#include <utility>

// docs/partner-body-plan.md, Rule 5: the touches in its table's order, then
// the ties.
namespace p2sr::recorded_partner {
	namespace {
		constexpr std::int32_t none{ -1 };

		constexpr const char* why_kept{ "nothing to wait for: made before the runner's flight, not ended after it" };
		constexpr const char* why_flew{ "no ground under the partner before its act" };

		// the run of one side, as the scan reads it.
		struct scan_t {
			const replay_demo_t&        m_demo;
			const demos::robot_track_t& m_runner;
			const demos::robot_track_t& m_partner;
			std::int32_t                m_own;               // the partner's player, 1 or 2
			std::vector< bool >         m_runner_stands{ };  // as the demo's m_on_ground, the runner's
			std::vector< touch_t >      m_touches{ };
		};

		// a track's error, in units: deeper than this in a thing's box, it is inside it.
		constexpr float box_slack{ 2.0f };

		struct box_t {
			vector_t m_mins;
			vector_t m_maxs;
		};

		box_t box_at( const vector_t& feet, bool ducked ) noexcept {
			return { { feet.m_x - hull_half, feet.m_y - hull_half, feet.m_z },
			         { feet.m_x + hull_half, feet.m_y + hull_half, feet.m_z + ( ducked ? ducked_height : player_height ) } };
		}

		bool stands( const std::vector< bool >& ticks, std::int32_t tick ) noexcept {
			return tick >= 0 && static_cast< std::size_t >( tick ) < ticks.size( ) && ticks[ static_cast< std::size_t >( tick ) ];
		}

		// the partner's last standing tick in [from, until); -1 for none.
		std::int32_t last_standing( const scan_t& scan, std::int32_t from, std::int32_t until ) noexcept {
			for( std::int32_t tick = until - 1; tick >= from; --tick ) {
				if( stands( scan.m_demo.m_on_ground, tick ) )
					return tick;
			}
			return none;
		}

		// the runner's last tick on the ground before the flight it was in at
		// tick, or landed from then; -1 when it stood or walked. a touch's tick is
		// its packet's, which shows the tick before it.
		std::int32_t takeoff( const scan_t& scan, std::int32_t tick ) noexcept {
			std::int32_t from = tick - 2;
			if( stands( scan.m_runner_stands, from ) )
				return none;
			while( from > 0 && !stands( scan.m_runner_stands, from ) )
				--from;
			return from > 0 ? from : none;
		}

		// its first tick on the ground after tick; -1 for none.
		std::int32_t landing( const scan_t& scan, std::int32_t tick ) noexcept {
			while( ++tick <= scan.m_runner.m_moments.back( ).m_tick ) {
				if( stands( scan.m_runner_stands, tick ) )
					return tick;
			}
			return none;
		}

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
				if( demo.m_moments[ index - 1 ].m_tick < tick && apart( demo.m_moments[ index - 1 ].m_position, place ) > hull_half )
					return demo.m_moments[ index ].m_tick;
			}
			return none;
		}

		touch_t touch( const scan_t& scan, thing_kind_t kind, std::int32_t first, std::int32_t last ) noexcept {
			touch_t one{ };
			one.m_kind  = kind;
			one.m_first = first;
			one.m_last  = last;
			one.m_made = one.m_end = one.m_entity = none;
			path_t at{ };
			path_at( scan.m_demo.m_moments, first, at );
			one.m_place = at.m_position;
			return one;
		}

		// the partner's portal that took one of the runner's down: placed on
		// it, on the tick it goes. null when something else did (its own next
		// shot, a fizzler).
		const demos::gate_t* placed_over( const scan_t& scan, const demos::gate_t& gone ) noexcept {
			const auto over = std::find_if( scan.m_demo.m_gates.begin( ), scan.m_demo.m_gates.end( ), [ & ]( const demos::gate_t& gate ) {
				return gate.m_kind == demos::gate_kind_t::portal && gate.m_owner == scan.m_own && gate.m_open == gone.m_close && serves( gone, gate.m_position );
			} );
			return over == scan.m_demo.m_gates.end( ) ? nullptr : &*over;
		}

		// a touch of a pair, or of what comes out of its exit: made by the
		// shot of the later of the two, ended by the next shot of either. the
		// runner's own pair the partner only ends, by a portal placed over one.
		touch_t pair_touch( const scan_t& scan, thing_kind_t kind, std::int32_t first, std::int32_t last, const demos::gate_t& entry, const demos::gate_t& exit ) noexcept {
			touch_t              one   = touch( scan, kind, first, last );
			const demos::gate_t& later = entry.m_open > exit.m_open ? entry : exit;
			const demos::gate_t* ends  = closing( &entry, &exit, first );
			one.m_gates[ 0 ]           = entry;
			one.m_gates[ 1 ]           = exit;
			if( entry.m_owner != scan.m_own ) {
				// the first of the two, though the runner had moved the other since.
				for( const demos::gate_t* gone : { &entry, &exit } ) {
					const demos::gate_t* over = placed_over( scan, *gone );
					const std::int32_t   act  = over ? shot_act( scan.m_demo, *over, over->m_open ) : none;
					if( over && ( one.m_end < 0 || act < one.m_end ) )
						one.m_end = act;
				}
				return one;
			}
			one.m_made = shot_act( scan.m_demo, later, later.m_open );
			one.m_end  = ends ? shot_act( scan.m_demo, *ends, ends->m_close ) : none;
			return one;
		}

		touch_t body_touch( const scan_t& scan, std::int32_t first, std::int32_t last ) noexcept {
			touch_t one = touch( scan, thing_kind_t::body, first, last );
			one.m_made  = std::min( arrived( scan.m_demo, first, one.m_place ), first );
			one.m_end   = moved_away( scan.m_demo, first, one.m_place );
			return one;
		}

		bool same_gate( const demos::gate_t& one, const demos::gate_t& other ) noexcept {
			return one.m_entity == other.m_entity && one.m_open == other.m_open;
		}

		// one is over before the other's thing is ended.
		bool overlap( const touch_t& one, const touch_t& other ) noexcept {
			const touch_t& earlier = one.m_first <= other.m_first ? one : other;
			return earlier.m_end < 0 || std::max( one.m_first, other.m_first ) < earlier.m_end;
		}

		// two touches are of one thing: a body's while it stays where it was,
		// an object's in one hold or drop.
		bool same_thing( const touch_t& one, const touch_t& other ) noexcept {
			if( one.m_kind != other.m_kind )
				return false;
			if( one.m_kind == thing_kind_t::body )
				return overlap( one, other );
			if( one.m_entity != other.m_entity || one.m_made != other.m_made )
				return false;
			// either way through the pair.
			return ( same_gate( one.m_gates[ 0 ], other.m_gates[ 0 ] ) && same_gate( one.m_gates[ 1 ], other.m_gates[ 1 ] ) ) ||
			       ( same_gate( one.m_gates[ 0 ], other.m_gates[ 1 ] ) && same_gate( one.m_gates[ 1 ], other.m_gates[ 0 ] ) );
		}

		// the runner stood on nothing from one tick to another.
		bool in_air( const demos::robot_track_t& runner, std::int32_t from, std::int32_t until ) noexcept {
			for( std::int32_t tick = from; tick < until; ++tick ) {
				if( demos::ground_at( runner, tick ) >= 0 )
					return false;
			}
			return true;
		}

		// the runner's own pair is a thing of the partner's only when it ends it.
		bool partners( const scan_t& scan, const touch_t& one ) noexcept {
			return one.m_gates[ 0 ].m_owner == 0 || one.m_gates[ 0 ].m_owner == scan.m_own || one.m_end >= 0;
		}

		// a touch joins one of the same thing with no other ground between the
		// two (a hop on it, a bump and then a stand). a body's or an object's
		// joins one just before it in any case: a body moves, and both demos
		// have a handover, some ticks apart.
		void add( scan_t& scan, const touch_t& one ) {
			if( one.m_first <= scan.m_demo.m_run_start || !partners( scan, one ) )
				return;
			const bool loose = one.m_kind == thing_kind_t::body || one.m_kind == thing_kind_t::object;
			for( touch_t& known : scan.m_touches ) {
				const std::int32_t from = std::min( known.m_last, one.m_last ), until = std::max( known.m_first, one.m_first );
				const bool         near = until <= from + hit_gap;
				const bool         same = same_thing( known, one ) && ( near || ( one.m_kind != thing_kind_t::gate && one.m_kind != thing_kind_t::object && in_air( scan.m_runner, from, until ) ) );
				if( !same && !( near && loose && known.m_kind == one.m_kind && known.m_entity == one.m_entity ) )
					continue;
				if( one.m_first < known.m_first ) {
					known.m_first = one.m_first;
					known.m_place = one.m_place;
				}
				known.m_last = std::max( known.m_last, one.m_last );
				known.m_hit  = known.m_hit && one.m_hit;
				return;
			}
			scan.m_touches.push_back( one );
		}

		// ---- through a pair of portals --------------------------------------------------

		// a tick the runner's trip count went up on, at its step into moments[ index ].
		bool around_step( const demos::robot_track_t& runner, std::size_t index, std::int32_t tick ) noexcept {
			return tick >= runner.m_moments[ index - 1 ].m_tick - max_step && tick <= runner.m_moments[ index ].m_tick + max_step;
		}

		// the count went up around the step and no other there is as fast: a
		// trip between two near portals, in a guest's packets no faster than a
		// fling.
		bool fastest_counted( const demos::robot_track_t& runner, std::size_t index ) noexcept {
			const std::vector< demos::track_moment_t >& moments = runner.m_moments;
			const auto                                  speed   = [ & ]( std::size_t at ) {
                return apart( moments[ at - 1 ].m_position, moments[ at ].m_position ) / static_cast< float >( moments[ at ].m_tick - moments[ at - 1 ].m_tick );
			};
			return std::any_of( runner.m_trips.begin( ), runner.m_trips.end( ), [ & ]( std::int32_t tick ) {
				bool best = around_step( runner, index, tick );
				for( std::size_t at = index - 1; best && at > 0 && around_step( runner, at, tick ); --at )
					best = speed( at ) < speed( index );
				for( std::size_t at = index + 1; best && at < moments.size( ) && around_step( runner, at, tick ); ++at )
					best = speed( at ) < speed( index );
				return best;
			} );
		}

		// the runner's step into moments[ index ] is a portal trip: faster than
		// a player moves, or its trip count went up around it and it is longer
		// than one makes on foot (two near portals, a guest's step).
		bool trip_step( const demos::robot_track_t& runner, std::size_t index ) noexcept {
			const demos::track_moment_t& from = runner.m_moments[ index - 1 ];
			const demos::track_moment_t& to   = runner.m_moments[ index ];
			return trip( from.m_tick, from.m_position, to.m_tick, to.m_position ) ||
			       ( apart( from.m_position, to.m_position ) > jump_reach * static_cast< float >( to.m_tick - from.m_tick ) &&
			         std::any_of( runner.m_trips.begin( ), runner.m_trips.end( ), [ & ]( std::int32_t tick ) {
				         return around_step( runner, index, tick );
			         } ) );
		}

		void portal_touches( scan_t& scan ) {
			for( std::size_t index = 1; index < scan.m_runner.m_moments.size( ); ++index ) {
				if( !trip_step( scan.m_runner, index ) && !fastest_counted( scan.m_runner, index ) )
					continue;
				const demos::track_moment_t& from    = scan.m_runner.m_moments[ index - 1 ];
				const demos::track_moment_t& to      = scan.m_runner.m_moments[ index ];
				const auto                   through = [ & ]( std::int32_t owner ) {
                    // placed between the runner's two packets, it is only up at the later.
                    for( const std::int32_t tick : { from.m_tick, to.m_tick } ) {
                        const demos::gate_t* entry = portal_near( scan.m_demo.m_gates, owner, tick, from.m_position );
                        const demos::gate_t* exit  = portal_near( scan.m_demo.m_gates, owner, tick, to.m_position );
                        if( !entry || !exit || entry == exit )
                            continue;
                        const touch_t one = pair_touch( scan, thing_kind_t::portals, from.m_tick, from.m_tick, *entry, *exit );
                        if( from.m_tick > scan.m_demo.m_run_start && partners( scan, one ) )
                            scan.m_touches.push_back( one );
                        return true;
                    }
                    return false;
				};
				if( !through( scan.m_own ) )
					through( 3 - scan.m_own );
			}
		}

		// ---- on, in or against --------------------------------------------------------------

		bool partner_box( const scan_t& scan, std::int32_t tick, box_t& out ) noexcept {
			path_t                       at{ };
			const demos::track_moment_t* moment = moment_at( scan.m_partner.m_moments, tick );
			if( !moment || !path_at( scan.m_demo.m_moments, tick, at ) )
				return false;
			out = box_at( at.m_position, moment->m_ducked );
			return true;
		}

		// the box of the bridge out of a portal.
		bool bridge_box( const scan_t& scan, std::int32_t source, std::int32_t tick, box_t& out ) noexcept {
			for( const demos::bridge_box_t& bridge : scan.m_demo.m_bridges ) {
				if( bridge.m_source != source || bridge.m_tick > tick || ( bridge.m_until >= 0 && bridge.m_until <= tick ) )
					continue;
				out = { bridge.m_mins, bridge.m_maxs };
				return true;
			}
			return false;
		}

		// the tick a stand on a thing that ended at last is over: once the
		// runner is on something else, or no longer straight above it.
		template < typename box_of_t >
		std::int32_t over_until( const scan_t& scan, std::int32_t last, const box_of_t& box_of ) {
			const std::vector< demos::track_moment_t >& moments = scan.m_runner.m_moments;
			for( std::size_t index = 1; index < moments.size( ); ++index ) {
				const demos::track_moment_t& now = moments[ index ];
				if( now.m_tick < last )
					continue;
				const box_t own = box_at( now.m_position, now.m_ducked );
				box_t       thing{ };
				if( demos::ground_at( scan.m_runner, now.m_tick ) >= 0 || trip_step( scan.m_runner, index ) || !box_of( now.m_tick, thing ) || own.m_mins.m_z < thing.m_maxs.m_z - box_slack ||
				    own.m_maxs.m_x < thing.m_mins.m_x || own.m_mins.m_x > thing.m_maxs.m_x || own.m_maxs.m_y < thing.m_mins.m_y || own.m_mins.m_y > thing.m_maxs.m_y )
					return now.m_tick;
				last = now.m_tick;
			}
			return last;
		}

		// the runner's speed on an axis from one moment to another, of its
		// middle: a crouch in the air moves the feet, not the middle.
		float speed_on( float vector_t::* axis, const demos::track_moment_t& from, const demos::track_moment_t& to ) noexcept {
			const box_t one = box_at( from.m_position, from.m_ducked ), other = box_at( to.m_position, to.m_ducked );
			return ( other.m_mins.*axis + other.m_maxs.*axis - one.m_mins.*axis - one.m_maxs.*axis ) * 0.5f * ticks_per_second / static_cast< float >( to.m_tick - from.m_tick );
		}

		// the runner in the air, stopped at moments[ index ] by a thing of that
		// box: on the axis the two are farthest apart on. inside its box, which
		// is bigger than a bridge not square to the world, on any axis.
		bool hit( const demos::robot_track_t& runner, std::size_t index, const box_t& thing ) noexcept {
			const std::vector< demos::track_moment_t >& moments = runner.m_moments;
			const demos::track_moment_t&                now     = moments[ index ];
			const box_t                                 own     = box_at( now.m_position, now.m_ducked );
			struct side_t {
				float vector_t::* m_axis;
				float             m_gap;
				float             m_toward;
			};
			side_t sides[ 3 ]{ { &vector_t::m_x, 0.0f, 0.0f }, { &vector_t::m_y, 0.0f, 0.0f }, { &vector_t::m_z, 0.0f, 0.0f } };
			for( side_t& side : sides ) {
				const float ahead = thing.m_mins.*side.m_axis - own.m_maxs.*side.m_axis, behind = own.m_mins.*side.m_axis - thing.m_maxs.*side.m_axis;
				side.m_gap    = std::max( ahead, behind );
				side.m_toward = ahead >= behind ? 1.0f : -1.0f;
			}
			const float gap = std::max( { sides[ 0 ].m_gap, sides[ 1 ].m_gap, sides[ 2 ].m_gap } );
			if( gap > hit_reach )
				return false;
			const bool inside = gap < -box_slack;
			return std::any_of( std::begin( sides ), std::end( sides ), [ & ]( const side_t& side ) {
				if( !inside && side.m_gap < gap )
					return false;
				const float before = speed_on( side.m_axis, moments[ index - 1 ], now );
				const float toward = !inside ? side.m_toward : before >= 0.0f ? 1.0f
				                                                              : -1.0f;
				float       after  = before * toward;
				// a step may end part of the way into the hit: the slowest within hit_gap.
				for( std::size_t next = index + 1; next < moments.size( ) && moments[ next ].m_tick - now.m_tick <= hit_gap && !trip_step( runner, next ); ++next )
					after = std::min( after, speed_on( side.m_axis, moments[ next - 1 ], moments[ next ] ) * toward );
				return before * toward >= bump_loss && before * toward - after >= bump_loss;
			} );
		}

		// the runner is in the air at moments[ index ], its moments around it
		// close and without a trip.
		bool flying( const demos::robot_track_t& runner, std::size_t index ) noexcept {
			const demos::track_moment_t& before = runner.m_moments[ index - 1 ];
			const demos::track_moment_t& now    = runner.m_moments[ index ];
			const demos::track_moment_t& after  = runner.m_moments[ index + 1 ];
			return now.m_tick - before.m_tick <= hit_gap && after.m_tick - now.m_tick <= hit_gap &&
			       demos::ground_at( runner, now.m_tick ) < 0 && demos::funnel_at( runner, now.m_tick ) < 0 && !trip_step( runner, index ) && !trip_step( runner, index + 1 );
		}

		// a robot still does something after tick: a shot, a button, an object.
		// after the last act of both, the run is only the way out, and robots
		// that bump or land on each other there don't mean it.
		bool acts_after( const scan_t& scan, std::int32_t tick ) noexcept {
			const replay_demo_t& demo  = scan.m_demo;
			const auto           later = [ tick ]( const auto& one ) {
                return one.m_tick > tick;
			};
			return std::any_of( demo.m_outcomes.begin( ), demo.m_outcomes.end( ), later ) || std::any_of( demo.m_taken.begin( ), demo.m_taken.end( ), later ) ||
			       std::any_of( scan.m_runner.m_presses.begin( ), scan.m_runner.m_presses.end( ), later ) ||
			       std::any_of( demo.m_gates.begin( ), demo.m_gates.end( ), [ & ]( const demos::gate_t& gate ) {
				       return gate.m_kind == demos::gate_kind_t::portal && gate.m_open > tick;
			       } );
		}

		void hits( scan_t& scan ) {
			const demos::robot_track_t& runner = scan.m_runner;
			for( std::size_t index = 1; index + 1 < runner.m_moments.size( ); ++index ) {
				const std::int32_t tick = runner.m_moments[ index ].m_tick;
				const std::int32_t last = runner.m_moments[ index + 1 ].m_tick;
				if( !flying( runner, index ) )
					continue;
				for( const demos::bridge_box_t& bridge : scan.m_demo.m_bridges ) {
					if( bridge.m_source < 0 || bridge.m_tick > tick || ( bridge.m_until >= 0 && bridge.m_until <= tick ) || !hit( runner, index, { bridge.m_mins, bridge.m_maxs } ) )
						continue;
					const demos::gate_t* exit  = gate_of( scan.m_demo.m_gates, demos::gate_kind_t::portal, bridge.m_source, tick );
					const demos::gate_t* entry = exit ? paired( scan.m_demo.m_gates, *exit, tick ) : nullptr;
					if( !entry )
						continue;
					touch_t one = pair_touch( scan, thing_kind_t::bridge, tick, last, *entry, *exit );
					one.m_hit   = true;
					add( scan, one );
				}
				box_t body{ };
				if( partner_box( scan, tick, body ) && hit( runner, index, body ) && acts_after( scan, tick ) ) {
					touch_t one = body_touch( scan, tick, last );
					one.m_hit   = true;
					add( scan, one );
				}
			}
		}

		void carrier_touches( scan_t& scan ) {
			for( const demos::carrier_use_t& use : scan.m_demo.m_carriers ) {
				const demos::gate_t* exit  = use.m_player != scan.m_own && use.m_source >= 0 ? gate_of( scan.m_demo.m_gates, demos::gate_kind_t::portal, use.m_source, use.m_tick ) : nullptr;
				const demos::gate_t* entry = exit ? paired( scan.m_demo.m_gates, *exit, use.m_tick ) : nullptr;
				if( !entry )
					continue;
				const bool bridge = use.m_kind == demos::carrier_kind_t::bridge;
				// its own demo has a packet every 3 or 4 ticks, the ground all of them (take_grounds).
				const std::int32_t under = demos::ground_at( scan.m_runner, use.m_tick );
				std::int32_t       first = use.m_tick;
				while( bridge && under > 0 && first > std::max( exit->m_open, entry->m_open ) && demos::ground_at( scan.m_runner, first - 1 ) == under )
					--first;
				std::int32_t last = use.m_until < 0 ? std::max( scan.m_demo.m_last_server, use.m_tick ) : use.m_until;
				if( bridge && use.m_until >= 0 )
					last = over_until( scan, last, [ & ]( std::int32_t tick, box_t& out ) {
						return bridge_box( scan, use.m_source, tick, out );
					} );
				add( scan, pair_touch( scan, bridge ? thing_kind_t::bridge : thing_kind_t::funnel, first, last, *entry, *exit ) );
			}
		}

		void stands_on_partner( scan_t& scan ) {
			const std::vector< demos::track_ground_t >& grounds = scan.m_runner.m_grounds;
			for( std::size_t index = 0; index < grounds.size( ); ++index ) {
				if( grounds[ index ].m_entity != scan.m_own || !acts_after( scan, grounds[ index ].m_tick ) )
					continue;
				std::int32_t last = std::max( scan.m_demo.m_last_server, grounds[ index ].m_tick );
				if( index + 1 < grounds.size( ) )
					last = over_until( scan, grounds[ index + 1 ].m_tick, [ & ]( std::int32_t tick, box_t& out ) {
						return partner_box( scan, tick, out );
					} );
				add( scan, body_touch( scan, grounds[ index ].m_tick, last ) );
			}
		}

		// ---- through a gate it holds open ------------------------------------------------------

		void gate_touches( scan_t& scan, const demos::map_io_t& io ) {
			const replay_demo_t& demo = scan.m_demo;
			for( const demos::gate_t& gate : demo.m_gates ) {
				if( !waited_gate( gate.m_kind ) || gate.m_kind == demos::gate_kind_t::projector )
					continue;
				const std::vector< std::size_t > sources = behind( io, gate );
				const volume_t                   volume  = volume_of( gate, &io );
				for( const partner_outcome_t& outcome : demo.m_outcomes ) {
					if( outcome.m_kind != outcome_kind_t::press || !leads_to( io, sources, outcome.m_name, outcome.m_position ) )
						continue;
					const std::int32_t release = held_until( demo, outcome );
					const std::int32_t first   = release >= 0 && gate.m_open >= outcome.m_tick && gate.m_open <= release
					                                 ? first_meet( scan.m_runner.m_moments, volume, outcome.m_tick, release + 1 )
					                                 : none;
					if( first < 0 )
						continue;
					std::int32_t last = first;
					for( const demos::track_moment_t& moment : scan.m_runner.m_moments ) {
						if( moment.m_tick <= first )
							continue;
						if( !meets( volume, moment.m_position ) )
							break;
						last = moment.m_tick;
					}
					touch_t one      = touch( scan, thing_kind_t::gate, first, last );
					one.m_gates[ 0 ] = gate;
					one.m_volume     = volume;
					one.m_made       = outcome.m_tick;
					one.m_end        = release - outcome_early;
					add( scan, one );
				}
			}
		}

		// ---- takes what it holds, or let go of ---------------------------------------------------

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
			const bool moving = std::any_of( demo.m_drops.begin( ), demo.m_drops.end( ), [ & ]( const partner_drop_t& drop ) {
				return drop.m_entity == taken.m_entity && drop.m_from > last->m_from && drop.m_from <= taken.m_tick && taken.m_tick - drop.m_path.back( ).m_tick <= demos::catch_gap;
			} );
			return moving ? last : nullptr;
		}

		void object_touches( scan_t& scan ) {
			for( const demos::taken_t& taken : scan.m_demo.m_taken ) {
				const partner_held_t* held = handed( scan.m_demo, taken );
				if( !held )
					continue;
				touch_t one  = touch( scan, thing_kind_t::object, taken.m_tick, taken.m_tick );
				one.m_entity = taken.m_entity;
				one.m_made   = press_act( scan.m_demo, button_use, taken.m_tick <= held->m_to ? held->m_from : held->m_to );
				one.m_end    = moved_away( scan.m_demo, taken.m_tick, one.m_place );
				add( scan, one );
			}
		}

		// ---- the ties ------------------------------------------------------------------------------

		// uses: a keep's of portals.
		void tie( const scan_t& scan, tie_kind_t kind, const touch_t& touch, std::int32_t block, std::int32_t end, std::int32_t from, std::int32_t uses, std::vector< tie_t >& ties ) {
			tie_t one{ kind, touch, block, end, from, none, uses };
			// a pair's touch is all its trips the tie is about.
			const std::int32_t until = kind == tie_kind_t::keep ? block : touch.m_end < 0 ? std::numeric_limits< std::int32_t >::max( )
			                                                                              : touch.m_end;
			for( const touch_t& later : scan.m_touches ) {
				if( touch.m_kind == thing_kind_t::portals && later.m_first <= until && same_thing( later, touch ) )
					one.m_touch.m_last = std::max( one.m_touch.m_last, later.m_last );
			}
			one.m_landing = landing( scan, one.m_touch.m_last );
			ties.push_back( one );
		}

		// a sync's block: the partner's first tick on the ground in the runner's
		// flight before its act, else on the flight's takeoff; -1 for neither.
		std::int32_t sync_block( const scan_t& scan, std::int32_t from, std::int32_t act ) noexcept {
			for( std::int32_t tick = from + 1; tick < act; ++tick ) {
				if( stands( scan.m_demo.m_on_ground, tick ) )
					return tick;
			}
			return stands( scan.m_demo.m_on_ground, from ) ? from : none;
		}

		// a touch's ties, or why it has none. portals are kept once, however
		// often the runner went through them; the trips after its last stand
		// before their end have one ready.
		void add_ties( const scan_t& scan, const touch_t& touch, std::vector< tie_t >& ties, std::vector< untied_t >* untied ) {
			const bool         portals = touch.m_kind == thing_kind_t::portals;
			const std::int32_t from    = takeoff( scan, touch.m_first );
			const std::int32_t stood   = last_standing( scan, 0, touch.m_end );
			// through them before; in this flight; and since the partner stood.
			bool again{ }, same_flight{ }, flown_again{ };
			for( const touch_t& one : scan.m_touches ) {
				if( portals && one.m_first < touch.m_first && same_thing( one, touch ) ) {
					again = true;
					same_flight |= one.m_first > from;
					flown_again |= one.m_first > stood;
				}
			}
			const std::size_t before = ties.size( );
			// the act it did in the air, so with no tick to stand on where a
			// tie needs one: it stands before it jumps.
			std::int32_t flown = none;
			if( touch.m_end > touch.m_first && !flown_again ) {
				const std::int32_t block = stood >= touch.m_first ? stood : none;
				const auto         uses  = std::count_if( scan.m_touches.begin( ), scan.m_touches.end( ), [ & ]( const touch_t& one ) {
                    return portals && one.m_first <= block && same_thing( one, touch );
                } );
				if( block < 0 )
					flown = touch.m_end;
				else if( !again )
					tie( scan, tie_kind_t::keep, touch, block, touch.m_end, none, static_cast< std::int32_t >( uses ), ties );
			}
			if( from >= 0 && !same_flight && touch.m_made > from && touch.m_made <= touch.m_first ) {
				const std::int32_t block = sync_block( scan, from, touch.m_made );
				if( block >= 0 )
					tie( scan, tie_kind_t::sync, touch, block, touch.m_first, from, 0, ties );
				// the sync covers the partner's own takeoff too.
				flown = block >= 0 ? none : touch.m_made;
			}
			// let go of, and taken by a runner on the ground.
			const bool let_go = touch.m_kind == thing_kind_t::object && std::none_of( scan.m_demo.m_held.begin( ), scan.m_demo.m_held.end( ), [ & ]( const partner_held_t& held ) {
				                    return held.m_entity == touch.m_entity && held.m_from <= touch.m_first && held.m_to >= touch.m_first;
			                    } );
			if( let_go && from < 0 )
				flown = touch.m_made;
			const std::int32_t block = flown < 0 ? none : last_standing( scan, scan.m_demo.m_run_start + 1, flown );
			if( block >= 0 )
				tie( scan, tie_kind_t::ready, touch, block, flown, none, 0, ties );
			if( untied && !again && ties.size( ) == before )
				untied->push_back( { touch, flown < 0 ? why_kept : why_flew } );
		}
	}

	void build_relations( replay_demo_t& demo, const demos::map_io_t* io, const demos::robot_track_t& runner, const demos::robot_track_t& partner,
	                      std::vector< untied_t >* untied ) {
		demo.m_ties.clear( );
		scan_t scan{ demo, runner, partner, portal_owner( demo.m_robot ) };
		if( scan.m_own == 0 )
			return;
		std::vector< demos::demo_moment_t > moments( runner.m_moments.size( ) );
		std::transform( runner.m_moments.begin( ), runner.m_moments.end( ), moments.begin( ), []( const demos::track_moment_t& one ) {
			demos::demo_moment_t moment{ };
			moment.m_tick     = one.m_tick;
			moment.m_position = one.m_position;
			return moment;
		} );
		on_ground_ticks( moments, runner, scan.m_runner_stands );
		portal_touches( scan );
		carrier_touches( scan );
		stands_on_partner( scan );
		hits( scan );
		if( io )
			gate_touches( scan, *io );
		object_touches( scan );

		std::vector< tie_t > ties;
		for( const touch_t& touch : scan.m_touches )
			add_ties( scan, touch, ties, untied );
		std::stable_sort( ties.begin( ), ties.end( ), []( const tie_t& left, const tie_t& right ) {
			return left.m_block < right.m_block;
		} );
		demo.m_ties = std::move( ties );
	}

	// ---- the ties, played ------------------------------------------------------------------------

	namespace {
		// the runner stands near where the run's was from its landing after a tie's
		// touch until its next touch, and nowhere near where it was before.
		bool did_without( const replay_demo_t& demo, const tie_t& tie, const player_state_t& runner ) noexcept {
			if( tie.m_landing < 0 || !runner.m_grounded )
				return false;
			std::int32_t next = std::numeric_limits< std::int32_t >::max( );
			for( const tie_t& one : demo.m_ties ) {
				if( one.m_touch.m_first > tie.m_landing )
					next = std::min( next, one.m_touch.m_first );
			}
			return was_near( demo.m_runner_moments, tie.m_landing, next, runner.m_position, ready_reach ) &&
			       !was_near( demo.m_runner_moments, demo.m_runner_moments.front( ).m_tick, tie.m_touch.m_last, runner.m_position, ready_reach );
		}
	}

	namespace {
		// how near the run's runner came to a place from one tick to another.
		float nearest( const replay_demo_t& demo, std::int32_t from, std::int32_t to, const vector_t& place ) noexcept {
			float found = std::numeric_limits< float >::max( );
			for( std::int32_t tick = from; tick <= to; ++tick )
				found = std::min( found, away_at( demo.m_runner_moments, tick, place ) );
			return found;
		}

		// the runner is off on a sync's flight, not in a hop before it that comes by there.
		bool took_off( const replay_demo_t& demo, const tie_t& tie, const player_state_t& runner ) noexcept {
			return !runner.m_grounded && nearest( demo, tie.m_takeoff + 1, tie.m_touch.m_first, runner.m_position ) < nearest( demo, demo.m_run_start, tie.m_takeoff, runner.m_position );
		}
	}

	bool of_runner( const replay_demo_t& demo, const touch_t& touch ) noexcept {
		return touch.m_gates[ 0 ].m_owner != 0 && touch.m_gates[ 0 ].m_owner == 3 - portal_owner( demo.m_robot );
	}

	std::int32_t there_from( const replay_demo_t& demo, const touch_t& touch ) noexcept {
		return of_runner( demo, touch ) ? std::max( touch.m_gates[ 0 ].m_open, touch.m_gates[ 1 ].m_open ) : touch.m_made;
	}

	void follow_tie( const replay_demo_t& demo, const tie_t& tie, const player_state_t& runner, bool touching, tie_state_t& state ) noexcept {
		const touch_t& touch = tie.m_touch;
		state.m_trips += touching && touch.m_kind == thing_kind_t::portals;
		state.m_touching = touching;
		state.m_touched  = state.m_touched || touching;
		if( !runner.m_known )
			return;
		state.m_over = state.m_over || ( !touching && did_without( demo, tie, runner ) );
		// on from where they were, not to another part of it that is as near.
		const auto on = [ & ]( std::int32_t first, std::int32_t last ) {
			const std::int32_t at = state.m_along;
			state.m_along         = along( demo.m_runner_moments, at < 0 ? first : at, at < 0 ? last : std::min( at + along_ahead, last ), runner.m_position );
		};
		if( tie.m_kind == tie_kind_t::sync && ( state.m_along >= 0 || took_off( demo, tie, runner ) ) )
			on( tie.m_takeoff, touch.m_first );
		else if( tie.m_kind == tie_kind_t::keep && touching )
			on( touch.m_first, touch.m_last );
		// back at the takeoff, or never off it.
		if( tie.m_kind == tie_kind_t::sync && runner.m_grounded && state.m_along >= 0 &&
		    away_at( demo.m_runner_moments, tie.m_takeoff, runner.m_position ) <= away_at( demo.m_runner_moments, state.m_along, runner.m_position ) )
			state.m_along = none;
	}

	bool tie_holds( const replay_demo_t& demo, const tie_t& tie, const player_state_t& runner, std::int32_t tick, const tie_state_t& state ) noexcept {
		if( state.m_over || tick < tie.m_block || tick > last_held( tie ) )
			return false;
		const touch_t& touch = tie.m_touch;
		switch( tie.m_kind ) {
		case tie_kind_t::keep:
			if( !state.m_touched || state.m_trips < tie.m_uses )
				return true;
			// still at it, unless the run's was too: then until they are as far. what they took is theirs.
			return state.m_touching && touch.m_kind != thing_kind_t::object && ( touch.m_last <= tick || state.m_along < tick );
		case tie_kind_t::sync:
			return !state.m_touched && tick > state.m_along;
		case tie_kind_t::ready:
			return !in_time( demo.m_runner_moments, tick, touch.m_last, touch.m_end < 0 ? std::numeric_limits< std::int32_t >::max( ) : touch.m_end - touch.m_last, runner );
		}
		return false;
	}

	std::int32_t standing_tie( const replay_demo_t& demo, const player_state_t& runner, std::int32_t tick, const std::vector< tie_state_t >& states ) noexcept {
		for( std::size_t index = 0; stands( demo.m_on_ground, tick ) && index < demo.m_ties.size( ) && index < states.size( ); ++index ) {
			if( tie_holds( demo, demo.m_ties[ index ], runner, tick, states[ index ] ) )
				return static_cast< std::int32_t >( index );
		}
		return none;
	}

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
		}
		return "?";
	}
}
