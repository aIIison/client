#include "load_log.h"

#include "client.h"
#include "console.h"
#include "core_start.h"
#include "game_display.h"
#include "loading_screen.h"
#include "ui_backend.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdio>

namespace p2sr::loading {
	namespace {
		// how many entries the frame and bar logs put on a line.
		constexpr std::size_t entries_per_line{ 10 };

		double milliseconds( std::int64_t microseconds ) noexcept {
			return static_cast< double >( microseconds ) / 1000.0;
		}

		bool logs_frames( const Client& client ) {
			return console_details( ) || client.test_mode( );
		}
	}

	bool present_screen( void* client ) {
		return static_cast< Client* >( client )->get< GameDisplay >( ).render( ).present_ui( present_interval_us );
	}

	std::uint32_t presents_seen( void* ) {
		return UiBackend::instance( ).present_stats( ).m_presents;
	}

	// once per load, at its end: the traced presents one by one. each is its time from the trace's start in ms and how
	// opaque the covering screen was on it (1000 is fully), then "s" where it faded in over a still of the frame before
	// the load, and "*" for one off the arming thread.
	void log_frames( const Client& client, const char* what ) {
		if( !logs_frames( client ) )
			return;

		// a gap frame is one below 1000 without a still: the engine's own drawing showed through.
		const UiBackend&      backend = UiBackend::instance( );
		const present_stats_t stats   = backend.present_stats( );
		const std::size_t     count   = std::min< std::size_t >( stats.m_presents, PresentTrace::max_frames );

		early_log( "[p2sr] frames %s: %u presents, %u gap frames (below 1000 without a still), %u fading in over a "
		           "still, %u off the game thread",
		           what, static_cast< unsigned >( stats.m_presents ), static_cast< unsigned >( stats.m_uncovered ),
		           static_cast< unsigned >( stats.m_stilled ), static_cast< unsigned >( stats.m_other_thread ) );

		// then each present, a few to a line.
		for( std::size_t first = 0; first < count; first += entries_per_line ) {
			const std::size_t end = std::min( count, first + entries_per_line );
			char              line[ 400 ];
			std::size_t       used = 0;

			// used counts what an entry would have taken, so a full line ends the loop.
			for( std::size_t index = first; index < end && used < sizeof( line ); ++index ) {
				const present_frame_t frame = backend.present_frame( index );

				const int written = std::snprintf( line + used, sizeof( line ) - used, "%s+%.1f %u%s%s",
				                                   index == first ? "" : ", ", milliseconds( frame.m_us ),
				                                   static_cast< unsigned >( frame.m_opacity ), frame.m_still ? "s" : "",
				                                   frame.m_thread ? "*" : "" );

				used += written > 0 ? static_cast< std::size_t >( written ) : 0;
			}

			early_log( "[p2sr] frames %s #%u: %s", what, static_cast< unsigned >( first ), line );
		}
	}

	// a loading or boot screen's bar step by step, each step presented before the next: its largest step and longest
	// stand-still, then each step's time in ms, the bar and the engine's stage. gap_us is the load's longest gap
	// between the engine's progress calls, or -1.
	void log_bar( const Client& client, const char* what, const ProgressBar& bar, std::int64_t gap_us ) {
		if( !logs_frames( client ) )
			return;

		// how it moved, over all.
		const bar_sample_t* samples = bar.samples( );
		const std::size_t   count   = bar.sample_count( );
		const bar_motion_t  motion  = bar.motion( );

		early_log( "[p2sr] bar %s: %u steps, largest step %.2f, longest still %.1f ms, longest engine gap %.1f ms",
		           what, static_cast< unsigned >( count ), static_cast< double >( motion.m_max_step ),
		           milliseconds( motion.m_max_still_us ), milliseconds( gap_us ) );

		// then each step, a few to a line.
		for( std::size_t first = 0; first < count; first += entries_per_line ) {
			const std::size_t end = std::min( count, first + entries_per_line );
			char              line[ 400 ];
			std::size_t       used = 0;

			// used counts what an entry would have taken, so a full line ends the loop.
			for( std::size_t index = first; index < end && used < sizeof( line ); ++index ) {
				const bar_sample_t& sample = samples[ index ];

				const int written = std::snprintf( line + used, sizeof( line ) - used, "%s+%.1f %.2f s%d",
				                                   index == first ? "" : ", ", milliseconds( sample.m_us ),
				                                   static_cast< double >( sample.m_bar ),
				                                   static_cast< int >( sample.m_stage ) );

				used += written > 0 ? static_cast< std::size_t >( written ) : 0;
			}

			early_log( "[p2sr] bar %s #%u: %s", what, static_cast< unsigned >( first ), line );
		}
	}
}
