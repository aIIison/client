#include "sample_game_options.h"

#include "settings/settings_keys.h"
#include "settings/settings_layout.h"
#include "text.h"

#include <cstdlib>
#include <cstring>

namespace p2sr::sandbox {
	SampleGameOptions::SampleGameOptions( Ui& ui, Config& config, settings::SettingsScreen& settings,
	                                      settings::MenuSounds& menu_sounds )
	    : m_ui( ui ), m_config( config ), m_settings( settings ), m_menu_sounds( menu_sounds ) {
	}

	bool SampleGameOptions::setting_text( void* context, const char* setting, const char*& label,
	                                      const char*& description ) {
		const Config&         config = static_cast< SampleGameOptions* >( context )->m_config;
		const setting_info_t* info   = config.info( config.find( setting ) );
		if( !info )
			return false;

		label       = info->m_label;
		description = info->m_description;

		return true;
	}

	bool SampleGameOptions::variable( void* context, const char* name, float& value ) {
		const auto& options = *static_cast< SampleGameOptions* >( context );
		if( options.m_menu_sounds.value( name, value ) )
			return true;

		const auto& variables = options.m_variables;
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

		if( options.m_menu_sounds.set( name.c_str( ), space + 1 ) )
			return true;

		if( options.m_variables.count( name ) ) {
			options.m_variables[ name ] = std::strtof( space + 1, nullptr );
		}
		else if( name == "bind" || name == "unbind" ) {
			const char*       key_start = std::strchr( space, '"' ) + 1;
			const char*       key_end   = std::strchr( key_start, '"' );
			const std::string key( key_start, key_end );
			std::string       bound;

			if( name == "bind" ) {
				const char* bind_start = std::strchr( key_end + 1, '"' ) + 1;
				bound.assign( bind_start, std::strchr( bind_start, '"' ) );
			}

			options.m_binds[ settings::key_named( key.c_str( ) ) ] = bound;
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

	void SampleGameOptions::add_bind( const char* key, const char* command ) {
		m_extra_binds[ key ] = command;
	}

	void SampleGameOptions::open_dropdown( ) {
		const game_options::GameOptionsModel& model = m_screen.model( );
		for( std::size_t index = 0; index < *model.row_count( ); ++index ) {
			const game_options::option_row_t& row = model.rows( )[ index ];
			if( row.m_page == static_cast< std::int32_t >( m_page ) &&
			    row.m_kind == static_cast< std::int32_t >( game_options::option_kind_t::choice ) &&
			    m_screen.dropdown( ).open( row.m_id ) )
				return;
		}
	}

	bool SampleGameOptions::start( const std::string& page ) {
		// a runner's setup, from the game's defaults with a few changes.
		m_variables = {
		    { "mat_monitorgamma", 2.2f }, { "fps_max", 300.0f },        { "mat_vsync", 0.0f },
		    { "mat_antialias", 4.0f },    { "mat_forceaniso", 8.0f },   { "gpu_level", 3.0f },
		    { "cpu_level", 2.0f },        { "gpu_mem_level", 2.0f },    { "mat_motion_blur_enabled", 0.0f },
		    { "cl_fov", 90.0f },          { "cl_viewmodelfov", 50.0f }, { "volume", 0.35f },
		    { "snd_musicvolume", 0.0f },  { "voice_scale", 1.0f },      { "snd_mute_losefocus", 1.0f },
		    { "sensitivity", 0.42f },     { "m_pitch", 0.022f },        { "m_rawinput", 1.0f },
		};

		const char* binds[][ 2 ]{
		    { "w", "+forward; +remote_view" },
		    { "s", "+back" },
		    { "a", "+moveleft" },
		    { "d", "+moveright" },
		    { "SPACE", "+jump" },
		    { "MWHEELDOWN", "+jump" },
		    { "MWHEELUP", "+jump" },
		    { "SHIFT", "+duck" },
		    { "ALT", "+p2sr_setting_on slow_walk" },
		    { "e", "+use" },
		    { "MOUSE1", "+attack" },
		    { "MOUSE2", "+attack2" },
		    { "f", "+mouse_menu" },
		    { "y", "say" },
		    { "u", "say_team" },
		    { "PAUSE", "pause" },
		    { "F5", "jpeg" },
		    { "`", "toggleconsole" },
		    { "r", "p2sr_restart" },
		    { "F6", "p2sr_practice save_bookmark" },
		    { "F7", "p2sr_practice load_bookmark" },
		    { "v", "p2sr_practice noclip" },
		};

		for( const auto& bind : binds )
			m_binds[ settings::key_named( bind[ 0 ] ) ] = bind[ 1 ];

		for( const auto& bind : m_extra_binds )
			m_binds[ settings::key_named( bind.first.c_str( ) ) ] = bind.second;

		game_options::sources_t sources{ };
		sources.m_variable        = &variable;
		sources.m_command         = &command;
		sources.m_video_mode      = &video_mode;
		sources.m_binding         = &binding;
		sources.m_setting_text    = &setting_text;
		sources.m_setting_section = []( void* context, const char* setting ) -> const char* {
			const Config&         config = static_cast< SampleGameOptions* >( context )->m_config;
			const setting_info_t* info   = config.info( config.find( setting ) );

			return info ? settings::shown_section( *info ) : nullptr;
		};

		if( m_actions ) {
			sources.m_custom_action = []( void* context, std::size_t index, char* command, std::size_t command_size,
			                              char* name, std::size_t name_size ) {
				const auto& actions = static_cast< SampleGameOptions* >( context )->m_actions->actions( );
				if( index >= actions.size( ) )
					return false;

				copy_text( command, command_size, custom_actions::action_bind( actions[ index ].m_id ) );
				copy_text( name, name_size, actions[ index ].m_name );

				return true;
			};

			sources.m_key_remap = []( void* context, std::size_t index, game_options::key_remap_t& remap ) {
				return game_options::remap_at( static_cast< SampleGameOptions* >( context )->m_actions->actions( ),
				                               index, remap );
			};
		}

		sources.m_context = this;

		if( !m_screen.install( sources, m_ui, m_settings ) )
			return false;

		m_page = game_options::page_t::video;

		if( page == "audio" )
			m_page = game_options::page_t::audio;
		else if( page == "controls" )
			m_page = game_options::page_t::controls;

		return m_screen.open( m_page );
	}
}
