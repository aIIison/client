#include "attempt_stats.h"

#include "checkpoints.h"
#include "display_format.h"
#include "hud/hud.h"
#include "text.h"

#include <algorithm>
#include <cstdio>

// builds the attempt stats view from the store and binds it into a screen.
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
		    { "median", ui_value_t::text, offsetof( stats_view_t, m_median ), sizeof( stats_view_t::m_median ) },
		    { "has_median", ui_value_t::toggle, offsetof( stats_view_t, m_has_median ), 0 },
		    { "median_note", ui_value_t::text, offsetof( stats_view_t, m_median_note ),
		      sizeof( stats_view_t::m_median_note ) },
		    { "best", ui_value_t::text, offsetof( stats_view_t, m_best ), sizeof( stats_view_t::m_best ) },
		    { "has_best", ui_value_t::toggle, offsetof( stats_view_t, m_has_best ), 0 },
		    { "has_reset_map", ui_value_t::toggle, offsetof( stats_view_t, m_has_reset_map ), 0 },
		    { "resets", ui_value_t::integer, offsetof( stats_view_t, m_resets ), 0 },
		    { "reset_note", ui_value_t::text, offsetof( stats_view_t, m_reset_note ),
		      sizeof( stats_view_t::m_reset_note ) },
		};

		template < std::size_t count >
		constexpr std::size_t field_count( const ui_field_t ( & )[ count ] ) noexcept {
			return count;
		}

		// the faster of two times, either of which may be missing.
		std::int32_t faster( std::int32_t best, std::int32_t ticks ) noexcept {
			if( ticks == no_time )
				return best;

			return best == no_time || ticks < best ? ticks : best;
		}

		// the reset map: the segments with a reset, their shares and bars.
		void build_reset_map( const stats_input_t& input, stats_view_t& view ) noexcept {
			// a route without splits is one segment: every reset ended in
			// it, so there is nothing to break down.
			const std::size_t split_count = input.m_splits ? input.m_split_count : 0;
			view.m_has_reset_map          = input.m_resets != nullptr && split_count > 0;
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

			// no resets yet: no rows either.
			view.m_resets = static_cast< std::int32_t >( std::min< std::uint64_t >( total, 0x7FFFFFFF ) );

			if( total == 0 )
				return;

			// the segments that have some, by name.
			std::array< hud::reset_row_t, reset_segment_count > named{ };

			const std::size_t count = hud::reset_rows( counts, input.m_splits, split_count, named.data( ),
			                                           named.size( ) );
			if( count == 0 )
				return;

			// which one has the most?
			std::size_t most{ };

			for( std::size_t index = 1; index < count; ++index ) {
				if( named[ index ].m_count > named[ most ].m_count )
					most = index;
			}

			// a row each: its name, count, share and bar.
			const auto highest = static_cast< std::uint64_t >( named[ most ].m_count );

			for( std::size_t index = 0; index < count; ++index ) {
				reset_map_row_t&    row    = view.m_reset_rows[ index ];
				const std::uint64_t resets = static_cast< std::uint64_t >( named[ index ].m_count );
				copy_text( row.m_name, named[ index ].m_name );
				std::snprintf( row.m_count, sizeof( row.m_count ), "%u", static_cast< unsigned >( resets ) );
				display::format_share( resets, total, row.m_share, sizeof( row.m_share ) );

				// a bar always shows, however short next to the longest.
				row.m_width = std::max( 2, static_cast< std::int32_t >( resets * 100 / highest ) );
				row.m_most  = index == most;
			}

			view.m_reset_row_count = count;

			// "·" is U+00B7.
			const reset_map_row_t& top = view.m_reset_rows[ most ];
			std::snprintf( view.m_reset_note, sizeof( view.m_reset_note ), "Most resets: %s \xC2\xB7 %s", top.m_name,
			               top.m_share );
		}
	}

	void build_stats( const stats_input_t& input, stats_view_t& view ) noexcept {
		view = { };

		// attempts, finishes and the rate, run and practice alike.
		const chamber_stats_t& chamber = input.m_chamber;
		view.m_has_attempts            = chamber.m_attempts > 0;
		std::snprintf( view.m_attempts, sizeof( view.m_attempts ), "%u",
		               static_cast< unsigned >( chamber.m_attempts ) );

		if( view.m_has_attempts ) {
			display::format_count( chamber.m_finished, chamber.m_attempts, view.m_finished, sizeof( view.m_finished ) );
			display::format_share( chamber.m_finished, chamber.m_attempts, view.m_rate, sizeof( view.m_rate ) );
		}
		else {
			copy_text( view.m_finished, display::missing_text );
			copy_text( view.m_rate, display::missing_text );
		}

		// the median of the finished run-mode times the store keeps, as the
		// chamber panel's runs tab names it, and the best. without
		// attempts the empty state says so, once.
		const std::size_t  timed  = input.m_history ? input.m_history_count : 0;
		const std::int32_t median = median_ticks( input.m_history, timed );
		view.m_has_median         = median != no_time;
		display::format_time( median, view.m_median, sizeof( view.m_median ) );

		if( !view.m_has_attempts )
			copy_text( view.m_median_note, "" );
		else if( timed == 0 )
			copy_text( view.m_median_note, "No finished runs yet" );
		else if( timed == 1 )
			copy_text( view.m_median_note, "Median of 1 finished run" );
		else
			std::snprintf( view.m_median_note, sizeof( view.m_median_note ),
			               timed >= max_store_history ? "Median of the last %u finished runs"
			                                          : "Median of %u finished runs",
			               static_cast< unsigned >( timed ) );

		// the best finished run, the player's own or another timer's
		// imported ones: the local PB, the fastest kept finish, and
		// the PB when it isn't the boards' time (so an imported one).
		std::int32_t best = chamber.m_local_pb_ticks;

		for( std::size_t index = 0; index < timed; ++index )
			best = faster( best, input.m_history[ index ] );

		if( chamber.m_pb_ticks != chamber.m_board_pb_ticks )
			best = faster( best, chamber.m_pb_ticks );

		view.m_has_best = best != no_time;
		display::format_time( best, view.m_best, sizeof( view.m_best ) );

		build_reset_map( input, view );
	}

	void read_stats( const Store* store, const char* map, const char* category, stats_view_t& view ) {
		stats_input_t input{ };
		input.m_chamber = { no_time, 0, 0, 0, 0, no_time, no_time, no_time };

		if( !store || !map || !category ) {
			build_stats( input, view );
			return;
		}

		// the chamber's numbers and its finished times.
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

		if( input.m_chamber.m_pb_ticks == no_time &&
		    std::any_of( splits.begin( ), splits.begin( ) + static_cast< std::ptrdiff_t >( input.m_split_count ),
		                 [ & ]( const split_t& split ) { return player_split( split.m_name, player ); } ) )
			input.m_split_count = 0;

		// where its resets ended.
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
		return ui.bind_list( model, "stats_view", view_fields, field_count( view_fields ), &m_view,
		                     sizeof( stats_view_t ), &m_rows ) &&
		       ui.bind_list( model, "stats_reset_rows", reset_fields, field_count( reset_fields ),
		                     m_view.m_reset_rows.data( ), sizeof( reset_map_row_t ), &m_view.m_reset_row_count );
	}

	void StatsView::unbind( ) {
		m_sources = { };
		m_view    = { };
	}

	void StatsView::show( const char* map, const char* category ) {
		read_stats( m_sources.m_store, map, category, m_view );
	}
}
