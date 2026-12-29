#pragma once

#include "feature_settings.h"

#include <algorithm>
#include <cstddef>
#include <iterator>
#include <vector>

// which features have a row in the settings, and what it says.
namespace p2sr::settings {
	// a feature's section and label, and what it says instead of the feature table's help. settings_layout.h says where
	// it shows. what isn't here has no row: the timers, fixes with nothing to lose, and tools that a bind or a button starts.
	struct row_label_t {
		feature_t   m_feature;
		const char* m_section;
		const char* m_label;
		const char* m_description{ };
	};

	// feature_table's. a feature of its own says its row itself (FeatureBase::row).
	inline constexpr row_label_t table_labels[]{
	    { feature_t::stock_cm_timer, "HUD", "Game's own timer",
	      "Also shows the game's Portals and Time panel in challenge mode." },
	    { feature_t::auto_restart, "Challenge mode", "Restart when behind your PB",
	      "Restarts the chamber once you fall behind it, whatever you compare against." },
	    { feature_t::coop_link, "Challenge mode", "Share timer and splits",
	      "With a partner who also uses the client." },
	    { feature_t::load_removal, "Fullgame", "Load removal", "Pauses the timer while the game loads." },
	    { feature_t::ss_fullscreen_active, "Fullgame", "Only your robot's view",
	      "The robot you control fills the screen." },
	    { feature_t::triggers, "Triggers", "Split triggers", "Splits a chamber where the set for its map says." },
	    { feature_t::trigger_view, "Triggers", "Show triggers", "Draws triggers and split zones in the world." },
	    { feature_t::karaoke_subtitles, "Practice", "Karaoke subtitles",
	      "Each word fills as it's spoken. Shows in place of the game's subtitles." },
	    { feature_t::hud, "HUD", "HUD", "Timer, splits, speed, inputs and status while you play." },
	    { feature_t::custom_crosshair, "Crosshair", "Crosshair",
	      "Your own crosshair in place of the game's four dots." },
	    { feature_t::custom_quickhud, "Crosshair", "Portal indicator",
	      "Which portals are placed, on the left and right of the crosshair." },
	    { feature_t::crosshair_pixels, "Crosshair", "Size of the game's crosshair",
	      "In pixels, for a crosshair picture too. 21 is the game's own size, 0 leaves it alone." },
	    { feature_t::funnel_into_portals, "Movement", "Funnel into portals",
	      "Eases you into a portal you walk toward. Always on in a full game run." },
	    { feature_t::dialogue_mute, "Volume", "Mute dialogue",
	      "Silences GLaDOS, Wheatley, the announcer and the others." },
	    { feature_t::no_viewmodel_shadow, "Portal gun", "No shadows on the portal gun",
	      "Draws the portal gun without the shadows that fall on it." },
	    { feature_t::viewsnaps, "Viewsnaps", "Viewsnaps", "One count up and one right lands the view on the shot." },
	    { feature_t::auto_demos, "Demos", "Record every attempt", "PB demos are kept forever." },
	    { feature_t::leaderboards, "Leaderboards", "Leaderboards",
	      "Shows the challenge mode boards, and downloads runs to watch." },
	    { feature_t::prevent_ehm, "Fixes", "Prevent EHM", "So it can't happen by accident." },
	    { feature_t::no_focus_sleep, "Fixes", "Full speed in the background",
	      "The game doesn't slow down while another window is in front." },
	    { feature_t::keep_steam_logon, "Fixes", "Keep partner when Steam fails",
	      "They stay connected when Steam can't confirm their logon." },
	    { feature_t::frametime_uncap, "Fixes", "Real frame time above 1000 fps",
	      "Game time doesn't run ahead of real time." },
	    { feature_t::no_minor_angle_decay, "Fixes", "No minor angle decay",
	      "The view doesn't drift while you look straight up or down, with or without a snap." },
	    { feature_t::no_small_angle_decay, "Fixes", "No small angle decay",
	      "The view doesn't drift while the mouse is still, with or without a snap." },

	    { feature_t::frame_limiter, "Frame rate & latency", "Steadier frame limiter",
	      "Runs the game right at your FPS cap." },
	    { feature_t::low_latency, "Frame rate & latency", "Low latency",
	      "Starts each frame just in time when it would have to wait." },
	    { feature_t::frame_queue_depth, "Frame rate & latency", "Render queue depth",
	      "Frames the renderer may work behind the game. 1 is the game's own, 2 can be smoother." },
	    { feature_t::shadow_cache, "Rendering", "Shadow receiver cache",
	      "Skips redrawing light shadows on surfaces that haven't changed, for a higher frame rate in lit rooms." },
	    { feature_t::multicore, "Rendering", "Keep multicore rendering",
	      "Keeps multicore rendering on where the game would turn it off." },
	    { feature_t::flashlight_flush, "Rendering", "Faster flashlight flush",
	      "Speeds up drawing lit surfaces in rooms with many lights." },
	    { feature_t::occlusion_skip, "Rendering", "Skip empty occlusion pass",
	      "Skips a hidden-object check on maps that have nothing to hide behind." },
	    { feature_t::vgui_shadow_skip, "Rendering", "No shadows from in-world screens",
	      "Leaves in-world screens out of shadow drawing in the coop hub, the only map where it matters." },
	    { feature_t::shadow_depth_reuse, "Rendering", "Reuse shadow depth maps",
	      "Reuses shadow work the game already did this frame instead of doing it again." },
	    { feature_t::shadow_depth_fps, "Rendering", "Shadow refresh rate",
	      "Times a second shadows are redrawn. Lower is faster, 0 redraws every frame. Runs: 0, or 30 and up." },
	    { feature_t::partner_view_fps, "Rendering", "Partner view rate",
	      "Times a second your partner's view is drawn. 0 draws it every frame. Runs: 0, or 30 and up." },
	    { feature_t::raw_mouse_thread, "Input", "Mouse on its own thread",
	      "A 4000 or 8000 Hz mouse no longer costs frames." },
	    { feature_t::xinput_throttle, "Input", "Fewer controller probes",
	      "Looks for new controllers once a second instead of every frame." },
	    { feature_t::load_screen_delays, "Loading", "Skip loading screen delays",
	      "Skips the loading screen's fade-in and minimum time, so map changes and restarts are quicker." },
	    { feature_t::load_uncap, "Loading", "Uncapped frame rate during loads",
	      "Lifts the frame cap while a level loads, so it loads quicker, and puts your cap back after." },
	    { feature_t::wake_workers, "Loading", "No wait for sleeping threads",
	      "Wakes the game's worker threads when a load needs them. Windows does so by itself." },
	    { feature_t::load_delay, "Coop", "Load delay",
	      "Milliseconds to wait at the end of every coop load, 0 for none." },
	};

