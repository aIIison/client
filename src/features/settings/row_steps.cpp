#include "row_steps.h"

#include <cstring>
#include <iterator>

// the rows that don't step automatically.
namespace p2sr::settings {
	namespace {
		struct row_policy_t {
			const char*   m_row;
			step_policy_t m_steps;
		};

		// how loud something is, in percent: 1s up to 10, where each is heard, then 5s.
		constexpr step_policy_t loudness_steps{ scaled_steps( 1.0, 0.5, 5.0 ) };

		// every row whose automatic steps don't suit it.
		constexpr row_policy_t row_policies[]{
		    // Settings.
		    { "feature_crosshair_pixels", fixed_steps( 1.0 ) },
		    { "feature_partner_view_fps", listed_steps( frame_rates ) },
		    { "feature_shadow_depth_fps", listed_steps( frame_rates ) },
		    { "crosshair_size", fixed_steps( 0.5 ) },
		    { "crosshair_gap", fixed_steps( 0.5 ) },
		    { "crosshair_line_thickness", fixed_steps( 0.5 ) },
		    { "crosshair_outline", fixed_steps( 0.5 ) },
		    { "hud_scale", fixed_steps( 5.0 ) },
		    { "slow_walk_speed", fixed_steps( 5.0 ) },
		    { "fullbright_brightness", listed_steps( fullbright_steps ) },
		    { "chat_line_seconds", fixed_steps( 1.0 ) },
		    { "console_height", fixed_steps( 5.0 ) },
		    { "instant_restart_lead", listed_steps( start_leads ) },
		    { "takeover_point", fixed_steps( 0.1 ) },
		    { "takeover_lead_in", listed_steps( takeover_leads ) },
		    { "practice_timescale", listed_steps( timescales ) },
		    { "leaderboard_demo_cache_mb", listed_steps( cache_sizes ) },
		    { "workshop_maps_gb", listed_steps( workshop_sizes ) },
		    { "audio.menu_sounds_volume", fixed_steps( 0.05 ) },
		    { "game_options.fov", fixed_steps( 1.0 ) },
		    { "game_options.viewmodel_fov", fixed_steps( 1.0 ) },
		    { "game_options.fps_max", listed_steps( frame_rates ) },

		    // game options, as they show: percents in whole percents.
		    { "mat_viewportscale", fixed_steps( 5.0 ) },
		    { "mat_monitorgamma", fixed_steps( 0.1 ) },
		    { "p2sr_intensity", fixed_steps( 0.1 ) },
		    { "fps_max", listed_steps( frame_rates ) },
		    { "cl_fov", fixed_steps( 1.0 ) },
		    { "cl_viewmodelfov", fixed_steps( 1.0 ) },
		    { "volume", loudness_steps },
		    { "snd_musicvolume", loudness_steps },
		    { "startup_film_volume", loudness_steps },
		    { "voice_scale", loudness_steps },
		    { "p2sr_menu_sounds_volume", loudness_steps },
		    { "sensitivity", scaled_steps( 0.01, 0.1 ) },
		};
	}

	step_policy_t row_steps( const char* row ) noexcept {
		if( !row )
			return { };

		for( const row_policy_t& each : row_policies ) {
			if( std::strcmp( each.m_row, row ) == 0 )
				return each.m_steps;
		}

		return { };
	}

	bool percent_row( const char* row ) noexcept {
		for( const char* const each : { "hud_scale", "console_height", "startup_film_volume" } ) {
			if( row && std::strcmp( each, row ) == 0 )
				return true;
		}

		return false;
	}
}
