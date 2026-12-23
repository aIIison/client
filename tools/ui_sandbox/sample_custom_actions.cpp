#include "sample_custom_actions.h"

#include "callback.h"
#include "game_options/game_options_screen.h"
#include "settings/settings_keys.h"

#include <iterator>

namespace p2sr::sandbox {
	SampleCustomActions::SampleCustomActions( Ui& ui, Config& config, SampleGameOptions& options )
	    : m_ui( ui ), m_config( config ), m_options( options ) {
	}

	bool SampleCustomActions::prepare( ) {
		if( !m_actions.install( m_config ) )
			return false;

		// a zoom while held, a crouch toggle and a quieter coop, the first two on keys.
		const std::uint32_t zoom   = m_actions.add( "Crouch zoom" );
		const std::uint32_t crouch = m_actions.add( "Crouch toggle" );
		const std::uint32_t quiet  = m_actions.add( "Quiet music" );
		const std::uint32_t scroll = m_actions.add( "Scroll jump" );
		const bool          held   = add_zoom( zoom ) && add_crouch_toggle( crouch );
		const bool          added  = held && add_quiet_music( quiet ) && add_scroll_jump( scroll );

		m_options.set_custom_actions( &m_actions );
		m_options.add_bind( "MOUSE4", custom_actions::action_bind( zoom ).c_str( ) );
		m_options.add_bind( "c", custom_actions::action_bind( crouch ).c_str( ) );

		// a Settings row's key, for Your keys.
		m_options.add_bind( "g", "p2sr_setting_toggle fullgame_chapter_splits" );

		return added && install_page( );
	}

	bool SampleCustomActions::add_zoom( std::uint32_t id ) {
		using namespace custom_actions;

		const bool options = m_actions.add_step( id, { step_kind_t::option, "cl_fov", "60" } ) &&
		                     m_actions.add_step( id, { step_kind_t::option, "sensitivity", "0.3" } );

		return m_actions.set_mode( id, mode_t::hold ) && options &&
		       m_actions.add_step( id, { step_kind_t::game_action, "+duck", "" } );
	}

	bool SampleCustomActions::add_crouch_toggle( std::uint32_t id ) {
		using namespace custom_actions;

		return m_actions.set_mode( id, mode_t::toggle ) &&
		       m_actions.add_step( id, { step_kind_t::game_action, "+duck", "" } );
	}

	bool SampleCustomActions::add_quiet_music( std::uint32_t id ) {
		using namespace custom_actions;

		return m_actions.set_condition( id, settings::only_in::coop ) &&
		       m_actions.add_step( id, { step_kind_t::option, "snd_musicvolume", "0" } ) &&
		       m_actions.add_step( id, { step_kind_t::option, "volume", "20" } );
	}

	bool SampleCustomActions::add_scroll_jump( std::uint32_t id ) {
		using namespace custom_actions;

		return m_actions.set_mode( id, mode_t::hold ) &&
		       m_actions.add_step( id, { step_kind_t::key_remap, "MWHEELUP", "+jump" } ) &&
		       m_actions.add_step( id, { step_kind_t::key_remap, "MWHEELDOWN", "+duck" } );
	}

	bool SampleCustomActions::start( const std::string& state ) {
		set_owners( );

		if( state == "keys" )
			return show_keys( );
		if( state == "map" )
			return show_map( );

		game_options::GameOptionsScreen& page = m_options.screen( );
		if( !page.open( ) || !page.select_section( page.action_section( ) ) )
			return false;

		if( state == "editor" )
			show_editor( );

		if( state == "remap_key" || state == "remap" )
			return show_remap( state == "remap" );

		return true;
	}

	bool SampleCustomActions::install_page( ) {
		// the page over the sample actions, with the made-up keys.
		custom_actions::page_sources_t sources{ };
		sources.m_ui      = &m_ui;
		sources.m_actions = &m_actions;
		sources.m_context = this;
		sources.m_rows    = member_callback< &SampleCustomActions::step_rows >;
		sources.m_keys    = member_callback< &SampleCustomActions::key_labels >;
		sources.m_capture = member_callback< &SampleCustomActions::capture_key >;
		sources.m_unbind  = member_callback< &SampleCustomActions::clear_key >;

		sources.m_set_condition = member_callback< &SampleCustomActions::set_condition >;

		return m_page.install( sources );
	}

	std::vector< custom_actions::step_row_t > SampleCustomActions::step_rows( ) {
		game_options::GameOptionsModel& model = m_options.screen( ).model( );
		model.refresh( );

		return custom_actions::step_rows( m_config, model );
	}

	std::string SampleCustomActions::key_labels( const char* command ) {
		return m_options.screen( ).model( ).key_labels_of( command );
	}

	bool SampleCustomActions::capture_key( const char* command ) {
		return m_options.screen( ).capture_setting_bind( command );
	}

	bool SampleCustomActions::set_condition( std::uint32_t action, settings::condition_t condition ) {
		return m_options.screen( ).set_action_condition( action, condition );
	}

	bool SampleCustomActions::clear_key( const char* command ) {
		return m_options.screen( ).clear_setting_bind( command );
	}

