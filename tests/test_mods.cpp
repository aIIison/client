#include "../sdk/p2sr_mod.h"
#include "config.h"
#include "events.h"
#include "feature_table.h"
#include "game_state.h"
#include "tests.h"
#include "ui.h"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <type_traits>

namespace p2sr::tests {
	namespace {
		// the header compiles as C++17 and its structs are plain C data.
		static_assert( std::is_standard_layout_v< p2sr_api_t > && std::is_trivially_copyable_v< p2sr_api_t > );
		static_assert( std::is_standard_layout_v< p2sr_mod_t > && std::is_trivially_copyable_v< p2sr_mod_t > );
		static_assert( std::is_standard_layout_v< p2sr_game_state_t > && std::is_trivially_copyable_v< p2sr_game_state_t > );
		static_assert( std::is_standard_layout_v< p2sr_frame_event_t > );

		// the C mirrors use the client's own numbering, so the loader (#23)
		// converts by casting. a change to either side breaks the build here.
		static_assert( P2SR_EVENT_COUNT == event_count );
		static_assert( P2SR_EVENT_MAP_LOADED == static_cast< int >( event_t::map_loaded ) );
		static_assert( P2SR_EVENT_LEVEL_START == static_cast< int >( event_t::level_start ) );
		static_assert( P2SR_EVENT_LEVEL_END == static_cast< int >( event_t::level_end ) );
		static_assert( P2SR_EVENT_CM_TIMER_START == static_cast< int >( event_t::cm_timer_start ) );
		static_assert( P2SR_EVENT_CM_TIMER_STOP == static_cast< int >( event_t::cm_timer_stop ) );
		static_assert( P2SR_EVENT_PLAYER_SPAWN == static_cast< int >( event_t::player_spawn ) );
		static_assert( P2SR_EVENT_RESTART == static_cast< int >( event_t::restart ) );
		static_assert( P2SR_EVENT_DEMO_START == static_cast< int >( event_t::demo_start ) );
		static_assert( P2SR_EVENT_DEMO_STOP == static_cast< int >( event_t::demo_stop ) );
		static_assert( P2SR_EVENT_MODE_CHANGED == static_cast< int >( event_t::mode_changed ) );
		static_assert( P2SR_EVENT_FRAME == static_cast< int >( event_t::frame ) );
		static_assert( P2SR_EVENT_ENTITY_INPUT == static_cast< int >( event_t::entity_input ) );
		static_assert( P2SR_EVENT_PORTAL_PLACED == static_cast< int >( event_t::portal_placed ) );
		static_assert( P2SR_EVENT_CM_FLAGS == static_cast< int >( event_t::cm_flags ) );

		static_assert( P2SR_RUN_MODE_RUN == static_cast< int >( run_mode_t::run ) );
		static_assert( P2SR_RUN_MODE_PRACTICE == static_cast< int >( run_mode_t::practice ) );
		static_assert( P2SR_COOP_NONE == static_cast< int >( coop_role_t::none ) );
		static_assert( P2SR_COOP_HOST == static_cast< int >( coop_role_t::host ) );
		static_assert( P2SR_COOP_GUEST == static_cast< int >( coop_role_t::guest ) );

		static_assert( P2SR_SETTING_TOGGLE == static_cast< int >( setting_type_t::toggle ) );
		static_assert( P2SR_SETTING_INTEGER == static_cast< int >( setting_type_t::integer ) );
		static_assert( P2SR_SETTING_DECIMAL == static_cast< int >( setting_type_t::decimal ) );
		static_assert( P2SR_SETTING_TEXT == static_cast< int >( setting_type_t::text ) );
		static_assert( P2SR_SETTING_KEY == static_cast< int >( setting_type_t::key ) );
		static_assert( P2SR_INVALID_SETTING == invalid_setting );

		static_assert( P2SR_VALUE_TOGGLE == static_cast< int >( ui_value_t::toggle ) );
		static_assert( P2SR_VALUE_INTEGER == static_cast< int >( ui_value_t::integer ) );
		static_assert( P2SR_VALUE_DECIMAL == static_cast< int >( ui_value_t::decimal ) );
		static_assert( P2SR_VALUE_TEXT == static_cast< int >( ui_value_t::text ) );

		static_assert( P2SR_TOAST_INFO == static_cast< int >( toast_t::info ) );
		static_assert( P2SR_TOAST_SUCCESS == static_cast< int >( toast_t::success ) );
		static_assert( P2SR_TOAST_WARNING == static_cast< int >( toast_t::warning ) );
		static_assert( P2SR_TOAST_ERROR == static_cast< int >( toast_t::error ) );

		static_assert( P2SR_MAX_MAP_NAME == max_map_name );
		static_assert( P2SR_BUTTON_ATTACK == button_attack && P2SR_BUTTON_JUMP == button_jump && P2SR_BUTTON_DUCK == button_duck );
		static_assert( P2SR_BUTTON_FORWARD == button_forward && P2SR_BUTTON_BACK == button_back && P2SR_BUTTON_USE == button_use );
		static_assert( P2SR_BUTTON_MOVE_LEFT == button_move_left && P2SR_BUTTON_MOVE_RIGHT == button_move_right );
		static_assert( P2SR_BUTTON_ATTACK2 == button_attack2 );

