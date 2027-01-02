#pragma once

#include "fake_game/test_client.h"
#include "feature_table.h"
#include "game_options/game_options_model.h"
#include "game_options/game_options_screen.h"
#include "game_options/old_keys.h"
#include "in_game/game_options_commands.h"
#include "private_member.h"
#include "screen_input.h"
#include "settings/open_settings.h"
#include "settings/settings_keys.h"
#include "settings/settings_model.h"
#include "settings/settings_screen.h"
#include "test_support.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

// what the test files split from test_game_options.cpp share.
namespace p2sr::tests {
	using game_options::display_mode_t;

	using game_options::GameOptionsModel;

	using game_options::GameOptionsScreen;

	using game_options::KeyMapScreen;

	using game_options::move_old_commands;

	using game_options::option_kind_t;

	using game_options::option_row_t;

	namespace {
		std::size_t GameOptionsModel::* g_setting_bind_count{ };

		// the picture's keys, and what the chosen one does.
		std::vector< game_options::key_view_t > KeyMapScreen::* g_keys{ };
		std::vector< game_options::job_view_t > KeyMapScreen::* g_jobs{ };
		std::size_t KeyMapScreen::* g_job_count{ };
	}

	template struct private_member_t< g_setting_bind_count, &GameOptionsModel::m_setting_bind_count >;
	template struct private_member_t< g_keys, &KeyMapScreen::m_keys >;
	template struct private_member_t< g_jobs, &KeyMapScreen::m_jobs >;
	template struct private_member_t< g_job_count, &KeyMapScreen::m_job_count >;

	// a client whose game has the variables that the options show. its console runs each line at once, so a row that is read
	// again has what was set. Settings, with its pages, is there after start_pages( ).
	struct options_bench_t {
		TestClient                m_client;
		FakeGame&                 m_game{ m_client.game( ) };
		GameOptionsScreen&        m_screen{ m_client.get< GameOptionsScreen >( ) };
		GameOptionsModel&         m_model{ m_screen.model( ) };
		settings::SettingsScreen& m_settings{ m_client.get< settings::OpenSettings >( ).screen( ) };

		options_bench_t( ) {
			m_game.m_runs_at_once = true;
			m_game.m_view         = fake_view_t{ { }, 1920.0f, 1080.0f };  // the size is known, the display mode isn't

			m_game.m_variables = {
			    { "mat_monitorgamma", "2.2" },
			    { "mat_viewportscale", "1" },
			    { "fps_max", "300" },
			    { "mat_vsync", "0" },
			    { "mat_antialias", "4" },
			    { "mat_forceaniso", "3" },
			    { "gpu_level", "3" },
			    { "cpu_level", "2" },
			    { "mat_motion_blur_enabled", "1" },
			    { "cl_fov", "90" },
			    { "r_portal_use_pvs_optimization", "1" },
			    { "save_screenshot", "1" },
			    { "volume", "0.35" },
			    { "snd_musicvolume", "0" },
			    { "voice_scale", "1" },
			    { "snd_mute_losefocus", "1" },
			    { "sensitivity", "0.42" },
			    { "m_pitch", "0.022" },
			    { "m_rawinput", "1" },
			};
		}

		bool start_pages( ) {
			return m_client.start_settings( ) && m_client.start< GameOptionsScreen >( );
		}
	};

	// every line the game got, each with a ';' after it.
	inline std::string sent( const FakeGame& game ) {
		std::string text;

		for( const std::string& line : game.m_commands )
			text += line + ";";

		return text;
	}

	// a variable of the game as a number; 0 for none.
	inline float value_of( const FakeGame& game, const char* variable ) {
		const auto found = game.m_variables.find( variable );
		return found == game.m_variables.end( ) ? 0.0f : std::strtof( found->second.c_str( ), nullptr );
	}

	// a key row by its label; null for none.
	inline const option_row_t* row_of( const GameOptionsModel& model, const char* label ) {
		for( std::size_t index = 0; index < *model.row_count( ); ++index ) {
			if( !model.rows( )[ index ].m_heading && std::strcmp( model.rows( )[ index ].m_label, label ) == 0 )
				return &model.rows( )[ index ];
		}

		return nullptr;
	}

	// the row of an option id; null for none.
	inline const option_row_t* row_with( const GameOptionsModel& model, std::int32_t id ) {
		for( std::size_t index = 0; index < *model.row_count( ); ++index ) {
			if( model.rows( )[ index ].m_id == id )
				return &model.rows( )[ index ];
		}

		return nullptr;
	}

	// a key option's keys as their names for people show them ("" for none).
	inline bool keys_are( const GameOptionsModel& model, const char* command, const char* keys ) {
		const std::string shown = model.key_labels_of( command );
		if( shown != keys ) {
			std::printf( "\n  %s has '%s', expected '%s'\n", command, shown.c_str( ), keys );
			return false;
		}

		return true;
	}

	// a value option by its row's label; option_count( ) for none.
	inline std::size_t option_of( const GameOptionsModel& model, const char* label ) {
		for( std::size_t option = 0; option < GameOptionsModel::option_count( ); ++option ) {
			std::size_t     found{ };
			settings::row_t row{ };

			if( !model.find_row( model.name_of( option ), found ) )
				continue;

			model.fill_row( found, row );
			if( std::strcmp( row.m_label, label ) == 0 )
				return found;
		}

		return GameOptionsModel::option_count( );
	}

	// its row's id on Settings' list.
	inline setting_id_t game_row_id( std::size_t option ) {
		return settings::game_row_base + static_cast< setting_id_t >( option );
	}

	// that option's row as Settings shows it; a blank one for none.
	inline settings::row_t value_row( const GameOptionsModel& model, const char* label ) {
		settings::row_t row{ };
		model.fill_row( option_of( model, label ), row );

		return row;
	}

	inline bool value_is( const GameOptionsModel& model, const char* label, const char* value ) {
		const settings::row_t row = value_row( model, label );
		if( std::strcmp( row.m_value, value ) != 0 ) {
			std::printf( "\n  %s shows '%s', expected '%s'\n", label, row.m_value, value );
			return false;
		}

		return true;
	}

	// the pages read the game again.
	inline void refresh_pages( GameOptionsScreen& screen ) {
		const char* refresh[]{ "p2sr_options", "refresh" };
		game_options::options_answer( screen, 2, refresh );
	}

	// feature row sources that do nothing, everything available.
	inline void apply_nothing( void*, feature_t, int, bool ) {
	}

	inline bool always_available( void*, feature_t ) {
		return true;
	}
}