	// as the client joins them (SettingsPart::set_game_option_owners).
	void SampleCustomActions::set_owners( ) {
		using custom_actions::CustomActionsPage;

		game_options::owners_t owners{ };
		owners.m_context        = this;
		owners.m_setting        = member_callback< &SampleCustomActions::setting_named >;
		owners.m_action_entries = member_callback< &SampleCustomActions::m_page, &CustomActionsPage::search_entries >;
		owners.m_show_action    = member_callback< &SampleCustomActions::m_page, &CustomActionsPage::show_action >;
		owners.m_actions_opened = member_callback< &SampleCustomActions::m_page, &CustomActionsPage::refresh >;
		owners.m_actions_escape = member_callback< &SampleCustomActions::m_page, &CustomActionsPage::escape >;
		owners.m_action_steps   = member_callback< &SampleCustomActions::m_page, &CustomActionsPage::steps_text >;

		m_options.screen( ).set_owners( owners );
	}

	setting_id_t SampleCustomActions::setting_named( const char* name ) const {
		return m_config.find( name );
	}

	// a runner's keys, three of them different in challenge mode and one in coop, with X chosen.
	bool SampleCustomActions::show_map( ) {
		constexpr const char* binds[][ 2 ]{
		    { "w", "+forward" },
		    { "CTRL", "+duck" },
		    { "SHIFT", "+p2sr_setting_on slow_walk" },
		    { "ALT", "" },
		    { "TAB", "+remote_view; +mouse_menu_taunt" },
		    { "q", "+mouse_menu" },
		    { "t", "+voicerecord" },
		    { "f", "+mouse_menu_taunt" },
		    { "g", "" },
		    { "z", "p2sr_viewsnap next" },
		    { "x", "p2sr_viewsnap reset" },
		    { "c", "" },
		    { "b", "p2sr_practice timescale" },
		    { "F7", "p2sr_trigger edit" },
		    { "F8", "p2sr_trigger zone" },
		    { "F9", "p2sr_practice load_bookmark" },
		    { "MOUSE3", "+zoom" },
		    { "MOUSE4", "+remote_view" },
		    { "MOUSE5", "p2sr_practice load_savestate" },
		};

		game_options::GameOptionsScreen& page = m_options.screen( );

		for( const auto& bind : binds )
			page.model( ).bind( settings::key_named( bind[ 0 ] ), bind[ 1 ] );

		// the jobs for a place, on their keys.
		const std::uint32_t ghost = m_actions.add( "Ghost on/off" );
		m_actions.add_step( ghost, { custom_actions::step_kind_t::setting, "ghost_enabled", "1" } );

		constexpr const char* keys[]{ "x", "c", "n", nullptr, "g" };

		for( std::size_t index = 0; index < m_actions.actions( ).size( ) && index < std::size( keys ); ++index ) {
			const std::uint32_t id = m_actions.actions( )[ index ].m_id;
			if( !keys[ index ] )
				continue;

			if( index != 2 )
				m_actions.set_condition( id, settings::only_in::challenge_mode );

			m_actions.add_key( id, settings::key_named( keys[ index ] ) );
		}

		if( !page.open( ) )
			return false;

		page.key_map( ).select_key( settings::key_named( "x" ) );

		return true;
	}

	// the last of Your keys' entries, the scroll wheel's remaps among them.
	bool SampleCustomActions::show_keys( ) {
		using game_options::GameOptionsModel;

		m_options.screen( ).show_map( false );

		GameOptionsModel& model = m_options.screen( ).model( );
		model.refresh( );

		std::size_t last = GameOptionsModel::key_base;
		while( model.bound_key( last + 1 ) )
			++last;

		return m_options.screen( ).reveal( game_options::GameOptionsScreen::key_section,
		                                   static_cast< std::int32_t >( last ) );
	}

	// the editor on the first action, its step search open, after a second game action was picked.
	void SampleCustomActions::show_editor( ) {
		m_page.edit( 0 );
		m_page.open_picker( );
		m_page.search( "a" );

		for( std::size_t index = 0; index < m_page.pick_count( ); ++index ) {
			if( m_page.picks( )[ index ].m_refused ) {
				m_page.pick( static_cast< std::size_t >( m_page.picks( )[ index ].m_index ) );
				break;
			}
		}
	}

	// the "Key does..." step: waiting for its key on the scrolling action, then (search) the search of what the
	// key does, after Mouse wheel up.
	bool SampleCustomActions::show_remap( bool search ) {
		// the other actions out of the way, so the editor fits the picture.
		for( std::uint32_t id = 1; id <= 3; ++id )
			m_actions.erase( id );

		m_page.refresh( );
		m_page.edit( 0 );
		m_page.open_picker( );
		m_page.search( "key" );

		// a remap step needs a key picked; a search looks for the second one.
		if( m_page.pick_count( ) == 0 || !m_page.pick( static_cast< std::size_t >( m_page.picks( )[ 0 ].m_index ) ) )
			return false;

		if( !search )
			return true;

		if( !m_page.remap_captured( settings::key_named( "MWHEELUP" ) ) )
			return false;

		m_page.search( "ju" );

		return true;
	}
}
