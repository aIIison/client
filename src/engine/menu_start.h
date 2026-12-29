#pragma once

#include <cstdint>
#include <string>

namespace p2sr {

	// what a frame does with a start that waits for the menu.
	enum class menu_step_t {
		wait,     // nothing to do yet, or nothing waits
		start,    // start it now
		expired,  // the menu never came: the start is dropped
	};

	// a chamber or a demo asked for while a map runs, which the game only starts well from its menu. its owner leaves
	// the map, and this says when the menu is there: on the second frame in a row at it.
	class MenuStart {
	public:
		// frames a start waits for the menu before it is dropped.
		static constexpr std::uint32_t max_wait_frames{ 600 };

		// waits for the menu to start what is named; a newer start replaces it. false when the name is empty.
		bool queue( const char* name );

		// one frame; at_menu: no map is connected or loading. after start or expired nothing waits, but name( ) stays
		// until the next queue.
		menu_step_t frame( bool at_menu ) noexcept;

		void clear( ) noexcept;

		bool pending( ) const noexcept {
			return m_pending;
		}

		const char* name( ) const noexcept {
			return m_name.c_str( );
		}

	private:
		std::string   m_name;
		bool          m_pending{ };
		std::uint32_t m_frames{ };       // frames since it was queued
		std::uint32_t m_menu_frames{ };  // frames in a row at the menu
	};

}
