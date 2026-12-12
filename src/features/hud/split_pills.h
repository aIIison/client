#pragma once

#include "timer/timer.h"
#include "ui.h"

#include <cstddef>

// the coop players' pills on a split row (#1101): "B -0.12" in blue and
// "O +0.05" in orange after the split's name, each that player's delta
// against the same player's split in the comparison. The HUD's split list
// and the finish screen's Splits tab show them the same way; this is what
// they bind. Nothing here allocates.
namespace p2sr {
	// one player's pill as a row shows it.
	struct pill_view_t {
		char m_text[ 16 ];  // reached: the delta ("-0.12"), their time without a comparison; else the comparison's time or "—"
		bool m_shown;       // the row has this player's split
		bool m_reached;     // the player reached it; else the pill is muted
		bool m_ahead;       // reached faster than the same player in the comparison
		bool m_behind;      // reached slower
		bool m_gold;        // their segment to it set a gold
	};

	// a player at a row (timer::row_players) as its pill.
	void pill_view( const timer::player_pill_t& pill, pill_view_t& view, float interval_per_tick = default_interval_per_tick ) noexcept;

	// a list row's pill fields for Ui::bind_list, from its two pills'
	// offsets in the row: "blue", "blue_shown", "blue_reached",
	// "blue_ahead", "blue_behind", "blue_gold" and the same for "orange".
	inline constexpr std::size_t pill_field_count{ 12 };
	void                         pill_fields( std::size_t blue_offset, std::size_t orange_offset, ui_field_t* fields ) noexcept;
}
