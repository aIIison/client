#pragma once

#include "hud_element.h"

#include <array>
#include <cstddef>
#include <cstdint>

// an element that shows three of the player's numbers: the position, the angles or the velocity. each axis has a switch,
// and they share their decimal places.
namespace p2sr::hud {
	class ReadoutElement : public HudElementBase {
	public:
		// an axis as shown, "" before it first showed.
		const char* text( std::size_t axis ) const noexcept {
			return m_axes[ axis ].m_text;
		}

		void report( Report& report ) const override;

	protected:
		ReadoutElement( const char* id, const char* label ) : HudElementBase( id, label ) {
		}

		// said in the constructor: its axes, whose names in the document are their options' ids, then how it looks.
		void axes( const option_t& first, const option_t& second, const option_t& third );
		void look( );

		// what the axes read, false while it isn't known.
		virtual bool read( const player_state_t& player, vector_t& value ) = 0;

	private:
		void update( const hud_frame_t& frame ) override;

		std::array< readout_axis_t, 3 > m_axes{ };
		std::array< std::int32_t, 3 >   m_shows{ };  // the axes' options
		std::int32_t                    m_decimals{ };
		std::size_t                     m_shown_decimals{ };
	};
}
