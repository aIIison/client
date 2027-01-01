#include "compare.h"

#include "recorded_partner/partner_relations.h"
#include "recorded_partner/test_drive.h"
#include "vector_maths.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <limits>

namespace p2sr::partner_check {
	namespace {
		// where in its run the partner is looked for first, in moments from the one before: a little back, and far
		// enough on to pass a place its run waited at. anywhere else only when nothing there is near: after a death.
		constexpr std::size_t look_back{ 60 };
		constexpr std::size_t look_on{ 900 };

		// two buttons of one name are the same within this, in units.
		constexpr float same_button{ 64.0f };

		// the nearest of the run's moments from first up to end; of equally near ones, the one closest to from.
		std::size_t nearest( const std::vector< demos::track_moment_t >& run, const vector_t& place, std::size_t first,
		                     std::size_t end, std::size_t from ) noexcept {
			std::size_t best     = from;
			float       best_off = apart( run[ from ].m_position, place );

			for( std::size_t index = first; index < end; ++index ) {
				const float off    = apart( run[ index ].m_position, place );
				const auto  away   = std::llabs( static_cast< long long >( index ) - static_cast< long long >( from ) );
				const auto  before = std::llabs( static_cast< long long >( best ) - static_cast< long long >( from ) );

				if( off < best_off || ( off == best_off && away < before ) ) {
					best     = index;
					best_off = off;
				}
			}

			return best;
		}

		const demos::track_moment_t& moment_at( const std::vector< demos::track_moment_t >& moments,
		                                        std::int32_t                                tick ) noexcept {
			const auto found = std::lower_bound( moments.begin( ), moments.end( ), tick,
			                                     []( const demos::track_moment_t& one, std::int32_t at ) {
				                                     return one.m_tick < at;
			                                     } );

			return found == moments.end( ) ? moments.back( ) : *found;
		}

		bool run_crouched( const demos::robot_track_t& run, std::int32_t tick ) noexcept {
			const std::int32_t reach = recorded_partner::crouch_ticks;

			for( std::int32_t near = tick - reach; near <= tick + reach; ++near ) {
				if( moment_at( run.m_moments, near ).m_ducked )
					return true;
			}

			return false;
		}

		// a difference of a stretch of ticks goes on, or a new one starts.
		void stretch( std::vector< difference_t >& out, int& open, kind_t kind, bool differs, std::int32_t tick,
		              std::int32_t run_tick, float off ) {
			if( !differs ) {
				open = -1;
				return;
			}

			if( open < 0 ) {
				open = static_cast< int >( out.size( ) );
				out.push_back( { kind, tick, tick, run_tick, off, {} } );
				return;
			}

			difference_t& one = out[ static_cast< std::size_t >( open ) ];
			one.m_last        = tick;
			one.m_off         = std::max( one.m_off, off );
		}

		// the run's tick the partner was at on a tick of the session.
		std::int32_t run_tick_of( const session_t& session, const std::vector< std::int32_t >& ticks,
		                          std::int32_t tick ) noexcept {
			const auto&       moments = session.m_partner.m_moments;
			const std::size_t index   = static_cast< std::size_t >( &moment_at( moments, tick ) - moments.data( ) );

			return ticks[ index ];
		}

		bool same_thing( const change_t& one, const change_t& other ) noexcept {
			return one.m_down == other.m_down && one.m_name == other.m_name &&
			       apart( one.m_position, other.m_position ) <= same_button;
		}

		std::string worded( const change_t& change ) {
			if( change.m_position.m_x == 0.0f && change.m_position.m_y == 0.0f && change.m_position.m_z == 0.0f )
				return ( change.m_down ? "picked up " : "let go of " ) + change.m_name;

			return ( change.m_down ? "pressed " : "released " ) + change.m_name;
		}
	}

