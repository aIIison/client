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

	// one split-screen slot's viewport, as the client's layout keeps it: x,
	// y, width, height and one more field the layout doesn't write.
	struct splitscreen_rect_t {
		std::int32_t m_x;
		std::int32_t m_y;
		std::int32_t m_width;
		std::int32_t m_height;
		std::int32_t m_unused;
	};

	// the two slots' viewports with the controlled one (0 or 1) on the whole
	// [x, y, width, height] and the other a 1 by 1 viewport past its corner,
	// as the game's ss_force_primary_fullscreen leaves the second slot.
	// Pure, for the tests.
	void fullscreen_rects( int controlled, std::int32_t x, std::int32_t y, std::int32_t width, std::int32_t height,
	                       splitscreen_rect_t ( &rects )[ 2 ] ) noexcept;

	// the ss_pipsplit hold: while the row is on in split-screen coop the
	// game's ss_pipsplit is held at pipsplit_held, the player's own value
	// kept to put back. 1, the game's default, makes the client's HUD and
	// render code treat the second slot as a picture-in-picture
	// (docs/re/splitscreen.md, IsPIP), which squeezes the shown robot's
	// view; 2 lays out the same slots without that.
	struct pipsplit_hold_t {
		bool         m_holding{ };
		std::int32_t m_saved{ };
	};

	inline constexpr std::int32_t pipsplit_held{ 2 };

	// the value ss_pipsplit should be set to this frame, or -1 for none:
	// pipsplit_held while wanted (the value before it kept in hold), the
	// kept value once no longer wanted. a player already on pipsplit_held
	// isn't held. Pure, for the tests.
	std::int32_t pipsplit_step( bool wanted, std::int32_t current, pipsplit_hold_t& hold ) noexcept;

	// ss_fullscreen_active (docs/re/splitscreen.md): in split-screen
	// coop (both players on this computer) the robot in_forceuser gives the
	// keyboard and mouse to fills the screen, and the other robot's view
	// isn't shown. the client's split-screen layout (ComputeSplitscreen-
	// RendererViewports, run whenever a split-screen player is added or
	// removed: every load, respawn and ss_force_primary_fullscreen change)
	// is detoured: after it lays out two local players, the controlled
	// slot gets the whole screen. everything else in the layout (the HUD
	// panels follow each slot's viewport) runs as the game has it. the
	// layout reads in_forceuser when it runs, so a switch of robots needs
	// a new layout: relayout_command. no per-frame cost; online coop's
	// partner view (+remote_view) is left alone. frame( ) holds
	// ss_pipsplit (pipsplit_step) while the row is on in split screen.
	class SplitscreenFullscreen {
	public:
		// what makes the game lay the slots out again: the layout runs from
		// ss_force_primary_fullscreen's change callback, so the cvar goes
		// to 1 and back to its stock 0.
		static constexpr const char* relayout_command{ "ss_force_primary_fullscreen 1; ss_force_primary_fullscreen 0" };

		SplitscreenFullscreen( ) = default;
		~SplitscreenFullscreen( );
		SplitscreenFullscreen( const SplitscreenFullscreen& )            = delete;
		SplitscreenFullscreen& operator=( const SplitscreenFullscreen& ) = delete;

		// detours the layout; false, changing nothing, when a signature isn't
		// on this OS or doesn't match.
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

		// per frame, game thread: sets ss_pipsplit as pipsplit_step says
		// and lays the slots out again. a bool and a cvar read while the
		// row is off and nothing is held.
		void frame( sdk::IVEngineClient* engine_client );

		// puts the player's ss_pipsplit back now, for the removal and the
		// game's shutdown.
		void release( sdk::IVEngineClient* engine_client );

	private:
		using layout_fn_t = void*(P2SR_CDECL*)( int count, int x, int y, int width, int height );

		static void* P2SR_CDECL Layout( int count, int x, int y, int width, int height );

		static SplitscreenFullscreen* m_instance;

		Detour               m_layout;
		layout_fn_t          m_original{ };
		splitscreen_rect_t*  m_rects{ };            // the two slots' viewports
		const std::uint32_t* m_local_slot_mask{ };  // bit n: slot n is a local player
		const ConVar*        m_force_user{ };       // in_forceuser
		const ConVar*        m_pipsplit{ };         // ss_pipsplit
		bool                 m_local_split{ };      // the last layout had two local players
		pipsplit_hold_t      m_hold{ };
		std::atomic_bool     m_enabled{ };
		std::int32_t         m_reported{ -1 };  // the slot last logged as fullscreen
	};

}
