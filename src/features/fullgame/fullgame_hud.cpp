#include "fullgame_hud.h"

#include "text.h"

#include <string>

namespace p2sr::fullgame {
	FullgameHud::~FullgameHud( ) {
		remove( );
	}

	bool FullgameHud::install( Ui& ui, Config* config, Events& events, hud::HudRegistry& registry, const Timer& timer ) {
		remove( );
		m_ui     = &ui;
		m_config = config;
		m_timer  = &timer;

		m_model = ui.create_model( model_name );
		if( m_model == invalid_model )
			return false;

		const bool bound = ui.bind_text( m_model, "category", m_category, sizeof( m_category ) ) && ui.bind_text( m_model, "time", m_time, sizeof( m_time ) ) &&
		                   ui.bind_text( m_model, "split", m_split, sizeof( m_split ) ) && ui.bind_text( m_model, "delta", m_delta, sizeof( m_delta ) ) &&
		                   ui.bind_toggle( m_model, "delta_ahead", &m_delta_ahead ) && ui.bind_toggle( m_model, "delta_behind", &m_delta_behind );
		// below the CM timer's place, which shows outside challenge mode too.
		if( !bound || !registry.add( { element_id, document, "Fullgame timer", 0.025f, 0.3f, true } ) ) {
			remove( );
			return false;
		}
		m_registry = &registry;

		if( !events.add_listener< frame_event_t >(
		        []( void* context, const frame_event_t& ) {
			        static_cast< FullgameHud* >( context )->update( );
		        },
		        this ) ) {
			remove( );
			return false;
		}
		m_events = &events;

		// the registry applies the visibility setting; this element also
		// hides in challenge mode, so it applies itself again after that.
		if( config ) {
			m_visible   = config->find( ( std::string{ "hud_" } + element_id + "_visible" ).c_str( ) );
			m_listening = config->add_listener( &on_setting, this );
		}
		m_shown = -1;
		update( );
		return true;
	}

	void FullgameHud::remove( ) {
		if( m_events )
			m_events->remove_listeners( this );
		if( m_listening && m_config )
			m_config->remove_listener( &on_setting, this );
		if( m_registry )
			m_registry->remove_element( element_id );
		if( m_ui && m_model != invalid_model )
			m_ui->destroy_model( m_model );
		m_events        = nullptr;
		m_listening     = false;
		m_registry      = nullptr;
		m_model         = invalid_model;
		m_ui            = nullptr;
		m_config        = nullptr;
		m_timer         = nullptr;
		m_last_category = nullptr;
		m_last_ticks    = -1;
		m_last_splits   = static_cast< std::size_t >( -1 );
	}

	void FullgameHud::on_setting( void* context, setting_id_t setting ) {
		auto* hud = static_cast< FullgameHud* >( context );
		if( setting == hud->m_visible )
			hud->m_shown = -1;
	}

	void FullgameHud::push( const char* name ) {
		m_ui->dirty( m_model, name );
	}

	void FullgameHud::update( ) {
		if( !m_ui || !m_timer )
			return;

		const Timer& timer   = *m_timer;
		const bool   wanted  = !m_config || m_visible == invalid_setting || m_config->toggle( m_visible );
		const bool   visible = wanted && timer.enabled( ) && !timer.challenge_mode( );
		if( m_shown != ( visible ? 1 : 0 ) ) {
			m_ui->set_hud_element_visible( element_id, visible );
			m_shown = visible ? 1 : 0;
		}
		if( !visible )
			return;

		if( &timer.category( ) != m_last_category ) {
			m_last_category = &timer.category( );
			copy_text( m_category, m_last_category->m_name );
			push( "category" );
		}
		if( timer.ticks( ) != m_last_ticks ) {
			m_last_ticks = timer.ticks( );
			timer::format_time( m_last_ticks, m_time, sizeof( m_time ), timer.interval_per_tick( ) );
			push( "time" );
		}
		if( timer.split_count( ) != m_last_splits ) {
			m_last_splits = timer.split_count( );
			m_delta[ 0 ]  = '\0';
			m_split[ 0 ]  = '\0';
			m_delta_ahead = m_delta_behind = false;
			if( m_last_splits > 0 ) {
				const timer::live_split_t& last = timer.splits( )[ m_last_splits - 1 ];
				copy_text( m_split, last.m_split.m_name );
				std::int64_t centiseconds{ };
				if( timer::delta_centiseconds( last.m_split.m_ticks, last.m_pb_delta == no_time ? no_time : last.m_split.m_ticks - last.m_pb_delta, centiseconds,
				                               timer.interval_per_tick( ) ) ) {
					timer::format_delta_centiseconds( centiseconds, m_delta, sizeof( m_delta ) );
					m_delta_ahead  = centiseconds < 0;
					m_delta_behind = centiseconds > 0;
				}
			}
			for( const char* name : { "split", "delta", "delta_ahead", "delta_behind" } )
				push( name );
		}
	}
}
