#pragma once

#include "hud/hud.h"
#include "takeover.h"
#include "ui.h"

#include <cstdint>

// what a takeover shows over the game: a HUD line with the point's name, the time left until the player has the
// controls and the tries so far, and a cover over the picture while the run hurries there. both fade in and out.
namespace p2sr::takeover {
	class TakeoverHud {
	public:
		static constexpr const char* element_id{ "takeover" };
		static constexpr const char* document{ "screens/hud/takeover.rml" };
		static constexpr const char* cover_id{ "takeover_cover" };
		static constexpr const char* cover_document{ "screens/hud/takeover_cover.rml" };

		TakeoverHud( ) = default;
		~TakeoverHud( );
		TakeoverHud( const TakeoverHud& )            = delete;
		TakeoverHud& operator=( const TakeoverHud& ) = delete;

		bool install( Ui& ui, hud::HudRegistry& registry );
		void remove( );

		bool installed( ) const noexcept {
			return m_registry != nullptr;
		}

		// every frame while the run plays: only what changed is formatted.
		void show( const takeover_view_t& view );

	private:
		void show_line( const takeover_view_t& view );
		void show_tries( const takeover_view_t& view );
		void show_sample( bool on );

		Ui*               m_ui{ };
		hud::HudRegistry* m_registry{ };
		ui_model_t        m_model{ invalid_model };
		bool              m_cover_added{ };

		// what shows now.
		bool         m_line{ };
		bool         m_sample{ };  // an example shows while no run plays (the HUD editor)
		bool         m_covered{ };
		std::int32_t m_ticks{ no_time };
		std::int32_t m_tries{ };
		std::int32_t m_best_gap{ no_time };

		// bound to both documents. they stay as they are while those fade out.
		char m_name[ 64 ]{ };
		char m_time[ 16 ]{ };
		bool m_has_time{ };
		char m_history[ 48 ]{ };  // the tries so far; "" for the first
	};
}
