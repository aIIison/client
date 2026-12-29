#include "livesplit_match.h"

#include "store_schema.h"
#include "text.h"

#include <algorithm>
#include <climits>
#include <cstdlib>
#include <unordered_map>
#include <utility>

// what the import brings from a file's times: the splits, the PB history and every dated attempt.
namespace p2sr::livesplit_import {
	namespace {
		// the PB's time at each matched split, and the golds that are a whole split's.
		void add_splits( const lss_run_t& run, const route_t& route, const std::vector< std::int32_t >& match,
		                 import_plan_t& plan ) {
			const std::size_t count = std::min( run.m_segments.size( ), match.size( ) );
			std::int32_t      last  = no_time;

			for( std::size_t index = 0; index < count; ++index ) {
				const lss_segment_t& segment = run.m_segments[ index ];
				const std::int32_t   split   = match[ index ];
				if( split == skipped || static_cast< std::size_t >( split ) >= route.m_count )
					continue;

				const char* name = route.m_splits[ split ].m_name;

				// the PB's times only ever go up.
				if( segment.m_pb_ticks != no_time && segment.m_pb_ticks > last ) {
					split_t pb{ };
					copy_text( pb.m_name, name );
					pb.m_ticks = segment.m_pb_ticks;
					plan.m_pb_splits.push_back( pb );
					last = segment.m_pb_ticks;
				}

				// the segment is its split's whole segment only when it starts
				// where the split's does.
				const bool whole = index == 0 ? split == 0
				                              : match[ index - 1 ] != skipped && match[ index - 1 ] == split - 1;
				if( whole && segment.m_gold_ticks != no_time ) {
					split_t gold{ };
					copy_text( gold.m_name, name );
					gold.m_ticks = segment.m_gold_ticks;
					plan.m_golds.push_back( gold );
				}
			}
		}

		// one entry of the PB history.
		void add_pb( import_plan_t& plan, std::int32_t ticks, std::int32_t previous_ticks, std::int64_t set_at ) {
			pb_t pb{ };
			copy_text( pb.m_map, plan.m_import.m_map );
			copy_text( pb.m_category, plan.m_import.m_category );
			pb.m_ticks          = ticks;
			pb.m_previous_ticks = previous_ticks;
			pb.m_set_at         = set_at;
			plan.m_history.push_back( pb );
		}

		// the PB history, newest first, and how many attempts finished. attempts is in id order.
		void add_history( const std::vector< lss_attempt_t >& attempts, import_plan_t& plan ) {
			std::int32_t best = no_time;
			std::int64_t latest{ };

			// each finished attempt that beat every one before it, oldest first.
			for( const lss_attempt_t& attempt : attempts ) {
				latest = std::max( latest, attempt.m_ended_at );

				if( attempt.m_ticks == no_time )
					continue;

				++plan.m_import.m_finished;

				if( best != no_time && attempt.m_ticks >= best )
					continue;

				add_pb( plan, attempt.m_ticks, best, attempt.m_ended_at );
				best = attempt.m_ticks;
			}

			// the PB too when the history no longer holds it.
			const std::int32_t pb_ticks = plan.m_import.m_pb_ticks;
			if( pb_ticks != no_time && ( best == no_time || pb_ticks < best ) )
				add_pb( plan, pb_ticks, best, latest );

			std::reverse( plan.m_history.begin( ), plan.m_history.end( ) );

			if( plan.m_history.size( ) > max_store_history )
				plan.m_history.resize( max_store_history );
		}

		// the attempts and finishes only counted: the dated ones come as attempts of their own (build_attempts).
		void count_attempts( const lss_run_t& run, const std::vector< lss_attempt_t >& attempts,
		                     splits_import_t& import ) {
			std::uint32_t own_attempts{ };
			std::uint32_t own_finished{ };

			for( const lss_attempt_t& attempt : attempts ) {
				if( !dated( attempt ) )
					continue;

				++own_attempts;
				own_finished += attempt.m_ticks != no_time ? 1 : 0;
			}

			// the file's count, or the listed ones when there are more.
			import.m_attempts = std::max< std::uint32_t >( run.m_attempt_count,
			                                               static_cast< std::uint32_t >( attempts.size( ) ) ) -
			                    own_attempts;
			import.m_finished = std::min( import.m_finished - own_finished, import.m_attempts );
		}
	}

