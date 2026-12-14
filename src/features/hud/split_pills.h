#pragma once

#include "timer/timer.h"
#include "ui.h"

#include <cstddef>

// the coop players' pills on a split row (#1101, #1127): "-0.12" in a blue
// pill and "+0.05" in an orange one on a line under the split's name, by
// colour only and always blue first, each that player's own delta against
// the same player's split in the comparison. A pill only ever holds a
// delta: the comparison's time is the row's target (split_row_t), never a
// pill's. The HUD's split list and the finish screen's Splits tab show
// them the same way; this is what they bind. Nothing here allocates.
namespace p2sr {
	// one player's pill as a row shows it.
	struct pill_view_t {
		char m_text[ 16 ];  // reached with a comparison: the delta ("-0.12"); else "—"
		bool m_shown;       // the row has this player's split
		bool m_reached;     // the player reached it; else the pill is muted
		bool m_compared;    // the comparison has this player's split
		bool m_gold;        // their segment to it set a gold; only with a delta
	};

	// a player at a row (timer::row_players) as its pill.
	void pill_view( const timer::player_pill_t& pill, pill_view_t& view, float interval_per_tick = default_interval_per_tick ) noexcept;

	// a list row's pill fields for Ui::bind_list, from its two pills'
	// offsets in the row: "blue", "blue_shown", "blue_reached",
	// "blue_gold" and the same for "orange".
	inline constexpr std::size_t pill_field_count{ 8 };
	void                         pill_fields( std::size_t blue_offset, std::size_t orange_offset, ui_field_t* fields ) noexcept;
}
