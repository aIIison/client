#include "sample_settings.h"

namespace p2sr::sandbox {
	namespace {
		setting_info_t toggle( const char* name, const char* owner, const char* section, const char* label, const char* description, bool on, bool per_profile ) {
			return { name, owner, section, label, description, setting_type_t::toggle, on ? 1.0 : 0.0, 0.0, 0.0, nullptr, per_profile };
		}

		setting_info_t number( const char* name, const char* section, const char* label, const char* description, setting_type_t type, double value, double minimum, double maximum ) {
			return { name, "client", section, label, description, type, value, minimum, maximum, nullptr, false };
		}

		// a choice the settings screen shows as a dropdown.
		constexpr setting_choice_t comparisons[]{
		    { "pb", "Personal best" },
		    { "sum_of_best", "Sum of best" },
		    { "none", "Nothing" },
		};

		setting_info_t key( const char* name, const char* owner, const char* label, const char* description, double code ) {
			return { name, owner, "Binds", label, description, setting_type_t::key, code, 0.0, 0.0, nullptr, false };
		}
	}

	void add_sample_settings( Config& config ) {
		// key codes are the engine's: 22 is L, 29 is S, 26 is P, 92 is F1.
		const setting_info_t samples[]{
		    toggle( "timer_visible", "client", "Timer", "Show the timer", "Shows the in-game timer while you play.", true, false ),
		    toggle( "timer_splits", "client", "Timer", "Show splits", "Lists each chamber's split under the timer.", true, true ),
		    number( "timer_precision", "Timer", "Decimal places", "How many digits the timer shows after the point.", setting_type_t::integer, 3.0, 0.0, 3.0 ),
		    { "timer_comparison", "client", "Timer", "Compare against", "What the timer's splits are measured against.", setting_type_t::choice, 0.0, 0.0, 0.0, "pb", false,
		      comparisons, sizeof( comparisons ) / sizeof( comparisons[ 0 ] ) },
		    toggle( "cm_auto_restart", "client", "Challenge mode", "Auto-restart when behind", "Resets the run once you fall behind your best pace.", false, true ),
		    number( "cm_restart_margin", "Challenge mode", "Restart margin", "How far behind, in seconds, before the run resets.", setting_type_t::decimal, 0.5, 0.0, 5.0 ),
		    toggle( "demo_record", "client", "Demos", "Record demos", "Saves a demo of every attempt and keeps your bests.", true, false ),
		    { "demo_folder_name", "client", "Demos", "Folder name", "The folder inside your user data where demos go.", setting_type_t::text, 0.0, 0.0, 0.0, "demos", false },
		    number( "hud_scale", "HUD", "HUD scale", "Makes every HUD element larger or smaller.", setting_type_t::decimal, 1.0, 0.5, 2.0 ),
		    key( "bind_restart", "client", "Restart", "Restarts the current chamber.", 29.0 ),
		    key( "bind_practice", "client", "Practice menu", "Opens the practice tools.", 26.0 ),
		    key( "bind_settings", "client", "Settings", "Opens this screen from anywhere.", 92.0 ),
		    toggle( "jumpstats_enabled", "jumpstats", "Display", "Show jump stats", "A pretend mod's setting: speed and distance per jump.", true, false ),
		    key( "jumpstats_reset", "jumpstats", "Reset stats", "A pretend mod's bind, on the same key as Restart.", 29.0 ),
		};

		for( const setting_info_t& sample : samples )
			config.add( sample );
	}

	void add_sample_feature_settings( Config& config, settings::FeatureSettings& rows ) {
		settings::FeatureSettings::sources_t sources{ };
		sources.m_apply     = []( void*, feature_t, int ) {};
		sources.m_available = []( void*, feature_t which ) {
			return which != feature_t::hold_fov && which != feature_t::shadow_depth_reuse;
		};
		sources.m_reason = []( void*, feature_t which ) {
			return which == feature_t::hold_fov ? "the client's cl_fov reset wasn't found on this build" : "optional shadow-depth reuse unavailable";
		};
		sources.m_mode = []( void* ) {
			return run_mode_t::run;
		};
		rows.install( config, sources );
	}
}
