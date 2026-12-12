#include "split_pills.h"

#include "display_format.h"
#include "text.h"

#include <cstddef>

namespace p2sr {
	void pill_view( const timer::player_pill_t& pill, pill_view_t& view, float interval_per_tick ) noexcept {
		view         = { };
		view.m_shown = pill.m_split[ 0 ] != '\0';
		if( !view.m_shown )
			return;

		// before the player is there: what they are measured against, muted.
		view.m_reached = pill.m_ticks != no_time;
		if( !view.m_reached ) {
			display::format_time( pill.m_compare, view.m_text, sizeof( view.m_text ), interval_per_tick );
			return;
		}

		view.m_gold = pill.m_gold;
		std::int64_t centiseconds{ };
		if( !timer::delta_centiseconds( pill.m_ticks, pill.m_compare, centiseconds, interval_per_tick ) ) {
			display::format_time( pill.m_ticks, view.m_text, sizeof( view.m_text ), interval_per_tick );
			return;
		}

		timer::format_delta_centiseconds( centiseconds, view.m_text, sizeof( view.m_text ) );
	}

	void pill_fields( std::size_t blue_offset, std::size_t orange_offset, ui_field_t* fields ) noexcept {
		constexpr const char* names[ 2 ][ 4 ]{ { "blue", "blue_shown", "blue_reached", "blue_gold" }, { "orange", "orange_shown", "orange_reached", "orange_gold" } };
		const std::size_t     offsets[ 2 ]{ blue_offset, orange_offset };
		for( std::size_t player = 0; fields && player < 2; ++player ) {
			ui_field_t* out = fields + player * 4;
			const auto  at  = offsets[ player ];
			out[ 0 ]        = { names[ player ][ 0 ], ui_value_t::text, at + offsetof( pill_view_t, m_text ), sizeof( pill_view_t::m_text ) };
			out[ 1 ]        = { names[ player ][ 1 ], ui_value_t::toggle, at + offsetof( pill_view_t, m_shown ), 0 };
			out[ 2 ]        = { names[ player ][ 2 ], ui_value_t::toggle, at + offsetof( pill_view_t, m_reached ), 0 };
			out[ 3 ]        = { names[ player ][ 3 ], ui_value_t::toggle, at + offsetof( pill_view_t, m_gold ), 0 };
		}
	}
}
