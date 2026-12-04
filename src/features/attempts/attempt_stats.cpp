#include "attempt_stats.h"

#include "checkpoints.h"
#include "display_format.h"
#include "hud/hud.h"
#include "text.h"

#include <algorithm>
#include <cstdio>

namespace p2sr::attempts {
	namespace {
		const ui_field_t reset_fields[]{
		    { "name", ui_value_t::text, offsetof( reset_map_row_t, m_name ), sizeof( reset_map_row_t::m_name ) },
		    { "count", ui_value_t::text, offsetof( reset_map_row_t, m_count ), sizeof( reset_map_row_t::m_count ) },
		    { "share", ui_value_t::text, offsetof( reset_map_row_t, m_share ), sizeof( reset_map_row_t::m_share ) },
		    { "width", ui_value_t::integer, offsetof( reset_map_row_t, m_width ), 0 },
		    { "most", ui_value_t::toggle, offsetof( reset_map_row_t, m_most ), 0 },
		};

		const ui_field_t view_fields[]{
		    { "attempts", ui_value_t::text, offsetof( stats_view_t, m_attempts ), sizeof( stats_view_t::m_attempts ) },
		    { "finished", ui_value_t::text, offsetof( stats_view_t, m_finished ), sizeof( stats_view_t::m_finished ) },
		    { "rate", ui_value_t::text, offsetof( stats_view_t, m_rate ), sizeof( stats_view_t::m_rate ) },
		    { "has_attempts", ui_value_t::toggle, offsetof( stats_view_t, m_has_attempts ), 0 },
		    { "average", ui_value_t::text, offsetof( stats_view_t, m_average ), sizeof( stats_view_t::m_average ) },
		    { "has_average", ui_value_t::toggle, offsetof( stats_view_t, m_has_average ), 0 },
		    { "average_note", ui_value_t::text, offsetof( stats_view_t, m_average_note ), sizeof( stats_view_t::m_average_note ) },
		    { "best", ui_value_t::text, offsetof( stats_view_t, m_best ), sizeof( stats_view_t::m_best ) },
		    { "has_best", ui_value_t::toggle, offsetof( stats_view_t, m_has_best ), 0 },
		    { "has_reset_map", ui_value_t::toggle, offsetof( stats_view_t, m_has_reset_map ), 0 },
		    { "resets", ui_value_t::integer, offsetof( stats_view_t, m_resets ), 0 },
		    { "reset_note", ui_value_t::text, offsetof( stats_view_t, m_reset_note ), sizeof( stats_view_t::m_reset_note ) },
		};

		template < std::size_t count >
		constexpr std::size_t field_count( const ui_field_t ( & )[ count ] ) noexcept {
			return count;
		}

		// a share of a whole in whole percent, rounded to the nearest; a
		// share that rounds to nothing still shows it isn't: "<1%".
		void format_share( std::uint64_t part, std::uint64_t whole, char* buffer, std::size_t size ) noexcept {
			const std::uint64_t percent = whole ? ( part * 100 + whole / 2 ) / whole : 0;
			if( percent == 0 && part > 0 )
				copy_text( buffer, size, "<1%" );
			else
				std::snprintf( buffer, size, "%u%%", static_cast< unsigned >( percent ) );
		}

		// the reset map: the segments with a reset, their shares and bars.
		void build_reset_map( const stats_input_t& input, stats_view_t& view ) noexcept {
			view.m_has_reset_map = input.m_resets != nullptr;
			if( !view.m_has_reset_map )
				return;

			// the HUD's names for the segments: past the last kept, a reset
			// counts in the last.
			attempt_counts_t counts{ };
			for( std::size_t segment = 0; segment < input.m_reset_segments; ++segment )
				counts.m_resets[ std::min( segment, reset_segment_count - 1 ) ] += input.m_resets[ segment ];

			std::uint64_t total{ };
			for( const std::uint32_t count : counts.m_resets )
				total += count;
			view.m_resets = static_cast< std::int32_t >( std::min< std::uint64_t >( total, 0x7FFFFFFF ) );
			if( total == 0 )
				return;

			std::array< hud::reset_row_t, reset_segment_count > named{ };
			const std::size_t                                   split_count = input.m_splits ? input.m_split_count : 0;
			std::size_t                                         count       = hud::reset_rows( counts, input.m_splits, split_count, named.data( ), named.size( ) );
			if( count == 0 ) {
				// without splits the whole chamber is one segment.
				copy_text( named[ 0 ].m_name, "End" );
				named[ 0 ].m_count = static_cast< std::int32_t >( counts.m_resets[ 0 ] );
				count              = 1;
			}

			std::size_t most{ };
			for( std::size_t index = 1; index < count; ++index ) {
				if( named[ index ].m_count > named[ most ].m_count )
					most = index;
			}

			const auto highest = static_cast< std::uint64_t >( named[ most ].m_count );
			for( std::size_t index = 0; index < count; ++index ) {
				reset_map_row_t&    row    = view.m_reset_rows[ index ];
				const std::uint64_t resets = static_cast< std::uint64_t >( named[ index ].m_count );
				copy_text( row.m_name, named[ index ].m_name );
				std::snprintf( row.m_count, sizeof( row.m_count ), "%u", static_cast< unsigned >( resets ) );
				format_share( resets, total, row.m_share, sizeof( row.m_share ) );
				// a bar always shows, however short next to the longest.
				row.m_width = std::max( 2, static_cast< std::int32_t >( resets * 100 / highest ) );
				row.m_most  = index == most;
			}
			view.m_reset_row_count = count;

			// "·" is U+00B7.
			const reset_map_row_t& top = view.m_reset_rows[ most ];
			std::snprintf( view.m_reset_note, sizeof( view.m_reset_note ), "Most resets: %s \xC2\xB7 %s", top.m_name, top.m_share );
		}
	}

