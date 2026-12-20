#pragma once

#include "abi.h"
#include "hook.h"
#include "portal2_context.h"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>

namespace p2sr {

	// the crosshair's sizes as the quickinfo panel keeps them: how far the
	// four dots sit from the centre, the brackets' offsets from it and the
	// brackets' draw scale.
	struct crosshair_sizes_t {
		std::int32_t m_dot_gap;
		std::int32_t m_bracket_x;
		std::int32_t m_bracket_y;
		float        m_bracket_scale;
	};

	// the scale that draws the crosshair pixels across (the stock one is
	// stock_pixels): in screen pixels while reference_height is 0, else in
	// pixels of a window reference_height high, so times screen_height over
	// it. 1 (the stock size) when pixels is 0 or less; a screen_height of 0
	// or less counts as the reference. Pure, for the tests.
	float crosshair_scale_for( int pixels, int stock_pixels, int reference_height, int screen_height ) noexcept;

	// the game's stock sizes, scaled; pixel distances are rounded. Pure,
	// for the tests.
	crosshair_sizes_t scaled_crosshair( const crosshair_sizes_t& stock, float scale ) noexcept;

	// crosshair_pixels (#773, #1484, docs/re/crosshair.md): the game draws
	// its crosshair (the quickinfo panel's dots and portal brackets) at fixed
	// pixel sizes, 21 pixels across, so it covers less of a taller window.
	// The row is a size N: the crosshair is drawn N pixels across, its
	// brackets scaled with it, in screen pixels or, with Scale with
	// resolution, in 1080p pixels. 0 is stock. The panel sets its sizes in
	// ApplySchemeSettings, which runs when the HUD is built and again on
	// every resolution change; its vtable slot is replaced so the sizes are
	// scaled right after the game sets them. A change of the row rescales
	// the panels already built. No per-frame cost. Everything on the game
	// thread.
	class CrosshairScale {
	public:
		// the panels a game has: one per split-screen slot.
		static constexpr std::size_t max_panels{ 2 };

		// what makes the HUD apply its scheme again (docs/re/crosshair.md).
		static constexpr const char* reload_command{ "hud_reloadscheme" };

		CrosshairScale( ) = default;
		~CrosshairScale( );
		CrosshairScale( const CrosshairScale& )            = delete;
		CrosshairScale& operator=( const CrosshairScale& ) = delete;

		// false, changing nothing, when the signature isn't on this OS or
		// doesn't match.
		bool install( const portal2_modules_t& modules, const Portal2Interfaces& interfaces );
		void remove( );

		// the size to draw at, pixels across (0 = stock), and the window
		// height they are pixels of (0: screen pixels); the built panels take
		// them at once, and values set before install when it installs.
		void set_pixels( int pixels );
		void set_reference_height( int height );

		// the stock portal brackets drawn at scale 0, so not at all, while a
		// custom quickhud (#774) is on or the portal indicator is hidden
		// (#953); the built panels take it at once, and a value set before
		// install when it installs.
		void set_hide_brackets( bool hide );

		int pixels( ) const noexcept {
			return m_pixels.load( std::memory_order_relaxed );
		}

		bool installed( ) const noexcept {
			return m_apply_scheme.installed( );
		}

	private:
		using apply_scheme_fn_t = void( P2SR_THISCALL* )( void* self, void* scheme );

		struct panel_t {
			void*             m_panel;
			crosshair_sizes_t m_stock;  // what the game set last
		};

		static void P2SR_THISCALL_HOOK ApplySchemeSettings( void* self P2SR_EDX, void* scheme );

		static CrosshairScale* m_instance;

		// the panels seen take the row and the brackets as they are now;
		// before any is seen, the HUD's scheme is applied again.
		void refresh( );

		// whether the sizes differ from the stock ones.
		bool resized( ) const noexcept;

		// the panel's remembered entry; a new one when there's room.
		panel_t*          remember( void* panel ) noexcept;
		void              store( void* panel, const crosshair_sizes_t& sizes ) const;
		crosshair_sizes_t load( const void* panel ) const;
		void              write( const panel_t& panel );

		VmtHook                           m_apply_scheme;
		const Portal2Interfaces*          m_interfaces{ };
		std::array< std::ptrdiff_t, 4 >   m_fields{ };  // the sizes' offsets into the panel, in crosshair_sizes_t order
		std::array< panel_t, max_panels > m_panels{ };
		std::atomic_int                   m_pixels{ };
		int                               m_reference{ };  // the window height the pixels are of; 0: the screen's
		bool                              m_hide_brackets{ };
		float                             m_reported{ -1.0f };  // the scale last logged
	};

}
