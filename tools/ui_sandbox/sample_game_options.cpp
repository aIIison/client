#include "sample_game_options.h"

#include "callback.h"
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

	bool SampleGameOptions::setting_text( const char* setting, const char*& label, const char*& description ) const {
		const setting_info_t* info = m_config.info( m_config.find( setting ) );

		if( !info )
			return false;

		label       = info->m_label;
		description = info->m_description;

		return true;
	}

	const char* SampleGameOptions::setting_section( const char* setting ) const {
		const setting_info_t* info = m_config.info( m_config.find( setting ) );

		return info ? settings::shown_section( *info ) : nullptr;
	}

	bool SampleGameOptions::variable( const char* name, float& value ) const {
		if( m_menu_sounds.value( name, value ) )
			return true;

		const auto found = m_variables.find( name );

		if( found == m_variables.end( ) )
			return false;

		value = found->second;

		return true;
	}

	// "<cvar> <value>" changes the cvar; bind and unbind change the binds.
	bool SampleGameOptions::command( const char* command ) {
		const char* space = std::strchr( command, ' ' );

		if( !space )
			return true;

		// the word before the space is the command.
		const std::string name( command, space );

		if( m_menu_sounds.set( name.c_str( ), space + 1 ) )
			return true;

		// a known cvar changes, or a bind does.
		if( m_variables.count( name ) )
			m_variables[ name ] = std::strtof( space + 1, nullptr );

		else if( name == "bind" || name == "unbind" )
			change_bind( space, name == "bind" );

		return true;
	}

	// a line's `"<key>"`, and for bind the `"<command>"` after it.
	void SampleGameOptions::change_bind( const char* quoted, bool bind ) {
		const char*       key_start = std::strchr( quoted, '"' ) + 1;
		const char*       key_end   = std::strchr( key_start, '"' );
		const std::string key( key_start, key_end );
		std::string       bound;

		if( bind ) {
			const char* bind_start = std::strchr( key_end + 1, '"' ) + 1;
			bound.assign( bind_start, std::strchr( bind_start, '"' ) );
		}

		m_binds[ settings::key_named( key.c_str( ) ) ] = bound;
	}

	bool SampleGameOptions::video_mode( void*, game_options::video_mode_t& mode ) {
		mode = { 1920, 1080, game_options::display_mode_t::fullscreen };
		return true;
	}

	const char* SampleGameOptions::binding( std::int32_t code ) const {
		const auto found = m_binds.find( code );

		return found == m_binds.end( ) ? "" : found->second.c_str( );
	}

	bool SampleGameOptions::custom_action( std::size_t index, char* command, std::size_t command_size, char* name,
	                                       std::size_t name_size ) const {
		const auto& actions = m_actions->actions( );

		if( index >= actions.size( ) )
			return false;

		copy_text( command, command_size, custom_actions::action_bind( actions[ index ].m_id ) );
		copy_text( name, name_size, actions[ index ].m_name );

		return true;
	}

	bool SampleGameOptions::key_remap( std::size_t index, game_options::key_remap_t& remap ) const {
		return game_options::remap_at( m_actions->actions( ), index, remap );
	}

	void SampleGameOptions::add_bind( const char* key, const char* command ) {
		m_extra_binds[ key ] = command;
	}

	void SampleGameOptions::open_dropdown( ) {
		const game_options::GameOptionsModel& model = m_screen.model( );

		// the page's first choice row.
		for( std::size_t index = 0; index < *model.row_count( ); ++index ) {
			const game_options::option_row_t& row = model.rows( )[ index ];

			if( row.m_page == static_cast< std::int32_t >( m_page ) &&
			    row.m_kind == static_cast< std::int32_t >( game_options::option_kind_t::choice ) &&
			    m_screen.dropdown( ).open( row.m_id ) )
				return;
		}
	}

	bool SampleGameOptions::start( const std::string& page ) {
		// the made-up game first: the screen reads it as it installs.
		set_sample_variables( );
		set_sample_binds( );

		if( !install_screen( ) )
			return false;

		m_page = game_options::page_t::video;

		// the page named.
		if( page == "audio" )
			m_page = game_options::page_t::audio;

		else if( page == "controls" )
			m_page = game_options::page_t::controls;

		return m_screen.open( m_page );
	}

	// a runner's setup, from the game's defaults with a few changes.
	void SampleGameOptions::set_sample_variables( ) {
		m_variables = {
		    { "mat_monitorgamma", 2.2f }, { "fps_max", 300.0f },        { "mat_vsync", 0.0f },
		    { "mat_antialias", 4.0f },    { "mat_forceaniso", 8.0f },   { "gpu_level", 3.0f },
		    { "cpu_level", 2.0f },        { "gpu_mem_level", 2.0f },    { "mat_motion_blur_enabled", 0.0f },
		    { "cl_fov", 90.0f },          { "cl_viewmodelfov", 50.0f }, { "volume", 0.35f },
		    { "snd_musicvolume", 0.0f },  { "voice_scale", 1.0f },      { "snd_mute_losefocus", 1.0f },
		    { "sensitivity", 0.42f },     { "m_pitch", 0.022f },        { "m_rawinput", 1.0f },
		};
	}

	void SampleGameOptions::set_sample_binds( ) {
		// key names and what each is bound to.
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

		// the sample's own first.
		for( const auto& bind : binds )
			m_binds[ settings::key_named( bind[ 0 ] ) ] = bind[ 1 ];

		// then the ones added on top.
		for( const auto& bind : m_extra_binds )
			m_binds[ settings::key_named( bind.first.c_str( ) ) ] = bind.second;
	}

	// the screen reads the made-up cvars and binds.
	bool SampleGameOptions::install_screen( ) {
		// the screen's questions go to the members below.
		game_options::sources_t sources{ };
		sources.m_variable        = member_callback< &SampleGameOptions::variable >;
		sources.m_command         = member_callback< &SampleGameOptions::command >;
		sources.m_video_mode      = &video_mode;
		sources.m_binding         = member_callback< &SampleGameOptions::binding >;
		sources.m_setting_text    = member_callback< &SampleGameOptions::setting_text >;
		sources.m_setting_section = member_callback< &SampleGameOptions::setting_section >;

		if( m_actions ) {
			// custom actions only when the sample has them.
			sources.m_custom_action = member_callback< &SampleGameOptions::custom_action >;
			sources.m_key_remap     = member_callback< &SampleGameOptions::key_remap >;
		}

		sources.m_context = this;

		return m_screen.install( sources, m_ui, m_settings );
	}
}