	std::int32_t mean_ticks( const std::int32_t* ticks, std::size_t count ) noexcept {
		if( !ticks || count == 0 )
			return no_time;

		std::int64_t total{ };
		for( std::size_t index = 0; index < count; ++index )
			total += ticks[ index ];

		const auto whole = static_cast< std::int64_t >( count );
		return static_cast< std::int32_t >( ( total + whole / 2 ) / whole );
	}

	void build_stats( const stats_input_t& input, stats_view_t& view ) noexcept {
		view = { };

		// attempts, finishes and the rate, run and practice alike.
		const chamber_stats_t& chamber = input.m_chamber;
		view.m_has_attempts            = chamber.m_attempts > 0;
		std::snprintf( view.m_attempts, sizeof( view.m_attempts ), "%u", static_cast< unsigned >( chamber.m_attempts ) );
		if( view.m_has_attempts ) {
			display::format_count( chamber.m_finished, chamber.m_attempts, view.m_finished, sizeof( view.m_finished ) );
			attempt_counts_t counts{ };
			counts.m_attempts = chamber.m_attempts;
			counts.m_finished = chamber.m_finished;
			std::snprintf( view.m_rate, sizeof( view.m_rate ), "%u%%", static_cast< unsigned >( finish_rate( counts ) ) );
		} else {
			copy_text( view.m_finished, display::missing_text );
			copy_text( view.m_rate, display::missing_text );
		}

		// the average of the finished run-mode times the store keeps, and the best.
		const std::size_t  timed   = input.m_history ? input.m_history_count : 0;
		const std::int32_t average = mean_ticks( input.m_history, timed );
		view.m_has_average         = average != no_time;
		display::format_time( average, view.m_average, sizeof( view.m_average ) );
		if( timed == 0 )
			copy_text( view.m_average_note, "No finished runs yet" );
		else if( timed == 1 )
			copy_text( view.m_average_note, "Average of 1 finished run" );
		else
			std::snprintf( view.m_average_note, sizeof( view.m_average_note ), timed >= max_store_history ? "Average of the last %u finished runs" : "Average of %u finished runs",
			               static_cast< unsigned >( timed ) );

		view.m_has_best = chamber.m_local_pb_ticks != no_time;
		display::format_time( chamber.m_local_pb_ticks, view.m_best, sizeof( view.m_best ) );

		build_reset_map( input, view );
	}

	void read_stats( const Store* store, const char* map, const char* category, stats_view_t& view ) {
		stats_input_t input{ };
		input.m_chamber = { no_time, 0, 0, 0, 0, no_time, no_time, no_time };
		if( !store || !map || !category ) {
			build_stats( input, view );
			return;
		}

		std::array< std::int32_t, max_store_history >    history{ };
		std::array< split_t, max_store_splits >          splits{ };
		std::array< std::uint32_t, reset_segment_count > counts{ };
		store->chamber( map, category, input.m_chamber );
		input.m_history       = history.data( );
		input.m_history_count = store->history( map, category, history.data( ), history.size( ) );

		// the segments are named after the PB's splits, else the golds'.
		input.m_splits      = splits.data( );
		input.m_split_count = store->pb_splits( map, category, splits.data( ), splits.size( ) );
		if( input.m_split_count == 0 )
			input.m_split_count = store->gold_splits( map, category, splits.data( ), splits.size( ) );

		// a coop chamber's golds aren't in the order its splits are reached
		// (checkpoints.h), so without a PB its segments have no names.
		player_split_t player{ };
		if( input.m_chamber.m_pb_ticks == no_time && std::any_of( splits.begin( ), splits.begin( ) + static_cast< std::ptrdiff_t >( input.m_split_count ), [ & ]( const split_t& split ) {
			    return player_split( split.m_name, player );
		    } ) )
			input.m_split_count = 0;

		input.m_resets         = counts.data( );
		input.m_reset_segments = store->reset_segments( map, category, counts.data( ), counts.size( ) );

		build_stats( input, view );
	}

	bool StatsView::bind( const sources_t& sources, ui_model_t model ) {
		if( !sources.m_ui || model == invalid_model )
			return false;

		m_sources = sources;
		m_view    = { };

		// one row of numbers and the reset map's rows: two of the model's
		// variables, which a screen has few of (UiBackend::max_variables).
		Ui& ui = *m_sources.m_ui;
		return ui.bind_list( model, "stats_view", view_fields, field_count( view_fields ), &m_view, sizeof( stats_view_t ), &m_rows ) &&
		       ui.bind_list( model, "stats_reset_rows", reset_fields, field_count( reset_fields ), m_view.m_reset_rows.data( ), sizeof( reset_map_row_t ), &m_view.m_reset_row_count );
	}

	void StatsView::unbind( ) {
		m_sources = { };
		m_view    = { };
	}

	void StatsView::show( const char* map, const char* category ) {
		read_stats( m_sources.m_store, map, category, m_view );
	}
}
