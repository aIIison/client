#include "split_pills.h"

#include "display_format.h"
#include "text.h"

#include <cstddef>

namespace p2sr {
	void pill_view( const timer::player_pill_t& pill, pill_view_t& view, float interval_per_tick ) noexcept {
		view = { };

		// has the row this player's split?
		view.m_shown = pill.m_split[ 0 ] != '\0';
		if( !view.m_shown )
			return;

		view.m_reached  = pill.m_ticks != no_time;
		view.m_compared = pill.m_compare != no_time;

		// a delta or a dash: before the player is there, or without the same player
		// in the comparison, there is none, and it is never gold.
		std::int64_t centiseconds{ };
		const bool   known = view.m_reached &&
		                   timer::delta_centiseconds( pill.m_ticks, pill.m_compare, centiseconds, interval_per_tick );
		if( !known ) {
			copy_text( view.m_text, display::missing_text );
			return;
		}

		view.m_gold = pill.m_gold;

		timer::format_delta_centiseconds( centiseconds, view.m_text, sizeof( view.m_text ) );
	}

	void pill_fields( std::size_t blue_offset, std::size_t orange_offset, ui_field_t* fields ) noexcept {
		constexpr const char* names[ 2 ][ 4 ]{ { "blue", "blue_shown", "blue_reached", "blue_gold" },
		                                       { "orange", "orange_shown", "orange_reached", "orange_gold" } };
		const std::size_t     offsets[ 2 ]{ blue_offset, orange_offset };

		for( std::size_t player = 0; fields && player < 2; ++player ) {
			const auto&       ids = names[ player ];
			const std::size_t at  = offsets[ player ];
			ui_field_t*       out = fields + player * 4;
			out[ 0 ]              = { ids[ 0 ], ui_value_t::text, at + offsetof( pill_view_t, m_text ),
			                          sizeof( pill_view_t::m_text ) };
			out[ 1 ]              = { ids[ 1 ], ui_value_t::toggle, at + offsetof( pill_view_t, m_shown ), 0 };
			out[ 2 ]              = { ids[ 2 ], ui_value_t::toggle, at + offsetof( pill_view_t, m_reached ), 0 };
			out[ 3 ]              = { ids[ 3 ], ui_value_t::toggle, at + offsetof( pill_view_t, m_gold ), 0 };
		}
	}
}
