#pragma once

#include "hud/hud_element.h"
#include "takeover.h"

#include <cstdint>

// what a takeover shows over the game: a HUD line with the point's name, the time left until the player has the
// controls and the tries so far, and a cover over the picture while the run hurries there. both fade in and out.
namespace p2sr::takeover {
	class TakeoverHud : public hud::HudElement< TakeoverHud > {
	public:
		static constexpr const char* cover_id{ "takeover_cover" };

		TakeoverHud( );

		bool join( Ui& ui, hud::Hud& hud ) override;
		void remove( ) override;

		// every frame while the run plays: only what changed is formatted.
		void show( const takeover_view_t& view );

	private:
		bool held( const hud::hud_frame_t& ) const override {
			return !m_line;
		}

		// the cover names the point too.
		bool read_elsewhere( ) const override {
			return m_covered;
		}

		void update( const hud::hud_frame_t& frame ) override;
		void show_line( const takeover_view_t& view );
		void show_tries( const takeover_view_t& view );

		// what shows now.
		bool         m_cover_added{ };
		bool         m_covered{ };
		bool         m_line{ };
		std::int32_t m_ticks{ no_time };
		std::int32_t m_tries{ };
		std::int32_t m_best_gap{ no_time };

		// both documents read these. they stay as they are while those fade out.
		char m_name[ 64 ]{ };
		char m_time[ 16 ]{ };
		bool m_has_time{ };
		char m_history[ 48 ]{ };  // the tries so far; "" for the first
	};
}
