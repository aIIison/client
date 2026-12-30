#include "remote_view.h"

#include "challenge_mode/cm_model.h"
#include "client.h"
#include "find_or_add.h"
#include "report.h"

#include <cstdio>

// keeps the coop partner's view open while a coop map is played.
namespace p2sr::coop {
	RemoteView::RemoteView( ) : SelfAdding{ "coop_partner_view", stage_t::run } {
	}

	RemoteView::~RemoteView( ) {
		remove( );
	}

	// held through the console, and let go of while a demo plays.
	void RemoteView::install( ) {
		remote_view_sources_t sources{ };
		sources.m_events  = &events( );
		sources.m_config  = &config( );
		sources.m_state   = &client( ).game_state( );
		sources.m_run     = member_callback< &Client::run_command >;
		sources.m_context = &client( );

		if( !install( sources ) )
			fail( "its setting or listeners couldn't be added" );
	}

	bool RemoteView::install( const remote_view_sources_t& sources ) {
		remove( );
		if( !sources.m_events || !sources.m_config || !sources.m_state || !sources.m_run )
			return false;

		m_sources = sources;

		// the row.
		setting_info_t info{ };
		info.m_name        = setting;
		info.m_owner       = "client";
		info.m_section     = "Coop";
		info.m_label       = "Always show partner's view";
		info.m_description = "Keeps the view open, as if you held the Remote view key.";
		info.m_type        = setting_type_t::toggle;
		info.m_maximum     = 1.0;
		m_setting          = find_or_add( *sources.m_config, info );

		// on from here, or not at all.
		m_installed = m_setting != invalid_setting && listen_to_all( );
		if( !m_installed ) {
			remove( );
			return false;
		}

		return true;
	}

	bool RemoteView::listen_to_all( ) {
		Events& events = *m_sources.m_events;
		return m_sources.m_config->add_listener( member_callback< &RemoteView::on_setting >, this ) &&
		       events.add_listener< map_loaded_event_t >( member_callback< &RemoteView::on_map_loaded >, this ) &&
		       events.add_listener< level_start_event_t >( member_callback< &RemoteView::on_level_start >, this ) &&
		       events.add_listener< player_spawn_event_t >( member_callback< &RemoteView::on_spawn >, this ) &&
		       events.add_listener< restart_event_t >( member_callback< &RemoteView::on_restart >, this ) &&
		       events.add_listener< level_end_event_t >( member_callback< &RemoteView::on_level_end >, this );
	}

	void RemoteView::remove( ) {
		// let go of the view first.
		if( m_held && m_sources.m_run )
			m_sources.m_run( m_sources.m_context, release_command );

		if( m_sources.m_events )
			m_sources.m_events->remove_listeners( this );
		if( m_sources.m_config )
			m_sources.m_config->remove_listener( member_callback< &RemoteView::on_setting >, this );

		m_sources   = { };
		m_setting   = invalid_setting;
		m_installed = false;
		m_coop_map  = false;
		m_held      = false;
	}

	bool RemoteView::wanted( ) const noexcept {
		return m_installed && m_sources.m_config->toggle( m_setting );
	}

	void RemoteView::reapply( ) {
		// the release freed the client's key place too.
		m_held = false;
		update( false );
	}

	void RemoteView::savestate_done( bool load, bool worked ) {
		if( load && worked )
			reapply( );
	}

	void RemoteView::update( bool again ) {
		if( !m_installed )
			return;

		// should it be held here? never while a demo plays back.
		const bool hold = wanted( ) && m_coop_map && !m_sources.m_state->m_demo_playback;
		if( hold && ( again || !m_held ) )
			m_held = m_sources.m_run( m_sources.m_context, hold_command );
		else if( !hold && m_held ) {
			m_sources.m_run( m_sources.m_context, release_command );
			m_held = false;
		}
	}

	std::string RemoteView::status( ) const {
		if( !m_installed )
			return "coop partner view: not installed";

		const game_state_t& state   = *m_sources.m_state;
		const int           player  = ( state.m_player.m_buttons & sdk::IN_REMOTE_VIEW ) ? 1 : 0;
		const int           partner = ( state.m_partner.m_buttons & sdk::IN_REMOTE_VIEW ) ? 1 : 0;

		char line[ 120 ];
		std::snprintf( line, sizeof( line ), "coop partner view: %s, %s; remote view in the players' commands: %d %d",
		               wanted( ) ? "on" : "off", m_held ? "held" : "not held", player, partner );

		return line;
	}

	void RemoteView::report( Report& report ) const {
		const char* word = wanted( ) ? "ready" : "off";

		if( m_held )
			word = "held";

		report.state( "coop_remote_view", word );
	}

	void RemoteView::on_setting( setting_id_t changed ) {
		if( changed == m_setting )
			update( false );
	}

	void RemoteView::on_map_loaded( const map_loaded_event_t& event ) {
		m_coop_map = cm::coop_map( event.m_map );
		update( true );
	}

	// an instant restart loads no map.
	void RemoteView::on_level_start( const level_start_event_t& event ) {
		m_coop_map = cm::coop_map( event.m_map );
		update( true );
	}

	void RemoteView::on_spawn( const player_spawn_event_t& ) {
		update( true );
	}

	void RemoteView::on_restart( const restart_event_t& ) {
		update( true );
	}

	// out of the level the view has nothing to show; the next map decides.
	void RemoteView::on_level_end( const level_end_event_t& ) {
		m_coop_map = false;
		update( false );
	}
}