	void build_import( const lss_run_t& run, const fullgame::category_t& category, const char* store_key,
	                   const route_t& route, const std::vector< std::int32_t >& match, import_plan_t& plan ) {
		plan                    = { };
		splits_import_t& import = plan.m_import;
		copy_text( import.m_source, store_source );
		copy_text( import.m_map, category.m_first_map );
		copy_text( import.m_category, store_key );
		import.m_pb_ticks = run.m_segments.empty( ) ? no_time : run.m_segments.back( ).m_pb_ticks;

		add_splits( run, route, match, plan );

		// the history and the counts go by the attempts in id order.
		std::vector< lss_attempt_t > attempts = run.m_attempts;
		std::stable_sort(
		    attempts.begin( ), attempts.end( ),
		    []( const lss_attempt_t& left, const lss_attempt_t& right ) { return left.m_id < right.m_id; } );

		add_history( attempts, plan );
		count_attempts( run, attempts, import );
	}

	bool dated( const lss_attempt_t& attempt ) noexcept {
		return attempt.m_started_at > 0 || attempt.m_ended_at > 0;
	}

	namespace {
		// when an attempt started and ended; a missing one is the other.
		std::int64_t started( const lss_attempt_t& attempt ) noexcept {
			return attempt.m_started_at > 0 ? attempt.m_started_at : attempt.m_ended_at;
		}

		std::int64_t ended( const lss_attempt_t& attempt ) noexcept {
			return std::max( attempt.m_ended_at, started( attempt ) );
		}

		// the sessions of attempts (start, end) in start order.
		std::uint32_t count_sessions( const std::vector< std::pair< std::int64_t, std::int64_t > >& spans ) noexcept {
			std::uint32_t sessions{ };
			std::int64_t  last_end{ };

			for( const auto& [ start, end ] : spans ) {
				if( sessions == 0 || start - last_end > session_gap_seconds )
					++sessions;

				last_end = std::max( last_end, end );
			}

			return sessions;
		}
	}

	// count the dated attempts and collect their spans.
	history_summary_t summarize_history( const lss_run_t& run ) {
		history_summary_t                                      summary{ };
		std::vector< std::pair< std::int64_t, std::int64_t > > spans;

		for( const lss_attempt_t& attempt : run.m_attempts ) {
			if( !dated( attempt ) )
				continue;

			++summary.m_attempts;
			summary.m_finished += attempt.m_ticks != no_time ? 1 : 0;

			// as group_sessions sees it: a finished run ends with its time.
			const std::int64_t start = started( attempt );
			spans.emplace_back( start, attempt.m_ticks != no_time ? start + attempt.m_ticks / store_ticks_per_second
			                                                      : ended( attempt ) );
		}

		std::sort( spans.begin( ), spans.end( ) );

		// sessions and the first and last start, from the spans in order.
		summary.m_resets   = summary.m_attempts - summary.m_finished;
		summary.m_sessions = count_sessions( spans );

		if( !spans.empty( ) ) {
			summary.m_first_at = spans.front( ).first;
			summary.m_last_at  = spans.back( ).first;
		}

		return summary;
	}

	// -- the attempts --

	namespace {
		// the attempts that say when they were, oldest first.
		std::vector< const lss_attempt_t* > dated_attempts( const lss_run_t& run ) {
			std::vector< const lss_attempt_t* > attempts;

			for( const lss_attempt_t& attempt : run.m_attempts ) {
				if( dated( attempt ) )
					attempts.push_back( &attempt );
			}

			std::stable_sort( attempts.begin( ), attempts.end( ),
			                  []( const lss_attempt_t* left, const lss_attempt_t* right ) {
				                  return started( *left ) < started( *right );
			                  } );

			return attempts;
		}

		// a segment an attempt has no time for.
		constexpr std::int32_t absent{ INT32_MIN };

		// the segment times of attempts, one attempt after the other, and how many segments each one got to.
		struct segment_times_t {
			std::vector< std::int32_t > m_times;
			std::vector< std::size_t >  m_reached;
		};

		segment_times_t read_segment_times( const lss_run_t& run, const std::vector< const lss_attempt_t* >& attempts ) {
			// the place each attempt's id has.
			std::unordered_map< std::int32_t, std::size_t > by_id;
			by_id.reserve( attempts.size( ) );

			for( std::size_t index = 0; index < attempts.size( ); ++index )
				by_id.emplace( attempts[ index ]->m_id, index );

			const std::size_t width = run.m_segments.size( );
			segment_times_t   out;
			out.m_times.assign( attempts.size( ) * width, absent );
			out.m_reached.assign( attempts.size( ), 0 );

			// fill the times in, and note how far each attempt got.
			for( std::size_t segment = 0; segment < width; ++segment ) {
				for( const lss_time_t& time : run.m_segments[ segment ].m_history ) {
					const auto found = by_id.find( time.m_attempt );
					if( found == by_id.end( ) )
						continue;

					std::size_t& reached = out.m_reached[ found->second ];
					reached              = std::max( reached, segment + 1 );

					out.m_times[ found->second * width + segment ] = time.m_ticks;
				}
			}

			return out;
		}

