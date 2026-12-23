#pragma once

#include "abi.h"
#include "console_commands.h"
#include "detour.h"
#include "portal2_context.h"

#include <atomic>
#include <cstdint>

namespace p2sr {
	namespace sdk {
		class IVEngineClient;
	}

	// one split-screen slot's viewport, as the client's layout keeps it. the layout never writes the last
	// field.
	struct splitscreen_rect_t {
		std::int32_t m_x;
		std::int32_t m_y;
		std::int32_t m_width;
		std::int32_t m_height;
		std::int32_t m_unused;
	};

	// gives the controlled slot (0 or 1) the whole screen, and the other a viewport of 1 by 1 past its
	// corner, as the game's ss_force_primary_fullscreen leaves the second slot.
	void fullscreen_rects( int controlled, std::int32_t x, std::int32_t y, std::int32_t width, std::int32_t height,
	                       splitscreen_rect_t ( &rects )[ 2 ] ) noexcept;

	// while the row is on in split-screen coop, the game's ss_pipsplit is held at pipsplit_held, and the
	// player's own value kept to put back. at 1, the game's default, the client treats the second slot as a
	// picture in the picture, which squeezes the shown robot's view. 2 lays out the same slots without that
	// (docs/re/splitscreen.md, IsPIP).
	struct pipsplit_hold_t {
		bool         m_holding{ };
		std::int32_t m_saved{ };
	};

	inline constexpr std::int32_t pipsplit_held{ 2 };

	// the value to set ss_pipsplit to this frame, or -1 for none: pipsplit_held while wanted, and the kept
	// value once it no longer is. a player who has it at pipsplit_held already isn't held.
	std::int32_t pipsplit_step( bool wanted, std::int32_t current, pipsplit_hold_t& hold ) noexcept;

	// ss_fullscreen_active (docs/re/splitscreen.md): in split-screen coop the robot in_forceuser gives the
	// keyboard and mouse to fills the screen, and the other's view isn't shown. the client's layout runs on
	// every load, respawn and ss_force_primary_fullscreen change, and is detoured: once it has laid out two
	// local players, the controlled slot gets the whole screen, and the HUD follows. a switch of robots
	// needs a new layout (relayout_command). online coop's partner view (+remote_view) is left alone.
	class SplitscreenFullscreen {
	public:
		// makes the game lay the slots out again, which it does whenever this cvar changes: to 1 and back
		// to its stock 0.
		static constexpr const char* relayout_command{ "ss_force_primary_fullscreen 1; ss_force_primary_fullscreen 0" };

		SplitscreenFullscreen( ) = default;
		~SplitscreenFullscreen( );
		SplitscreenFullscreen( const SplitscreenFullscreen& )            = delete;
		SplitscreenFullscreen& operator=( const SplitscreenFullscreen& ) = delete;

		// detours the layout. false, changing nothing, when a signature isn't on this OS or doesn't match.
		bool install( const portal2_modules_t& modules, const ConsoleCommandRegistry& commands );
		void remove( );

		// takes effect at the next layout (relayout_command).
		void set_enabled( bool enabled ) noexcept {
			m_enabled.store( enabled, std::memory_order_relaxed );
		}

		bool enabled( ) const noexcept {
			return m_enabled.load( std::memory_order_relaxed );
		}

		bool installed( ) const noexcept {
			return m_layout.installed( );
		}

		// once per frame, on the game thread: holds ss_pipsplit or puts it back, and lays the slots out
		// again when that changed it. with the row off and nothing held it costs a branch.
		void frame( sdk::IVEngineClient* engine_client );

		// puts the player's ss_pipsplit back now, before the fix comes out.
		void release( sdk::IVEngineClient* engine_client );

	private:
		using layout_fn_t = void*(P2SR_CDECL*)( int count, int x, int y, int width, int height );

		static void* P2SR_CDECL Layout( int count, int x, int y, int width, int height );

		static SplitscreenFullscreen* m_instance;

		Detour           m_layout;
		layout_fn_t      m_original{ };
		std::atomic_bool m_enabled{ };

		// the game: the two slots' viewports, a bit for each slot that is a local player, and two cvars.
		splitscreen_rect_t*  m_rects{ };
		const std::uint32_t* m_local_slot_mask{ };
		const ConVar*        m_force_user{ };
		const ConVar*        m_pipsplit{ };

		bool            m_local_split{ };  // the last layout had two local players
		pipsplit_hold_t m_hold{ };
		std::int32_t    m_reported{ -1 };  // the slot last logged as fullscreen
	};

}
