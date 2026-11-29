#pragma once

#include "events.h"

#include <cstddef>
#include <cstdint>

namespace p2sr {

	// hide_workshop: the stock menu's workshop and puzzle maker entry points
	// (Community Test Chambers, Play Community Maps, Watch Playtests) are
	// hidden at runtime with vgui's own SetVisible. nothing in the game's
	// files changes; the menu builds its buttons from the DLC's .res files
	// and this hides them by name once they exist (docs/re/frontend.md).
	class HideWorkshop {
	public:
		// the panel names this hides, from portal2_dlc2's mainmenu.res and
		// mainmenu_new.res.
		static constexpr const char* panel_names[]{ "BtnCommunity", "BtnPlayCommunityMaps", "BtnPlaytestDemos" };

		// true when the running OS has the values it needs (Windows for now; the Linux
		// signatures are empty until the port, #16).
		static bool supported( ) noexcept;

		~HideWorkshop( );

		// listens to frames; the game's interfaces are looked up on the game
		// thread once the engine is there. false on an unsupported OS.
		bool install( Events& events );
		void remove( );

		void set_enabled( bool enabled ) noexcept {
			m_enabled = enabled;
		}

		// how many panels it has hidden so far.
		std::uint32_t hidden( ) const noexcept {
			return m_hidden;
		}

		// whether a panel with this name is one to hide.
		static bool is_workshop_panel( const char* name ) noexcept;

	private:
		static void on_frame( void* context, const frame_event_t& event );

		bool connect( ) noexcept;
		void hide_in_tree( ) noexcept;

		Events*       m_events{ };
		void*         m_panel{ };        // vgui2's IPanel
		void*         m_engine_vgui{ };  // the engine's IEngineVGui
		bool          m_connected{ };
		bool          m_unavailable{ };  // an interface is missing: stays off
		bool          m_enabled{ true };
		std::uint32_t m_frames{ };
		std::uint32_t m_hidden{ };
	};

}
