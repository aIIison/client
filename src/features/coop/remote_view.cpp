#include "remote_view.h"

#include "challenge_mode/cm_model.h"

#include <cstdio>

namespace p2sr::coop {
	RemoteView::~RemoteView( ) {
		remove( );
	}

	bool RemoteView::install( const remote_view_sources_t& sources ) {
		remove( );
		if( !sources.m_events || !sources.m_config || !sources.m_run || !sources.m_demo )
			return false;

		m_sources = sources;
		Config& config{ *sources.m_config };
		m_setting = config.find( setting );
		if( m_setting == invalid_setting )
			m_setting = config.add( { setting, "client", "Coop", "Always show partner's view",
			                          "Keeps your coop partner's view open the whole time, as if you held the Remote "
			                          "view key; that key still works as usual.",
			                          setting_type_t::toggle, 0.0, 0.0, 1.0, nullptr } );

		Events&    events = *sources.m_events;
		const bool ok     = m_setting != invalid_setting && config.add_listener( &on_setting, this ) &&
		                events.add_listener< map_loaded_event_t >( &on_map_loaded, this ) &&
		                events.add_listener< level_start_event_t >( &on_level_start, this ) &&
		                events.add_listener< player_spawn_event_t >( &on_spawn, this ) &&
		                events.add_listener< restart_event_t >( &on_restart, this ) &&
		                events.add_listener< level_end_event_t >( &on_level_end, this );
		m_installed = ok;
		if( !ok )
			remove( );
		return ok;
	}

	void RemoteView::remove( ) {
		if( m_held && m_sources.m_run )
			m_sources.m_run( m_sources.m_context, release_command );
		if( m_sources.m_events )
			m_sources.m_events->remove_listeners( this );
		if( m_sources.m_config )
			m_sources.m_config->remove_listener( &on_setting, this );
		m_sources   = { };
		m_setting   = invalid_setting;
		m_installed = m_coop_map = m_held = false;
	}

	bool RemoteView::wanted( ) const noexcept {
		return m_installed && m_sources.m_config->toggle( m_setting );
	}

	void RemoteView::reapply( ) {
		// the release freed the client's key place too.
		m_held = false;
		update( false );
	}

	void RemoteView::savestate_done( bool load, bool ok ) {
		if( load && ok )
			reapply( );
	}

	void RemoteView::update( bool again ) {
		if( !m_installed )
			return;

		const bool hold = wanted( ) && m_coop_map && !m_sources.m_demo( m_sources.m_context );
		if( hold && ( again || !m_held ) )
			m_held = m_sources.m_run( m_sources.m_context, hold_command );
		else if( !hold && m_held ) {
			m_sources.m_run( m_sources.m_context, release_command );
			m_held = false;
		}
	}

	void RemoteView::status( std::uint32_t player_buttons, std::uint32_t partner_buttons, char* out,
	                         std::size_t size ) const {
		if( !out || !size )
			return;
		if( !m_installed ) {
			std::snprintf( out, size, "not installed" );
			return;
		}

		std::snprintf( out, size, "%s, %s; remote view in the players' commands: %d %d", wanted( ) ? "on" : "off",
		               m_held ? "held" : "not held", ( player_buttons & button_remote_view ) ? 1 : 0,
		               ( partner_buttons & button_remote_view ) ? 1 : 0 );
	}

	void RemoteView::on_setting( void* context, setting_id_t changed ) {
		auto& view = *static_cast< RemoteView* >( context );
		if( changed == view.m_setting )
			view.update( false );
	}

	void RemoteView::on_map_loaded( void* context, const map_loaded_event_t& event ) {
		auto& view      = *static_cast< RemoteView* >( context );
		view.m_coop_map = cm::coop_map( event.m_map );
		view.update( true );
	}

	void RemoteView::on_level_start( void* context, const level_start_event_t& ) {
		static_cast< RemoteView* >( context )->update( true );
	}

	void RemoteView::on_spawn( void* context, const player_spawn_event_t& ) {
		static_cast< RemoteView* >( context )->update( true );
	}

	void RemoteView::on_restart( void* context, const restart_event_t& ) {
		static_cast< RemoteView* >( context )->update( true );
	}

	// out of the level the view has nothing to show; the next map decides.
	void RemoteView::on_level_end( void* context, const level_end_event_t& ) {
		auto& view      = *static_cast< RemoteView* >( context );
		view.m_coop_map = false;
		view.update( false );
	}
}
