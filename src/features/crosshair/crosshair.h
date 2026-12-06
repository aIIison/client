#pragma once

#include "config.h"
#include "crosshair_shapes.h"
#include "events.h"
#include "world_draw.h"

#include <array>
#include <cstddef>
#include <cstdint>

// the custom crosshair and quickhud (#774, rows custom_crosshair and
// custom_quickhud): CS:GO-style crosshair options (style, size, gap,
// thickness, outline, colour, alpha, centre dot) and a quickhud whose
// sides show which portals are placed, drawn as screen rects in
// WorldDraw's crosshair layer while a map is shown. The stock dots and
// brackets are hidden by fixes/ (Fixes::hide_stock_crosshair) while these
// draw. crosshair_scale's window height scales both. The options are
// settings in the Crosshair section, whose heading shows a live preview.
// Shapes are built only when an option, the scale or the portals change:
// per frame it reads the scale and, with the quickhud on, the portal gun,
// and while both rows are off it does nothing but one branch. Game thread.
namespace p2sr::crosshair {
	// the options' settings.
	inline constexpr const char* style_setting{ "crosshair_style" };
	inline constexpr const char* size_setting{ "crosshair_size" };
	inline constexpr const char* gap_setting{ "crosshair_gap" };
	inline constexpr const char* thickness_setting{ "crosshair_thickness" };
	inline constexpr const char* outline_setting{ "crosshair_outline" };
	inline constexpr const char* colour_setting{ "crosshair_colour" };
	inline constexpr const char* alpha_setting{ "crosshair_alpha" };
	inline constexpr const char* centre_dot_setting{ "crosshair_centre_dot" };
	inline constexpr const char* quickhud_style_setting{ "quickhud_style" };
	inline constexpr const char* blue_setting{ "quickhud_blue" };
	inline constexpr const char* orange_setting{ "quickhud_orange" };

	// how many option settings there are.
	inline constexpr std::size_t option_count{ 11 };

	// the section the rows and options are listed in.
	inline constexpr const char* section{ "Crosshair" };

	// the preview: side by side pixels, drawn at preview_scale.
	inline constexpr std::int32_t preview_side{ 128 };
	inline constexpr float        preview_scale{ 2.0f };

	struct crosshair_sources_t {
		Events*    m_events;
		Config*    m_config;
		WorldDraw* m_draw;  // null: nothing can be drawn, install fails

		// the held portal gun as the quickhud shows it; false: none held.
		bool ( *m_portal_gun )( void* context, quickhud_state_t& out );
		// the scale crosshair_scale draws at on the window as it is now; 1 for stock.
		float ( *m_scale )( void* context );
		// the preview picture's source on the section's heading, "" for none;
		// null: no preview.
		void ( *m_set_preview )( void* context, const char* source );
		void* m_context;
	};

	// the options as the settings hold them; unknown or bad values give
	// the defaults. Pure, for the tests.
	crosshair_options_t crosshair_options( const Config& config ) noexcept;
	quickhud_options_t  quickhud_options( const Config& config ) noexcept;

	class Crosshair {
	public:
		Crosshair( ) = default;
		~Crosshair( );
		Crosshair( const Crosshair& )            = delete;
		Crosshair& operator=( const Crosshair& ) = delete;

		// adds the settings and listens to them and to frames. false when
		// there is nothing to draw with, or a setting or listener was refused.
		bool install( const crosshair_sources_t& sources );
		void remove( );

		bool installed( ) const noexcept {
			return m_installed;
		}

		// the rows, from the client's apply_enabled_state.
		void set_enabled( bool crosshair, bool quickhud );

		// whether each draws: on and installed. the stock parts are hidden
		// only then.
		bool drawing_crosshair( ) const noexcept {
			return m_installed && m_crosshair;
		}
		bool drawing_quickhud( ) const noexcept {
			return m_installed && m_quickhud;
		}

	private:
		static void on_frame( void* context, const frame_event_t& event );
		static void on_setting( void* context, setting_id_t setting );

		setting_id_t add_setting( const setting_info_t& info );
		void         read_options( );
		void         build( );
		void         build_preview( );

		crosshair_sources_t m_sources{ };
		bool                m_installed{ };
		bool                m_listening{ };
		bool                m_crosshair{ };
		bool                m_quickhud{ };
		bool                m_shown{ };  // shapes are in the layer
		bool                m_dirty{ };  // the shapes need building at the next frame
		float               m_scale{ 1.0f };
		crosshair_options_t m_options{ };
		quickhud_options_t  m_quickhud_options{ };
		quickhud_state_t    m_state{ };
		rect_list_t         m_rects{ };
		int                 m_preview{ -1 };  // which of the two preview names is shown; -1 none

		std::array< setting_id_t, option_count > m_settings{ };  // the options', to tell their changes from others'
	};
}
