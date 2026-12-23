#include "sample_custom_actions.h"

#include "callback.h"
#include "game_options/game_options_screen.h"
#include "settings/settings_keys.h"

namespace p2sr::sandbox {
	SampleCustomActions::SampleCustomActions( Ui& ui, Config& config, settings::SettingsScreen& settings,
	                                          SampleGameOptions& options )
	    : m_ui( ui ), m_config( config ), m_settings( settings ), m_options( options ) {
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

		// a Settings row's key, for Your keys on Controls.
		m_options.add_bind( "g", "p2sr_setting_toggle fullgame_chapter_splits" );

		return added;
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
		if( !install_page( ) )
			return false;

		set_owners( );

		// Controls, scrolled to Your keys, the actions' keys among
		// them; keys_end at its last entries, the scroll wheel's remaps.
		if( state == "controls" || state == "keys" || state == "keys_end" )
			return show_controls( state == "keys_end" );

		m_page.refresh( );

		if( !m_page.open( ) )
			return false;

		if( state == "editor" )
			show_editor( );

		if( state == "remap_key" || state == "remap" )
			return show_remap( state == "remap" );

		return true;
	}

	// the page, over the sample's actions and binds.
	bool SampleCustomActions::install_page( ) {
		// the page over the sample actions, with the made-up keys.
		custom_actions::page_sources_t sources{ };
		sources.m_ui       = &m_ui;
		sources.m_settings = &m_settings;
		sources.m_actions  = &m_actions;
		sources.m_context  = this;
		sources.m_rows     = member_callback< &SampleCustomActions::step_rows >;
		sources.m_keys     = member_callback< &SampleCustomActions::key_labels >;
		sources.m_capture  = member_callback< &SampleCustomActions::capture_key >;
		sources.m_unbind   = member_callback< &SampleCustomActions::clear_key >;

		// the page reads them on install.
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

	bool SampleCustomActions::clear_key( const char* command ) {
		return m_options.screen( ).clear_setting_bind( command );
	}

	// Your keys' Go to opens a Settings row or an action here.
	void SampleCustomActions::set_owners( ) {
		game_options::owners_t owners{ };
		owners.m_setting = member_callback< &SampleCustomActions::setting_named >;
		owners.m_action  = member_callback< &SampleCustomActions::show_action >;
		owners.m_context = this;
		m_options.screen( ).set_owners( owners );
	}

	setting_id_t SampleCustomActions::setting_named( const char* name ) const {
		return m_config.find( name );
	}

	bool SampleCustomActions::show_action( std::uint32_t id ) {
		return m_page.show_action( id );
	}

	bool SampleCustomActions::show_controls( bool end ) {
		using game_options::GameOptionsModel;
		using game_options::page_t;

		// refresh first: the sections come from the model.
		game_options::GameOptionsScreen& options = m_options.screen( );
		GameOptionsModel&                model   = options.model( );
		model.refresh( );

		if( !options.open( page_t::controls ) )
			return false;

		const std::int32_t section = model.find_section( page_t::controls, GameOptionsModel::keys_section );

		if( !end )
			return options.select_section( section );

		// the last of Your keys' entries.
		std::size_t last = GameOptionsModel::key_base;

		while( model.bound_key( last + 1 ) )
			++last;

		return options.reveal( page_t::controls, section, static_cast< std::int32_t >( last ) );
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
