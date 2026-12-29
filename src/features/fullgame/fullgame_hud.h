#pragma once

#include "display_format.h"
#include "fullgame.h"
#include "hud/hud_element.h"

#include <cstddef>
#include <cstdint>

// the fullgame HUD element: the category with its PB, the run's time with its delta to the PB, the last split with a
// short gold highlight, and the category's sum of best.
namespace p2sr::fullgame {
	class FullgameHud : public hud::HudElement< FullgameHud > {
	public:
		FullgameHud( );

		// it goes with the full game timer.
		void install( ) override;

		// -- as last shown, for the tests --

		const char* time_text( ) const noexcept {
			return m_time;
		}

		const char* split_text( ) const noexcept {
			return m_split;
		}

		const char* split_time_text( ) const noexcept {
			return m_split_time;
		}

		const char* delta_text( ) const noexcept {
			return m_delta;
		}

		// empty while the category has none.
		const char* pb_text( ) const noexcept {
			return m_pb;
		}

		const char* sum_of_best_text( ) const noexcept {
			return m_sum_of_best;
		}

		// the last split set a gold, and its row is lit up right now.
		bool gold( ) const noexcept {
			return m_gold;
		}

		bool flash( ) const noexcept {
			return m_flash;
		}

	private:
		const Timer& timer( ) const noexcept;

		bool held( const hud::hud_frame_t& frame ) const override;
		void update( const hud::hud_frame_t& frame ) override;

		// the last split, its delta and the sum of best.
		void show_splits( double now );
		void show_last_split( );
		void show_pb( );

		// no splits were shown yet.
		static constexpr std::size_t no_splits{ static_cast< std::size_t >( -1 ) };

		// what the texts were made from.
		const category_t* m_shown_category{ };
		std::int32_t      m_shown_ticks{ -1 };
		std::size_t       m_shown_splits{ no_splits };
		std::int32_t      m_shown_pb{ no_time };

		// what the document reads.
		char                  m_category[ 64 ]{ };
		char                  m_time[ 16 ]{ "0.00" };
		display::time_parts_t m_time_parts{ };  // m_time as the document shows it
		char                  m_pb[ 16 ]{ };
		char                  m_split[ 64 ]{ };
		char                  m_split_time[ 16 ]{ };
		char                  m_delta[ 16 ]{ };
		bool                  m_delta_ahead{ };
		bool                  m_delta_behind{ };
		bool                  m_gold{ };
		char                  m_sum_of_best[ 16 ]{ "\xE2\x80\x94" };

		// a gold lights its row up for a moment, if the player wants that.
		std::int32_t m_gold_flash{ };
		bool         m_flash{ };
		double       m_flash_until{ };
	};
}
