#include "fullgame_hud.h"

#include "display_format.h"
#include "text.h"

namespace p2sr::fullgame {
	namespace {
		// its parts the HUD editor shows or hides, in the values
		// after the common options. layouts save them by id, so the time
		// save's, gone with its column, is skipped as it loads.
		constexpr hud::option_t options[]{
		    { "sum_of_best", "Sum of best", hud::option_type_t::toggle, 1, 0, 1, 0, nullptr, 0, nullptr, nullptr },
		    { "gold_flash", "Gold highlight", hud::option_type_t::toggle, 1, 0, 1, 0, nullptr, 0, nullptr, nullptr },
		};
		constexpr std::size_t option_count{ sizeof( options ) / sizeof( options[ 0 ] ) };
	}

	FullgameHud::~FullgameHud( ) {
		remove( );
	}

	bool FullgameHud::install( Ui& ui, Events& events, hud::HudRegistry& registry, const Timer& timer ) {
		remove( );
		m_ui    = &ui;
		m_timer = &timer;

		m_model = ui.create_model( model_name );
		if( m_model == invalid_model )
			return false;

		const bool bound = ui.bind_text( m_model, "category", m_category, sizeof( m_category ) ) &&
		                   ui.bind_text( m_model, "time", m_time, sizeof( m_time ) ) &&
		                   ui.bind_text( m_model, "split", m_split, sizeof( m_split ) ) &&
		                   ui.bind_text( m_model, "delta", m_delta, sizeof( m_delta ) ) &&
		                   ui.bind_toggle( m_model, "delta_ahead", &m_delta_ahead ) &&
		                   ui.bind_toggle( m_model, "delta_behind", &m_delta_behind ) &&
		                   ui.bind_toggle( m_model, "gold", &m_gold ) && ui.bind_toggle( m_model, "flash", &m_flash ) &&
		                   ui.bind_text( m_model, "sum_of_best", m_sum_of_best, sizeof( m_sum_of_best ) ) &&
		                   ui.bind_toggle( m_model, "show_sum_of_best", &m_show_sum_of_best );
		// the CM timer's corner, which the fullgame layout leaves to it.
		const hud::hud_element_t element{ element_id,
		                                  document,
		                                  "Fullgame timer",
		                                  0.025f,
		                                  0.044f,
		                                  true,
		                                  hud::anchor_t::top_left,
		                                  hud::layout_bit( hud::layout_id_t::challenge_mode ) |
		                                      hud::layout_bit( hud::layout_id_t::practice ),
		                                  options,
		                                  option_count,
		                                  &on_options,
		                                  this };
		if( !bound || !registry.add( element ) ) {
			remove( );
			return false;
		}
		m_registry = &registry;

		if( !events.add_listener< frame_event_t >(
		        []( void* context, const frame_event_t& event ) {
			        static_cast< FullgameHud* >( context )->update( event.m_frame_time,
			                                                        event.m_state->m_demo_playback );
		        },
		        this ) ) {
			remove( );
			return false;
		}
		m_events = &events;
		m_held   = -1;
		update( );
		return true;
	}

	void FullgameHud::remove( ) {
		if( m_events )
			m_events->remove_listeners( this );
		if( m_registry )
			m_registry->remove_element( element_id );
		if( m_ui && m_model != invalid_model )
			m_ui->destroy_model( m_model );
		m_events        = nullptr;
		m_registry      = nullptr;
		m_model         = invalid_model;
		m_ui            = nullptr;
		m_timer         = nullptr;
		m_last_category = nullptr;
		m_last_ticks    = -1;
		m_last_splits   = static_cast< std::size_t >( -1 );
		m_flash         = false;
		m_clock         = 0.0;
	}

	void FullgameHud::on_options( void* context, const char*, const hud::option_values_t& values ) {
		auto*      hud         = static_cast< FullgameHud* >( context );
		const bool sum_of_best = values[ hud::common_option_count ] != 0;
		hud->m_gold_flash      = values[ hud::common_option_count + 1 ] != 0;
		if( sum_of_best != hud->m_show_sum_of_best ) {
			hud->m_show_sum_of_best = sum_of_best;
			if( hud->m_model != invalid_model )
				hud->push( "show_sum_of_best" );
		}
	}

	void FullgameHud::push( const char* name ) {
		m_ui->dirty( m_model, name );
	}

	void FullgameHud::update( float frame_time, bool playback ) {
		if( !m_ui || !m_timer )
			return;

		// the gold highlight ends with its animation; still, this is one branch.
		m_clock += frame_time > 0.0f ? frame_time : 0.0f;
		if( m_flash && m_clock >= m_flash_until ) {
			m_flash = false;
			push( "flash" );
		}

		// the layouts show it; while the timer is off, or a demo plays that
		// isn't a fullgame run's, it has nothing to show.
		const Timer&       timer = *m_timer;
		const std::int32_t held  = timer.enabled( ) && ( !playback || timer.watching( ) ) ? 0 : 1;
		if( held != m_held && m_registry ) {
			m_registry->hold( element_id, held != 0 );
			m_held = held;
		}
		if( held )
			return;

		if( &timer.category( ) != m_last_category ) {
			m_last_category = &timer.category( );
			copy_text( m_category, m_last_category->m_name );
			push( "category" );
			// the splits and the sum of best are read again: the new category's.
			m_last_splits = static_cast< std::size_t >( -1 );
		}
		if( timer.ticks( ) != m_last_ticks ) {
			m_last_ticks = timer.ticks( );
			timer::format_time( m_last_ticks, m_time, sizeof( m_time ), timer.interval_per_tick( ) );
			push( "time" );
		}
		if( timer.split_count( ) != m_last_splits ) {
			// a split just reached that set a gold lights its row up.
			const bool reached = m_last_splits != static_cast< std::size_t >( -1 ) &&
			                     timer.split_count( ) > m_last_splits;
			m_last_splits = timer.split_count( );
			m_delta[ 0 ]  = '\0';
			m_split[ 0 ]  = '\0';
			m_delta_ahead = m_delta_behind = m_gold = false;
			m_flash                                 = false;
			if( m_last_splits > 0 ) {
				const timer::live_split_t& last = timer.splits( )[ m_last_splits - 1 ];
				copy_text( m_split, last.m_split.m_name );
				m_gold  = last.m_new_gold;
				m_flash = reached && m_gold && m_gold_flash;
				if( m_flash )
					m_flash_until = m_clock + hud::gold_flash_seconds;
				std::int64_t centiseconds{ };
				if( timer::delta_centiseconds( last.m_split.m_ticks,
				                               last.m_pb_delta == no_time ? no_time
				                                                          : last.m_split.m_ticks - last.m_pb_delta,
				                               centiseconds, timer.interval_per_tick( ) ) ) {
					timer::format_delta_centiseconds( centiseconds, m_delta, sizeof( m_delta ) );
					m_delta_ahead  = centiseconds < 0;
					m_delta_behind = centiseconds > 0;
				}
			}
			display::format_time( timer.sum_of_best( ), m_sum_of_best, sizeof( m_sum_of_best ),
			                      timer.interval_per_tick( ) );
			for( const char* name :
			     { "split", "delta", "delta_ahead", "delta_behind", "gold", "flash", "sum_of_best" } )
				push( name );
		}
	}
}
