#pragma once

#include "attempts.h"
#include "store.h"
#include "ui.h"

#include <array>
#include <cstddef>
#include <cstdint>

// the attempt stats view (#614): for one chamber or fullgame category, its
// attempts, finishes and finish rate, the average and best of its finished
// times, and the reset map, where its reset attempts ended by split. All
// from the store's history. Its markup is the p2sr-attempt-stats template
// (ui/screens/attempt_stats/attempt_stats.rml); StatsView binds it into a
// screen's model, as the CM chamber panel's Stats tab and the Fullgame
// screen's stats card do. It is built when a screen shows it or the store
// changes, never per frame. Everything on the game thread.
namespace p2sr::attempts {
	// one row of the reset map: a segment, named by the split it heads for,
	// and the reset attempts that ended in it.
	struct reset_map_row_t {
		char         m_name[ max_store_split_name ];
		char         m_count[ 16 ];  // "34"
		char         m_share[ 8 ];   // of every reset: "34%"
		std::int32_t m_width;        // the bar, in percent of the segment with the most
		bool         m_most;         // the segment with the most resets (the first of a tie)
	};

	// the view as the template shows it; every value formatted.
	struct stats_view_t {
		char                                               m_attempts[ 16 ];  // "211"
		char                                               m_finished[ 32 ];  // "16 / 211"; "—" without attempts
		char                                               m_rate[ 8 ];       // "7%"; "—" without attempts
		bool                                               m_has_attempts;
		char                                               m_average[ 16 ];  // "—" without a finished time
		bool                                               m_has_average;
		char                                               m_average_note[ 48 ];  // "Average of 16 finished runs"
		char                                               m_best[ 16 ];          // "—" without a finished time
		bool                                               m_has_best;
		bool                                               m_has_reset_map;  // where resets ended is known
		std::int32_t                                       m_resets;         // reset attempts, every one in the map
		std::array< reset_map_row_t, reset_segment_count > m_reset_rows;
		std::size_t                                        m_reset_row_count;
		char                                               m_reset_note[ 96 ];  // "Most often before Chapter 3 · 34%"
	};

	// what a view is built from: the store's numbers for the chamber.
	struct stats_input_t {
		chamber_stats_t     m_chamber;  // attempts, finished and the best finished run-mode time
		const std::int32_t* m_history;  // finished run-mode times, oldest first
		std::size_t         m_history_count;
		// reset attempts by the number of splits they reached (0 the first
		// segment); null when the store doesn't say. the last counts every
		// attempt that got further.
		const std::uint32_t* m_resets;
		std::size_t          m_reset_segments;
		const split_t*       m_splits;  // the route's splits, to name the segments
		std::size_t          m_split_count;
	};

	// the mean of times, rounded to the nearest tick; no_time without one.
	std::int32_t mean_ticks( const std::int32_t* ticks, std::size_t count ) noexcept;

	// the view of input; the reset map's segments with a reset, in route
	// order, named as the HUD names them (hud::reset_rows), and the one with
	// the most marked. a chamber without splits has one segment, "End".
	void build_stats( const stats_input_t& input, stats_view_t& view ) noexcept;

	// where a chamber's reset attempts ended, by the number of splits they
	// reached, as the store will read it (#618): the number of counts filled.
	using reset_source_fn_t = std::size_t ( * )( void* context, const char* map, const char* category, std::uint32_t* counts, std::size_t capacity );

	struct reset_source_t {
		reset_source_fn_t m_read;  // null: the view has no reset map
		void*             m_context;
	};

	// the view of a chamber from the store (null: an empty view), map and
	// category as the store keeps them (a fullgame run under its first
	// map): its numbers, its history, its PB's splits (else its golds) to
	// name the segments, and resets' counts when it has a source. cache
	// reads only; a screen calls it when it shows the view or the store
	// changed, never per frame.
	void read_stats( const Store* store, const reset_source_t& resets, const char* map, const char* category, stats_view_t& view );

	// the view bound into a screen's model: stats_view, one row of its
	// numbers, and stats_reset_rows.
	class StatsView {
	public:
		struct sources_t {
			Ui*            m_ui;
			const Store*   m_store;  // may be null: an empty view
			reset_source_t m_resets;
		};

		StatsView( )                             = default;
		StatsView( const StatsView& )            = delete;
		StatsView& operator=( const StatsView& ) = delete;

		// false when the UI refused any of it. the model must outlive the binding.
		bool bind( const sources_t& sources, ui_model_t model );
		void unbind( );

		// reads the chamber from the store (read_stats); null for none. the
		// screen publishes.
		void show( const char* map, const char* category );

		const stats_view_t& view( ) const noexcept {
			return m_view;
		}

	private:
		sources_t    m_sources{ };
		stats_view_t m_view{ };
		std::size_t  m_rows{ 1 };  // stats_view always has its one row
	};
}