		// the layout mods are compiled against. these sizes are the 32-bit ABI
		// every mod is built for; any change to them is a breaking change.
		static_assert( sizeof( void* ) == 4, "the mod ABI below is 32-bit x86" );
		static_assert( sizeof( p2sr_vector_t ) == 12 );
		static_assert( sizeof( p2sr_player_state_t ) == 52 );
		static_assert( offsetof( p2sr_game_state_t, m_map ) == 4 );
		static_assert( offsetof( p2sr_game_state_t, m_tick ) == 4 + P2SR_MAX_MAP_NAME );
		static_assert( offsetof( p2sr_game_state_t, m_player ) == 148 );
		static_assert( sizeof( p2sr_game_state_t ) == 148 + 2 * 52 );
		static_assert( offsetof( p2sr_frame_event_t, m_frame ) == 8 );
		static_assert( offsetof( p2sr_frame_event_t, m_state ) == 16 );
		static_assert( offsetof( p2sr_mod_t, m_api_version ) == 16 );
		static_assert( sizeof( p2sr_mod_t ) == 28 );

		// v1.0's table: three header fields, then 40 functions. new functions
		// only ever go after store_get.
		static_assert( offsetof( p2sr_api_t, log ) == 12 );
		static_assert( offsetof( p2sr_api_t, store_get ) == 12 + 39 * sizeof( void* ) );
		static_assert( sizeof( p2sr_api_t ) == 12 + 40 * sizeof( void* ) );

		// the version packs major and minor and unpacks them again.
		static_assert( P2SR_API_MAJOR( P2SR_API_VERSION ) == P2SR_API_VERSION_MAJOR );
		static_assert( P2SR_API_MINOR( P2SR_API_VERSION ) == P2SR_API_VERSION_MINOR );
		static_assert( P2SR_API_VERSION == 0x00010000u );

		// the loader's check, as a function of its two inputs.
		bool compatible( std::uint32_t client_version, std::uint32_t mod_version ) {
			return P2SR_API_COMPATIBLE( client_version, mod_version );
		}

		std::uint32_t version_of( std::uint32_t major, std::uint32_t minor ) {
			return ( major << 16 ) | minor;
		}

		// same major and a newer or equal client minor loads; anything else
		// is refused.
		bool test_compatibility( ) {
			if( !compatible( version_of( 1, 5 ), version_of( 1, 2 ) ) || !compatible( version_of( 1, 2 ), version_of( 1, 2 ) ) )
				return false;
			if( compatible( version_of( 1, 0 ), version_of( 1, 2 ) ) || compatible( version_of( 2, 0 ), version_of( 1, 2 ) ) )
				return false;

			return !compatible( version_of( 1, 2 ), version_of( 2, 0 ) ) && compatible( P2SR_API_VERSION, P2SR_API_VERSION );
		}

		// a struct filled by an older side reports only the fields it knew.
		bool test_has_field( ) {
			p2sr_api_t api{ };
			api.m_size = sizeof( api );
			if( !P2SR_HAS_FIELD( p2sr_api_t, &api, store_get ) || !P2SR_HAS_FIELD( p2sr_api_t, &api, log ) )
				return false;

			api.m_size = static_cast< std::uint32_t >( offsetof( p2sr_api_t, store_get ) );
			if( P2SR_HAS_FIELD( p2sr_api_t, &api, store_get ) || !P2SR_HAS_FIELD( p2sr_api_t, &api, store_set ) )
				return false;

			p2sr_mod_t mod{ };
			mod.m_size = static_cast< std::uint32_t >( offsetof( p2sr_mod_t, m_api_version ) );

			return !P2SR_HAS_FIELD( p2sr_mod_t, &mod, m_api_version ) && P2SR_HAS_FIELD( p2sr_mod_t, &mod, m_data_folder );
		}

		// the game state mirror carries the same data as the client's snapshot:
		// a field-by-field copy fits and the map name has the same limit.
		bool test_game_state_mirror( ) {
			constexpr char map[]{ "sp_a2_bts1" };
			game_state_t   state{ };
			std::memcpy( state.m_map, map, sizeof( map ) );
			state.m_player.m_buttons = button_jump | button_duck;

			p2sr_game_state_t mirror{ };
			mirror.m_size = sizeof( mirror );
			std::memcpy( mirror.m_map, state.m_map, sizeof( mirror.m_map ) );
			mirror.m_player.m_buttons = state.m_player.m_buttons;

			return std::strcmp( mirror.m_map, "sp_a2_bts1" ) == 0 && ( mirror.m_player.m_buttons & P2SR_BUTTON_JUMP ) && ( mirror.m_player.m_buttons & P2SR_BUTTON_DUCK );
		}

		// the entry point's name and type are what the loader looks up.
		bool test_entry_point( ) {
			p2sr_mod_init_fn_t init{ };

			return std::strcmp( P2SR_MOD_INIT_NAME, "p2sr_mod_init" ) == 0 && init == nullptr;
		}

		constexpr test_t tests[]{
		    { "mod api compatibility", test_compatibility },
		    { "mod api has field", test_has_field },
		    { "mod api game state mirror", test_game_state_mirror },
		    { "mod api entry point", test_entry_point },
		};
	}

	// mods tests go here, in this file only.
	test_table_t mods_tests( ) noexcept {
		return make_table( tests );
	}
}
