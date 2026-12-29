#pragma once

#include "events.h"
#include "feature.h"
#include "function.h"
#include "tier1/convar.h"
#include "typed_hook.h"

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

	// while the row is on in split-screen coop, the game's ss_pipsplit is held at pipsplit_held, and the player's own
	// value kept to put back. at 1, the game's default, the client treats the second slot as a picture in the picture,
	// which squeezes the shown robot's view. 2 lays out the same slots without that (docs/re/splitscreen.md, IsPIP).
	struct pipsplit_hold_t {
		bool         m_holding{ };
		std::int32_t m_saved{ };
	};

	inline constexpr std::int32_t pipsplit_held{ 2 };

	// the value to set ss_pipsplit to this frame, or -1 for none: pipsplit_held while wanted, and the kept
	// value once it no longer is. a player who has it at pipsplit_held already isn't held.
	std::int32_t pipsplit_step( bool wanted, std::int32_t current, pipsplit_hold_t& hold ) noexcept;

	// ss_fullscreen_active (docs/re/splitscreen.md): in split-screen coop the robot in_forceuser controls fills the
	// screen. the client's layout is detoured: once it has laid out two local players, the controlled slot gets the
	// whole screen. a switch of robots needs a new layout (relayout_command). +remote_view is left alone.
	class SplitscreenFullscreen : public Feature< SplitscreenFullscreen > {
	public:
		// makes the game lay the slots out again, which it does whenever this cvar changes: to 1 and back
		// to its stock 0.
		static constexpr const char* relayout_command{ "ss_force_primary_fullscreen 1; ss_force_primary_fullscreen 0" };

		SplitscreenFullscreen( );
		~SplitscreenFullscreen( ) override;

		void install( ) override;
		void remove( ) override;
		void report( Report& report ) const override;

		// a split-screen game shows the change at once.
		void set_enabled( bool on ) override;

		// holds ss_pipsplit or puts it back, and lays the slots out again when that changed it. with the row off and
		// nothing held it costs a branch.
		void on_frame( const frame_event_t& event );

		// lays the slots out again: a savestate's load brings back its own layout, made with the row as it was then.
		void lay_out( ) const;

	private:
		// switched off, it still puts ss_pipsplit back.
		bool hears( ) const noexcept override {
			return true;
		}

		// finds what the layout reads and writes, and detours it. false when a signature isn't on this OS or doesn't
		// match.
		bool hook( );

		// the client's layout of so many players.
		static void* ComputeSplitscreenRendererViewports( int count, int x, int y, int width, int height );

		static SplitscreenFullscreen* m_instance;

		static inline FunctionHook< void*( int, int, int, int, int ) > m_ComputeSplitscreenRendererViewports;

		sdk::IVEngineClient* m_engine_client{ };

		// the game: the two slots' viewports, a bit for each slot that is a local player, and two cvars.
		splitscreen_rect_t*  m_rects{ };
		const std::uint32_t* m_local_slot_mask{ };
		const sdk::ConVar*   m_force_user{ };
		const sdk::ConVar*   m_pipsplit{ };

		bool            m_local_split{ };  // the last layout had two local players
		pipsplit_hold_t m_hold{ };
		std::int32_t    m_reported{ -1 };  // the slot last logged as fullscreen
	};

}
