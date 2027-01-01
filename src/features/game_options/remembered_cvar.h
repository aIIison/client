#pragma once

#include "config.h"
#include "feature_table.h"

#include <cstddef>
#include <iterator>

// game options the game doesn't keep across restarts: cl_fov, cl_viewmodelfov and fps_max have no
// archive flag. the client keeps the player's values in its own config, in settings no screen
// lists, and sets them again on its first frame. game thread only.
namespace p2sr::game_options {
	// one remembered option: the cvar, its hidden setting (the '.' keeps it
	// off the Settings screen) and the Video page row's range.
	struct remembered_cvar_t {
		const char* m_cvar;
		const char* m_setting;
		const char* m_label;
		float       m_minimum;
		float       m_maximum;

		// the client owns the value: 0 is a value, not "none", so it is set at every start and every level
		// start and the live value isn't read back; only the row changes it.
		bool m_owned{ };

		// what the setting holds while nothing is kept: outside the range, unless the client owns the value.
		float m_none{ };
	};

	// the field of view and the portal gun's.
	inline constexpr remembered_cvar_t remembered_fov{ "cl_fov", "game_options.fov", "Remembered field of view", 45.0f,
	                                                   140.0f };
	inline constexpr remembered_cvar_t remembered_viewmodel_fov{ "cl_viewmodelfov", "game_options.viewmodel_fov",
	                                                             "Remembered portal gun field of view", 40.0f, 90.0f };

	// the frame cap the client offers and keeps: 30 to 999, never
	// uncapped. load_uncap's 0 during a load is outside it, so it is never kept.
	inline constexpr remembered_cvar_t remembered_fps_max{ "fps_max", "game_options.fps_max", "Remembered FPS cap",
	                                                       30.0f, 999.0f };

	// the display adjustments' rows: mat_viewportscale has no archive
	// flag either, and p2sr_intensity is the client's own command.
	inline constexpr remembered_cvar_t remembered_render_scale{ "mat_viewportscale", "game_options.render_scale",
	                                                            "Remembered render scale", 0.25f, 1.0f };
	inline constexpr remembered_cvar_t remembered_intensity{ "p2sr_intensity", "game_options.intensity",
	                                                         "Remembered intensity", 0.2f, 2.0f };

	// the game's stock values (portal visibility sets on, a screenshot with
	// every save) are the client's off; the Video page's two toggles.
	inline constexpr remembered_cvar_t remembered_portal_pvs{ "r_portal_use_pvs_optimization",
	                                                          "game_options.portal_pvs",
	                                                          "Remembered portal visibility optimization",
	                                                          0.0f,
	                                                          1.0f,
	                                                          true };
	inline constexpr remembered_cvar_t remembered_save_screenshot{
	    "save_screenshot", "game_options.save_screenshot", "Remembered screenshots with saves", 0.0f, 1.0f, true };

	// off is a value here, so none is below it. until one is known the client sets none: an autoexec may turn it off.
	inline constexpr remembered_cvar_t remembered_motion_blur{
	    "mat_motion_blur_enabled", "game_options.motion_blur", "Remembered motion blur", 0.0f, 1.0f, false, -1.0f };

	// the options the client keeps, each with the row that holds it through loads: without that hold
	// the game's next load resets the cvar anyway, so nothing is kept. null: no hold needed, always kept.
	struct kept_option_t {
		const remembered_cvar_t* m_option;
		const char*              m_hold{ };  // the row's name
	};

	inline constexpr kept_option_t kept_options[]{
	    { &remembered_fov, "hold_fov" },
	    { &remembered_viewmodel_fov, "hold_viewmodel_fov" },
	    { &remembered_fps_max },
	    { &remembered_render_scale },
	    { &remembered_intensity },
	    { &remembered_portal_pvs },
	    { &remembered_save_screenshot },
	    { &remembered_motion_blur },
	};
	inline constexpr std::size_t kept_option_count{ std::size( kept_options ) };

	class RememberedCvar {
	public:
		// registers the option's hidden setting; false when Config refused it.
		bool install( Config& config, const remembered_cvar_t& option );
		void remove( ) noexcept;

		// its hidden setting; invalid_setting before install.
		setting_id_t setting( ) const noexcept {
			return m_setting;
		}

		// the cvar this one keeps; null before install.
		const char* cvar( ) const noexcept {
			return m_option ? m_option->m_cvar : nullptr;
		}

		// the command that sets the remembered value again ("cl_fov 105");
		// false when nothing is remembered (an owned option always has a value).
		bool restore_command( char* line, std::size_t size ) const;

		// keeps value when it is in range and differs from what is kept, and saves the config then. false
		// when nothing changed, and while a value by place stands in for the kept one: the option then
		// holds the place's value, not the player's.
		bool remember( float value );

		// the kept value; the option's m_none for none.
		float remembered( ) const noexcept;

		// the client owns the value: it is never read back from the game.
		bool owned( ) const noexcept {
			return m_option && m_option->m_owned;
		}

	private:
		Config*                  m_config{ };
		const remembered_cvar_t* m_option{ };
		setting_id_t             m_setting{ invalid_setting };
	};
}