	// switches that stand for several rows: fixes that do one job share a row, which leads their
	// section and is on while any of them is. the members keep their own settings (p2sr_feature, the
	// saved file), but the list doesn't show them.
	struct group_row_t {
		const char* m_setting;
		const char* m_label;
		const char* m_description;
		feature_t   m_members[ 6 ];
		std::size_t m_count;

		const feature_t* begin( ) const noexcept {
			return m_members;
		}

		const feature_t* end( ) const noexcept {
			return m_members + m_count;
		}
	};

	inline constexpr group_row_t group_rows[]{
	    { "performance_rendering",
	      "Faster rendering",
	      "Skips shadow and light work that wouldn't change the picture.",
	      { feature_t::shadow_cache, feature_t::multicore, feature_t::flashlight_flush, feature_t::occlusion_skip,
	        feature_t::vgui_shadow_skip, feature_t::shadow_depth_reuse },
	      6 },
	    { "performance_loading",
	      "Faster loads",
	      "Skips the loading screen's fade and other waits, and lifts the FPS cap while a level loads.",
	      { feature_t::load_screen_delays, feature_t::load_uncap, feature_t::wake_workers },
	      3 },
	};
	static_assert( std::size( group_rows ) <= FeatureSettings::max_groups, "raise max_groups" );

	// -- finding them --

	inline const group_row_t* group_of( feature_t which ) noexcept {
		for( const group_row_t& group : group_rows ) {
			if( std::find( group.begin( ), group.end( ), which ) != group.end( ) )
				return &group;
		}

		return nullptr;
	}

	// table_labels, and then the features' that bring their own.
	inline std::vector< row_label_t > collect_labels( ) {
		std::vector< row_label_t > labels{ std::begin( table_labels ), std::end( table_labels ) };

		for( std::size_t index = 0; index < feature_count( ); ++index ) {
			if( const feature_info_t& row = feature_rows( )[ index ]; row.m_label )
				labels.push_back(
				    { static_cast< feature_t >( index ), row.m_section, row.m_label, row.m_description } );
		}

		return labels;
	}

	// every row there is.
	inline const std::vector< row_label_t >& row_labels( ) {
		static const std::vector< row_label_t > all = collect_labels( );
		return all;
	}

	inline const row_label_t* row_of( feature_t which ) {
		for( const row_label_t& row : row_labels( ) ) {
			if( row.m_feature == which )
				return &row;
		}

		return nullptr;
	}

	inline bool performance_row( feature_t which ) noexcept {
		return feature_info( which ).m_group == feature_group_t::performance;
	}

	// a row that can have exceptions by place, and be held by a bind when it is on/off: every listed
	// row but the load delay, a coop session's own value that nothing keeps.
	inline bool conditional_row( feature_t which ) noexcept {
		return which != feature_t::load_delay;
	}
}