		// an attempt's splits: the cumulative time at each matched one of its first count segments. a skipped split's
		// time counts in the next one's segment. returns the last of those times.
		std::int32_t add_attempt_splits( const history_source_t& source, const std::int32_t* times, std::size_t count,
		                                 imported_attempt_t& out, std::vector< split_t >& splits ) {
			std::int32_t cumulative = 0;
			std::int32_t latest     = 0;

			for( std::size_t segment = 0; segment < count; ++segment ) {
				const std::int32_t time  = times[ segment ];
				const bool         known = time != absent && time != no_time;
				if( known ) {
					cumulative += time;
					latest = cumulative;
				}

				const std::int32_t split = source.m_match[ segment ];
				if( split == skipped || static_cast< std::size_t >( split ) >= source.m_route.m_count ||
				    out.m_split_count >= max_store_splits )
					continue;

				split_t& at = splits.emplace_back( );
				copy_text( at.m_name, source.m_route.m_splits[ split ].m_name );
				at.m_ticks = known ? cumulative : no_time;
				++out.m_split_count;
			}

			return latest;
		}
	}

	void build_attempts( const history_source_t& source, std::vector< imported_attempt_t >& attempts,
	                     std::vector< split_t >& splits ) {
		const std::vector< const lss_attempt_t* > dated_ones = dated_attempts( source.m_run );
		const segment_times_t                     times      = read_segment_times( source.m_run, dated_ones );

		const std::size_t width = source.m_run.m_segments.size( );
		const std::size_t count = std::min( width, source.m_match.size( ) );
		attempts.reserve( attempts.size( ) + dated_ones.size( ) );

		// one attempt of the client's per dated one.
		for( std::size_t index = 0; index < dated_ones.size( ); ++index ) {
			const lss_attempt_t& attempt  = *dated_ones[ index ];
			const bool           finished = attempt.m_ticks != no_time;
			imported_attempt_t   out{ };
			copy_text( out.m_attempt.m_map, source.m_category.m_first_map );
			copy_text( out.m_attempt.m_category, source.m_store_key );
			out.m_attempt.m_result     = finished ? attempt_result_t::finished : attempt_result_t::reset;
			out.m_attempt.m_started_at = started( attempt );
			out.m_attempt.m_coop       = source.m_category.m_coop;
			out.m_first_split          = static_cast< std::uint32_t >( splits.size( ) );

			// a reset one has the splits it reached.
			const std::size_t   last   = finished ? count : std::min( times.m_reached[ index ], count );
			const std::int32_t* own    = times.m_times.data( ) + index * width;
			const std::int32_t  latest = add_attempt_splits( source, own, last, out, splits );

			// a reset's time: how long it ran, wall clock, and at least its last split.
			const std::int64_t ran   = ( ended( attempt ) - started( attempt ) ) * store_ticks_per_second;
			const auto         clock = static_cast< std::int32_t >( std::min< std::int64_t >( ran, INT32_MAX ) );
			out.m_attempt.m_ticks    = finished ? attempt.m_ticks : std::max( latest, clock );
			attempts.push_back( out );
		}
	}

	std::uint32_t group_sessions( std::vector< imported_attempt_t >& attempts ) {
		// in start order.
		std::stable_sort( attempts.begin( ), attempts.end( ),
		                  []( const imported_attempt_t& left, const imported_attempt_t& right ) {
			                  return left.m_attempt.m_started_at < right.m_attempt.m_started_at;
		                  } );
		std::uint32_t sessions{ };
		std::int64_t  last_end{ };

		// a long enough break starts the next session.
		for( imported_attempt_t& attempt : attempts ) {
			const std::int64_t start = attempt.m_attempt.m_started_at;
			if( sessions == 0 || start - last_end > session_gap_seconds )
				++sessions;

			attempt.m_session = sessions - 1;
			last_end          = std::max( last_end, start + attempt.m_attempt.m_ticks / store_ticks_per_second );
		}

		return sessions;
	}

	bool offset_differs( const lss_run_t& run, std::int32_t start_ticks ) noexcept {
		return std::abs( run.m_offset_ticks - start_ticks ) > static_cast< std::int32_t >( store_ticks_per_second );
	}
}
