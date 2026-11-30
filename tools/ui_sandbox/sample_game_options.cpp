#include "sample_game_options.h"

#include "settings/settings_keys.h"

#include <cstdlib>
#include <cstring>

namespace p2sr::sandbox {
	namespace {
		std::int32_t code_of( const char* name ) {
			for( std::int32_t code = 1; code <= settings::key_last; ++code ) {
				if( std::strcmp( settings::engine_key_name( code ), name ) == 0 )
					return code;
			}
			return settings::key_none;
		}
	}

	SampleGameOptions::SampleGameOptions( Ui& ui, settings::SettingsScreen& settings )
	    : m_ui( ui ), m_settings( settings ) {
	}

	bool SampleGameOptions::variable( void* context, const char* name, float& value ) {
		const auto& variables = static_cast< SampleGameOptions* >( context )->m_variables;
		const auto  found     = variables.find( name );
		if( found == variables.end( ) )
			return false;

		value = found->second;
		return true;
	}

	// "<cvar> <value>" changes the cvar; bind and unbind change the binds.
	bool SampleGameOptions::command( void* context, const char* command ) {
		auto&       options = *static_cast< SampleGameOptions* >( context );
		const char* space   = std::strchr( command, ' ' );
		if( !space )
			return true;

		const std::string name( command, space );
		if( options.m_variables.count( name ) ) {
			options.m_variables[ name ] = std::strtof( space + 1, nullptr );
		} else if( name == "bind" || name == "unbind" ) {
			const char*       key_start = std::strchr( space, '"' ) + 1;
			const char*       key_end   = std::strchr( key_start, '"' );
			const std::string key( key_start, key_end );
			std::string       bound;
			if( name == "bind" ) {
				const char* bind_start = std::strchr( key_end + 1, '"' ) + 1;
				bound.assign( bind_start, std::strchr( bind_start, '"' ) );
			}
			options.m_binds[ code_of( key.c_str( ) ) ] = bound;
		}
		return true;
	}

	bool SampleGameOptions::video_mode( void*, game_options::video_mode_t& mode ) {
		mode = { 1920, 1080, game_options::display_mode_t::fullscreen };
		return true;
	}

	const char* SampleGameOptions::binding( void* context, std::int32_t code ) {
		const auto& binds = static_cast< SampleGameOptions* >( context )->m_binds;
		const auto  found = binds.find( code );
		return found == binds.end( ) ? "" : found->second.c_str( );
	}

	bool SampleGameOptions::start( const std::string& page ) {
		// a runner's setup, from the game's defaults with a few changes.
		m_variables = {
		    { "mat_monitorgamma", 2.2f },
		    { "fps_max", 300.0f },
		    { "mat_vsync", 0.0f },
		    { "mat_antialias", 4.0f },
		    { "mat_forceaniso", 8.0f },
		    { "gpu_level", 3.0f },
		    { "cpu_level", 2.0f },
		    { "gpu_mem_level", 2.0f },
		    { "mat_motion_blur_enabled", 0.0f },
		    { "volume", 0.35f },
		    { "snd_musicvolume", 0.0f },
		    { "voice_scale", 1.0f },
		    { "snd_mute_losefocus", 1.0f },
		    { "sensitivity", 0.42f },
		    { "m_pitch", 0.022f },
		    { "m_rawinput", 1.0f },
		};
		const char* binds[][ 2 ]{
		    { "w", "+forward; +remote_view" },
		    { "s", "+back" },
		    { "a", "+moveleft" },
		    { "d", "+moveright" },
		    { "SPACE", "+jump" },
		    { "MWHEELDOWN", "+jump" },
		    { "SHIFT", "+duck" },
		    { "e", "+use" },
		    { "MOUSE1", "+attack" },
		    { "MOUSE2", "+attack2" },
		    { "f", "+mouse_menu" },
		    { "y", "say" },
		    { "u", "say_team" },
		    { "PAUSE", "pause" },
		    { "F5", "jpeg" },
		    { "`", "toggleconsole" },
		};
		for( const auto& bind : binds )
			m_binds[ code_of( bind[ 0 ] ) ] = bind[ 1 ];

		game_options::sources_t sources{ };
		sources.m_variable   = &variable;
		sources.m_command    = &command;
		sources.m_video_mode = &video_mode;
		sources.m_binding    = &binding;
		sources.m_context    = this;
		if( !m_screen.install( sources, m_ui, m_settings ) )
			return false;

		game_options::page_t shown = game_options::page_t::video;
		if( page == "audio" )
			shown = game_options::page_t::audio;
		else if( page == "controls" )
			shown = game_options::page_t::controls;
		return m_screen.open( shown );
	}
}
