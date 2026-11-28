#include "config.h"
#include "tests.h"

#include <cstring>

namespace p2sr::tests {
	namespace {
		setting_info_t toggle_setting( const char* name, bool fallback, bool per_profile ) {
			return { name, "client", "HUD", "Show timer", "Shows the timer while a run is going.", setting_type_t::toggle, fallback ? 1.0 : 0.0, 0.0, 1.0, nullptr, per_profile };
		}

		// settings start at their defaults, are found by name, and reject
		// duplicates, incomplete descriptions and out-of-range defaults.
		bool test_config_defaults( ) {
			Config config;
			if( !config.load( "p2sr_test_data" ) || config.count( ) != 0 )
				return false;

			const setting_id_t timer = config.add( toggle_setting( "hud_timer", true, false ) );
			const setting_id_t limit = config.add( { "demo_limit", "client", "Demos", "Demos kept", "How many non-PB demos to keep per chamber.", setting_type_t::integer, 50.0, 0.0, 1000.0, nullptr, false } );
			const setting_id_t base  = config.add( { "board_url", "client", "Leaderboards", "Board address", "Where the boards are read from.", setting_type_t::text, 0.0, 0.0, 0.0, "https://example.invalid/api/v1", false } );
			if( timer == invalid_setting || limit == invalid_setting || base == invalid_setting )
				return false;

			if( config.add( toggle_setting( "hud_timer", false, false ) ) != invalid_setting ||
			    config.add( { "bad_range", "client", "HUD", "Bad", "Default out of range.", setting_type_t::integer, 5.0, 0.0, 1.0, nullptr, false } ) != invalid_setting ||
			    config.add( { "no_description", "client", "HUD", "Bad", nullptr, setting_type_t::toggle, 0.0, 0.0, 1.0, nullptr, false } ) != invalid_setting )
				return false;

			if( !config.toggle( timer ) || config.integer( limit ) != 50 || std::strcmp( config.text( base ), "https://example.invalid/api/v1" ) != 0 )
				return false;

			// a wrong type reads as zero and can't be written.
			if( config.integer( timer ) != 0 || config.set_integer( timer, 1 ) || config.set_integer( limit, 1001 ) )
				return false;

			if( !config.set_integer( limit, 10 ) || config.integer( limit ) != 10 || !config.reset( limit ) || config.integer( limit ) != 50 )
				return false;

			const setting_info_t* info = config.info( timer );
			return config.find( "demo_limit" ) == limit && config.find( "missing" ) == invalid_setting && info &&
			       std::strcmp( info->m_description, "Shows the timer while a run is going." ) == 0 && !config.info( 99 );
		}

		struct changes_t {
			int          m_calls{ };
			setting_id_t m_last{ invalid_setting };
		};

		void count_change( void* context, setting_id_t setting ) {
			auto* changes = static_cast< changes_t* >( context );
			++changes->m_calls;
			changes->m_last = setting;
		}

		// per-profile settings keep one value per profile; shared ones follow
		// every profile; listeners hear only real changes.
		bool test_config_profiles( ) {
			Config             config;
			const setting_id_t restart = config.add( toggle_setting( "auto_restart", false, true ) );
			const setting_id_t timer   = config.add( toggle_setting( "hud_timer", true, false ) );

			changes_t changes;
			if( !config.add_listener( &count_change, &changes ) || config.add_listener( &count_change, &changes ) )
				return false;

			if( !config.set_toggle( restart, true ) || !config.set_toggle( restart, true ) || changes.m_calls != 1 || changes.m_last != restart )
				return false;

			config.set_profile( config_profile_t::fullgame );
			if( config.profile( ) != config_profile_t::fullgame || config.toggle( restart ) || changes.m_calls != 2 )
				return false;

			if( !config.set_toggle( timer, false ) || changes.m_calls != 3 )
				return false;

			config.set_profile( config_profile_t::challenge_mode );
			if( !config.toggle( restart ) || config.toggle( timer ) || changes.m_calls != 4 )
				return false;

			config.remove_listener( &count_change, &changes );
			config.set_toggle( timer, true );
			return changes.m_calls == 4 && std::strcmp( config_profile_name( config_profile_t::practice ), "practice" ) == 0;
		}

		constexpr test_t tests[]{
		    { "config_defaults", test_config_defaults },
		    { "config_profiles", test_config_profiles },
		};
	}

	test_table_t config_tests( ) noexcept {
		return make_table( tests );
	}
}
