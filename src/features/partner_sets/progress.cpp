#include "progress.h"

#include "display_format.h"

#include <algorithm>

namespace p2sr::partner_sets {
	std::int32_t percent_of( const state_t& state ) noexcept {
		if( state.m_phase != phase_t::downloading || state.m_runs == 0 )
			return 0;

		const double current = state.m_total == 0 ? 0.0
		                                          : static_cast< double >( state.m_received ) /
		                                                static_cast< double >( state.m_total );
		const double done    = static_cast< double >( state.m_finished ) + ( std::min )( current, 1.0 );
		const double share   = 100.0 * done / static_cast< double >( state.m_runs );

		return static_cast< std::int32_t >( ( std::min )( share, 100.0 ) );
	}

	std::uint32_t revision_of( const state_t& state ) noexcept {
		const std::size_t counts[]{
		    state.m_runs,
		    state.m_finished,
		    state.m_downloaded,
		    static_cast< std::size_t >( percent_of( state ) ),
		};

		// each has its own place in the number, as none is over 100.
		std::uint32_t revision = static_cast< std::uint32_t >( state.m_phase );

		for( const std::size_t count : counts )
			revision = revision * 101 + static_cast< std::uint32_t >( count );

		return revision;
	}

	std::string progress_text( const state_t& state, std::size_t failed_levels ) {
		if( state.m_phase == phase_t::checking )
			return "Looking for the demos on this PC";

		if( state.m_phase == phase_t::downloading ) {
			const std::size_t run = ( std::min )( state.m_finished + 1, state.m_runs );

			return "Run " + std::to_string( run ) + " of " + std::to_string( state.m_runs ) + display::middle_dot +
			       std::to_string( percent_of( state ) ) + "%";
		}

		if( state.m_runs == 0 )
			return "All demos are on this PC";

		// what is left, and how big it is.
		char size[ 24 ];
		display::format_size( static_cast< std::int64_t >( state.m_bytes ), size, sizeof( size ) );

		const std::string left = failed_levels > 0
		                             ? display::count_text( failed_levels, "level", "levels" ) + " couldn't be downloaded"
		                             : display::count_text( state.m_runs, "run", "runs" ) + " to download";

		return left + display::middle_dot + size;
	}

	std::string runners_text( const level_t& level ) {
		std::string names;

		if( !level.m_run )
			return names;

		for( const auto& runner : level.m_run->m_runners )
			names += ( names.empty( ) ? "" : " & " ) + runner.m_name;

		return names;
	}
}
