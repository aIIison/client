#include "sample_custom_actions.h"

#include "game_options/game_options_screen.h"
#include "settings/settings_keys.h"

namespace p2sr::sandbox {
	SampleCustomActions::SampleCustomActions( Ui& ui, Config& config, settings::SettingsScreen& settings,
	                                          SampleGameOptions& options )
	    : m_ui( ui ), m_config( config ), m_settings( settings ), m_options( options ) {
	}

	bool SampleCustomActions::prepare( ) {
		using namespace custom_actions;

		if( !m_actions.install( m_config ) )
			return false;

		// a zoom while held, a crouch toggle and a quieter coop, the first two on keys.
		const std::uint32_t zoom   = m_actions.add( "Crouch zoom" );
		const std::uint32_t crouch = m_actions.add( "Crouch toggle" );
		const std::uint32_t quiet  = m_actions.add( "Quiet music" );
		const std::uint32_t scroll = m_actions.add( "Scroll jump" );
		const bool          added  = m_actions.set_mode( zoom, mode_t::hold ) &&
		                   m_actions.add_step( zoom, { step_kind_t::option, "cl_fov", "60" } ) &&
		                   m_actions.add_step( zoom, { step_kind_t::option, "sensitivity", "0.3" } ) &&
		                   m_actions.add_step( zoom, { step_kind_t::game_action, "+duck", "" } ) &&
		                   m_actions.set_mode( crouch, mode_t::toggle ) &&
		                   m_actions.add_step( crouch, { step_kind_t::game_action, "+duck", "" } ) &&
		                   m_actions.set_condition( quiet, settings::only_in::coop ) &&
		                   m_actions.add_step( quiet, { step_kind_t::option, "snd_musicvolume", "0" } ) &&
		                   m_actions.add_step( quiet, { step_kind_t::option, "volume", "20" } ) &&
		                   m_actions.set_mode( scroll, mode_t::hold ) &&
		                   m_actions.add_step( scroll, { step_kind_t::key_remap, "MWHEELUP", "+jump" } ) &&
		                   m_actions.add_step( scroll, { step_kind_t::key_remap, "MWHEELDOWN", "+duck" } );
		m_options.set_custom_actions( &m_actions );
		m_options.add_bind( "MOUSE4", action_bind( zoom ).c_str( ) );
		m_options.add_bind( "c", action_bind( crouch ).c_str( ) );

		// a Settings row's key, for Your keys on Controls (#1270).
		m_options.add_bind( "g", "p2sr_setting_toggle fullgame_chapter_splits" );
		return added;
	}

	bool SampleCustomActions::start( const std::string& state ) {
		using namespace custom_actions;
		game_options::GameOptionsScreen& options = m_options.screen( );

		page_sources_t sources{ };
		sources.m_ui       = &m_ui;
		sources.m_settings = &m_settings;
		sources.m_actions  = &m_actions;
		sources.m_context  = this;
		sources.m_rows     = []( void* context ) {
            auto&                           self  = *static_cast< SampleCustomActions* >( context );
            game_options::GameOptionsModel& model = self.m_options.screen( ).model( );
            model.refresh( );

            return step_rows( self.m_config, model );
		};

		sources.m_keys = []( void* context, const char* command ) {
			return static_cast< SampleCustomActions* >( context )->m_options.screen( ).model( ).key_labels_of(
			    command );
		};

		sources.m_capture = []( void* context, const char* command ) {
			return static_cast< SampleCustomActions* >( context )->m_options.screen( ).capture_setting_bind( command );
		};

		sources.m_unbind = []( void* context, const char* command ) {
			return static_cast< SampleCustomActions* >( context )->m_options.screen( ).clear_setting_bind( command );
		};

		if( !m_page.install( sources ) )
			return false;

		// Your keys' Go to opens a Settings row or an action here.
		game_options::owners_t owners{ };
		owners.m_setting = []( void* context, const char* name ) {
			return static_cast< SampleCustomActions* >( context )->m_config.find( name );
		};

		owners.m_action = []( void* context, std::uint32_t id ) {
			return static_cast< SampleCustomActions* >( context )->m_page.show_action( id );
		};

		owners.m_context = this;
		options.set_owners( owners );

		// Controls, scrolled to Your keys (#1270), the actions' keys among
		// them; keys_end at its last entries, the scroll wheel's remaps.
		if( state == "controls" || state == "keys" || state == "keys_end" ) {
			game_options::GameOptionsModel& model = options.model( );
			model.refresh( );

			if( !options.open( game_options::page_t::controls ) )
				return false;

			const std::int32_t section = model.find_section( game_options::page_t::controls,
			                                                 game_options::GameOptionsModel::keys_section );
			std::size_t        last    = game_options::GameOptionsModel::key_base;
			while( model.bound_key( last + 1 ) )
				++last;

			return state == "keys_end"
			           ? options.reveal( game_options::page_t::controls, section, static_cast< std::int32_t >( last ) )
			           : options.select_section( section );
		}

		m_page.refresh( );

		if( !m_page.open( ) )
			return false;

		// the editor on the first action, its step search open, after a
		// second game action was picked.
		if( state == "editor" ) {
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

		// the "Key does..." step: waiting for its key on the scrolling action,
		// then the search of what the key does, after Mouse wheel up.
		if( state == "remap_key" || state == "remap" ) {
			// the other actions out of the way, so the editor fits the picture.
			for( std::uint32_t id = 1; id <= 3; ++id )
				m_actions.erase( id );

			m_page.refresh( );
			m_page.edit( 0 );
			m_page.open_picker( );
			m_page.search( "key" );

			if( m_page.pick_count( ) == 0 ||
			    !m_page.pick( static_cast< std::size_t >( m_page.picks( )[ 0 ].m_index ) ) )
				return false;

			if( state == "remap" ) {
				if( !m_page.remap_captured( settings::key_named( "MWHEELUP" ) ) )
					return false;

				m_page.search( "ju" );
			}
		}

		return true;
	}
}
