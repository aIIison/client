#pragma once

#include "client/hud.h"
#include "feature.h"
#include "typed_hook.h"

#include <array>
#include <cstddef>
#include <cstdint>

namespace p2sr {
	class Portal2Interfaces;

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

	// crosshair_pixels (docs/re/crosshair.md): the crosshair's size on the screen, brackets included, in screen pixels,
	// or 1080p ones with Scale with resolution; 0 is stock. the panel sets its sizes in ApplySchemeSettings, so that
	// method is replaced and scales them right after. nothing runs per frame. game thread only.
	class CrosshairScale : public Feature< CrosshairScale > {
	public:
		// the stock dots' extent, 10 pixels each way of the centre pixel (docs/re/crosshair.md).
		static constexpr int stock_extent{ 21 };

		// a game has one panel for each split-screen slot.
		static constexpr std::size_t max_panels{ 2 };

		// what makes the HUD apply its scheme again (docs/re/crosshair.md).
		static constexpr const char* reload_command{ "hud_reloadscheme" };

		CrosshairScale( );
		~CrosshairScale( ) override;

		void install( ) override;
		void remove( ) override;
		void report( Report& report ) const override;

		// the size to draw at. built panels take it at once.
		void follow( ) override;

		// the window height its pixels are of (0: screen pixels). it takes effect as the size does, and counts when set
		// before install( ) too.
		void set_reference_height( int height );

		// draws the portal brackets at scale 0, so not at all, for the client's portal indicator or none at
		// all. it takes effect as the height does.
		void set_hide_brackets( bool hide );

		// whether the size counts: not beside a crosshair drawn as a shape, which has sizes of its own. the brackets have
		// their stock size then.
		void set_sized( bool sized );

	private:
		struct panel_t {
			sdk::CHUDQuickInfo* m_panel;
			crosshair_sizes_t   m_stock;  // what the game set last
		};

		static void ApplySchemeSettings( sdk::CHUDQuickInfo* panel, void* scheme );

		static CrosshairScale* m_instance;

		static inline Hook< void( sdk::CHUDQuickInfo*, void* ) > m_ApplySchemeSettings;

		// finds the panel's sizes and hooks what sets them. false when the signature isn't on this OS or doesn't match.
		bool hook( );

		// gives every known panel its sizes. before any is known, the HUD applies its scheme again.
		void refresh( );

		// whether the sizes differ from the stock ones.
		bool resized( ) const noexcept;

		// the entry for this panel, or a new one. null when there is no room.
		panel_t* remember( sdk::CHUDQuickInfo* panel ) noexcept;

		// the sizes in the game's panel itself.
		void              store( void* panel, const crosshair_sizes_t& sizes ) const;
		crosshair_sizes_t load( const void* panel ) const;

		// gives the panel its sizes for the row as it is now, from the game's own.
		void write( const panel_t& panel );

		const Portal2Interfaces*          m_interfaces{ };
		std::array< std::ptrdiff_t, 4 >   m_fields{ };  // the sizes' offsets into the panel, in crosshair_sizes_t order
		std::array< panel_t, max_panels > m_panels{ };
		int                               m_pixels{ };     // 0: stock
		int                               m_reference{ };  // the window height the pixels are of; 0: the screen's
		bool                              m_hide_brackets{ };
		bool                              m_sized{ true };
		float                             m_reported{ -1.0f };  // the scale last logged
	};

}
