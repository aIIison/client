#pragma once

#include "feature_table.h"
#include "game_options/game_options_model.h"
#include "game_options/game_options_screen.h"
#include "game_options/old_keys.h"
#include "settings/settings_keys.h"
#include "screen_input.h"
#include "settings/settings_model.h"
#include "settings/settings_screen.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>

// what the test files split from test_game_options.cpp share.
namespace p2sr::tests {
	using game_options::display_mode_t;

	using game_options::GameOptionsModel;

	using game_options::GameOptionsScreen;

	using game_options::move_old_commands;

	using game_options::option_kind_t;

	using game_options::option_row_t;

	using game_options::sources_t;

	using game_options::video_mode_t;

	// a made-up game: its cvars, its binds, the commands it was sent, and
	// a video mode. "<cvar> <value>", bind and unbind lines change them,
	// as the console would.
	struct fake_game_t {
		std::map< std::string, float >        m_variables;
		std::map< std::int32_t, std::string > m_binds;
		std::string                           m_log;
		bool                                  m_waits{ };  // the console runs what it is sent only when run_waiting says
		std::vector< std::string >            m_waiting;
		std::string                           m_changed;  // "<variable> <value>;" per row the page set
		video_mode_t                          m_mode{ 1920, 1080, display_mode_t::unknown };

		// bind "<key>" "<command>" and unbind "<key>", as the pages send them.
		void apply_bind( const char* command ) {
			const bool bind = std::strncmp( command, "bind \"", 6 ) == 0;
			if( !bind && std::strncmp( command, "unbind \"", 8 ) != 0 )
				return;

			const char*       key_start = std::strchr( command, '"' ) + 1;
			const char*       key_end   = std::strchr( key_start, '"' );
			const std::string key( key_start, key_end );
			std::string       bound;

			if( bind ) {
				const char* bind_start = std::strchr( key_end + 1, '"' ) + 1;
				bound.assign( bind_start, std::strchr( bind_start, '"' ) );
			}

			m_binds[ settings::key_named( key.c_str( ) ) ] = bound;
		}

		static bool read_variable( void* context, const char* name, float& value ) {
			auto&      game  = *static_cast< fake_game_t* >( context );
			const auto found = game.m_variables.find( name );
			if( found == game.m_variables.end( ) )
				return false;

			value = found->second;
			return true;
		}

		void apply( const char* command ) {
			apply_bind( command );

			const char* space = std::strchr( command, ' ' );
			if( !space )
				return;

			const std::string name( command, space );
			if( m_variables.count( name ) )
				m_variables[ name ] = std::strtof( space + 1, nullptr );
		}

		static bool run_command( void* context, const char* command ) {
			auto& game = *static_cast< fake_game_t* >( context );
			game.m_log += command;
			game.m_log += ";";

			if( game.m_waits )
				game.m_waiting.push_back( command );
			else
				game.apply( command );

			return true;
		}

		// the game's next frame.
		void run_waiting( ) {
			for( const std::string& command : m_waiting )
				apply( command.c_str( ) );

			m_waiting.clear( );
		}

		static bool read_video_mode( void* context, video_mode_t& mode ) {
			mode = static_cast< fake_game_t* >( context )->m_mode;
			return true;
		}

		static const char* read_binding( void* context, std::int32_t code ) {
			const auto& binds = static_cast< fake_game_t* >( context )->m_binds;
			const auto  found = binds.find( code );

			return found == binds.end( ) ? nullptr : found->second.c_str( );
		}

		static void note_changed( void* context, const char* variable, float value ) {
			char line[ 64 ];
			std::snprintf( line, sizeof( line ), "%s %g;", variable, value );
			static_cast< fake_game_t* >( context )->m_changed += line;
		}

		// the fake game as the model's sources.
		sources_t sources( ) {
			sources_t sources{ };
			sources.m_variable   = read_variable;
			sources.m_command    = run_command;
			sources.m_video_mode = read_video_mode;
			sources.m_binding    = read_binding;
			sources.m_changed    = note_changed;

			sources.m_context = this;
			return sources;
		}
	};

	inline fake_game_t sample_game( ) {
		fake_game_t game;
		game.m_variables = {
		    { "mat_monitorgamma", 2.2f },
		    { "mat_viewportscale", 1.0f },
		    { "r_intensity", 1.0f },
		    { "fps_max", 300.0f },
		    { "mat_vsync", 0.0f },
		    { "mat_antialias", 4.0f },
		    { "mat_forceaniso", 3.0f },
		    { "gpu_level", 3.0f },
		    { "cpu_level", 2.0f },
		    { "mat_motion_blur_enabled", 1.0f },
		    { "cl_fov", 90.0f },
		    { "r_portal_use_pvs_optimization", 1.0f },
		    { "save_screenshot", 1.0f },
		    { "volume", 0.35f },
		    { "snd_musicvolume", 0.0f },
		    { "voice_scale", 1.0f },
		    { "snd_mute_losefocus", 1.0f },
		    { "sensitivity", 0.42f },
		    { "m_pitch", 0.022f },
		    { "m_rawinput", 1.0f },
		};

		return game;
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

	// keeps what a console command prints, a line each.
	inline void append_line( void* context, const char* line ) {
		*static_cast< std::string* >( context ) += std::string( line ) + "\n";
	}

	// p2sr_options refresh: the pages read the game again.
	inline void refresh_pages( GameOptionsScreen& screen ) {
		std::string printed;
		const char* refresh[]{ "p2sr_options", "refresh" };
		screen.command( 2, refresh, append_line, &printed );
	}

	// feature row sources that do nothing, everything available.
	inline void apply_nothing( void*, feature_t, int, bool ) {
	}

	inline bool always_available( void*, feature_t ) {
		return true;
	}
}
