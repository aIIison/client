#pragma once

#include "abi.h"
#include "hook.h"
#include "portal2_context.h"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>

namespace p2sr {

	// the crosshair's sizes, as the quickinfo panel keeps them.
	struct crosshair_sizes_t {
		std::int32_t m_dot_gap;  // from the centre to each of the four dots
		std::int32_t m_bracket_x;
		std::int32_t m_bracket_y;
		float        m_bracket_scale;
	};

	// the scale that draws the crosshair pixels across, where the stock one is stock_pixels. with a
	// reference_height the pixels are of a window that high, else of the screen. 1, the stock size, when
	// pixels is 0 or less. a screen_height of 0 or less counts as the reference.
	float crosshair_scale_for( int pixels, int stock_pixels, int reference_height, int screen_height ) noexcept;

	// the stock sizes, scaled. distances in pixels are rounded.
	crosshair_sizes_t scaled_crosshair( const crosshair_sizes_t& stock, float scale ) noexcept;

	// crosshair_pixels (docs/re/crosshair.md): the game draws its crosshair 21 pixels across whatever the
	// resolution. the row draws it this many pixels across, brackets included: screen pixels, or 1080p ones
	// with Scale with resolution. 0 is stock. the panel sets its sizes in ApplySchemeSettings, when the HUD
	// is built and on every resolution change, so that vtable slot is replaced and scales them right after.
	// nothing runs per frame. game thread only.
	class CrosshairScale {
	public:
		// a game has one panel for each split-screen slot.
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

		// the size to draw at (0: stock), and the window height its pixels are of (0: screen pixels). built
		// panels take them at once, and values set before install count too.
		void set_pixels( int pixels );
		void set_reference_height( int height );

		// draws the portal brackets at scale 0, so not at all, for a custom quickhud or a hidden portal
		// indicator. it takes effect as the sizes do.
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

		// gives every known panel its sizes. before any is known, the HUD applies its scheme again.
		void refresh( );

		// whether the sizes differ from the stock ones.
		bool resized( ) const noexcept;

		// the entry for this panel, or a new one. null when there is no room.
		panel_t* remember( void* panel ) noexcept;

		// the sizes in the game's panel itself.
		void              store( void* panel, const crosshair_sizes_t& sizes ) const;
		crosshair_sizes_t load( const void* panel ) const;

		// gives the panel its sizes for the row as it is now, from the game's own.
		void write( const panel_t& panel );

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