	std::vector< std::int32_t > follow( const demos::robot_track_t& session, const demos::robot_track_t& run ) {
		std::vector< std::int32_t > ticks;
		std::size_t                 at = 0;

		if( run.m_moments.empty( ) )
			return ticks;

		const std::size_t count = run.m_moments.size( );

		for( const demos::track_moment_t& moment : session.m_moments ) {
			const std::size_t first = at > look_back ? at - look_back : 0;
			std::size_t       found = nearest( run.m_moments, moment.m_position, first,
			                                   std::min( count, at + look_on ), at );

			if( apart( run.m_moments[ found ].m_position, moment.m_position ) > off_units ) {
				const std::size_t anywhere = nearest( run.m_moments, moment.m_position, 0, count, at );

				if( apart( run.m_moments[ anywhere ].m_position, moment.m_position ) <= off_units )
					found = anywhere;
			}

			at = found;
			ticks.push_back( run.m_moments[ at ].m_tick );
		}

		return ticks;
	}

	std::vector< difference_t > compare( const session_t& session, const run_t& run ) {
		std::vector< difference_t >       out;
		const std::vector< std::int32_t > ticks = follow( session.m_partner, run.m_partner );

		if( ticks.empty( ) )
			return out;

		// its place and its crouch.
		int off_open    = -1;
		int crouch_open = -1;

		for( std::size_t index = 0; index < ticks.size( ); ++index ) {
			const demos::track_moment_t& moment = session.m_partner.m_moments[ index ];
			const float                  off    = apart( moment.m_position, moment_at( run.m_partner.m_moments, ticks[ index ] ).m_position );

			const bool crouched = moment.m_ducked && demos::ground_at( session.m_partner, moment.m_tick ) < 0 &&
			                      !run_crouched( run.m_partner, ticks[ index ] );

			stretch( out, off_open, kind_t::off, off > off_units, moment.m_tick, ticks[ index ], off );
			stretch( out, crouch_open, kind_t::crouch, crouched, moment.m_tick, ticks[ index ], 0.0f );
		}

		// what was pressed and held, up to as far as the partner got in its run.
		const std::int32_t  reached = *std::max_element( ticks.begin( ), ticks.end( ) );
		std::vector< bool > used( session.m_partner_changes.size( ) );

		for( const change_t& wanted : run.m_partner_changes ) {
			if( wanted.m_tick > reached )
				continue;

			// the partner's, at this place of its run.
			bool done = false;

			for( std::size_t index = 0; index < used.size( ) && !done; ++index ) {
				const change_t& change = session.m_partner_changes[ index ];

				done = !used[ index ] && same_thing( change, wanted ) &&
				       std::abs( run_tick_of( session, ticks, change.m_tick ) - wanted.m_tick ) <= recorded_partner::hit_gap;

				used[ index ] = used[ index ] || done;
			}

			if( done )
				continue;

			// or who did it otherwise, and when.
			const change_t* player = nullptr;

			for( const change_t& change : session.m_player_changes ) {
				if( same_thing( change, wanted ) &&
				    ( !player || std::abs( run_tick_of( session, ticks, change.m_tick ) - wanted.m_tick ) <
				                     std::abs( run_tick_of( session, ticks, player->m_tick ) - wanted.m_tick ) ) )
					player = &change;
			}

			std::string text = "its run " + worded( wanted ) + ", the partner didn't there";

			if( player )
				text += "; the player did at session tick " + std::to_string( player->m_tick );

			out.push_back( { kind_t::missing, -1, -1, wanted.m_tick, 0.0f, text } );
		}

		for( std::size_t index = 0; index < used.size( ); ++index ) {
			const change_t& change = session.m_partner_changes[ index ];

			if( !used[ index ] )
				out.push_back( { kind_t::extra, change.m_tick, change.m_tick, run_tick_of( session, ticks, change.m_tick ), 0.0f,
				                 "the partner " + worded( change ) + ", its run didn't there" } );
		}

		return out;
	}
}
