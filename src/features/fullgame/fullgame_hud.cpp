#include "fullgame_hud.h"

#include "display_format.h"
#include "text.h"
#include "ui_bind.h"

// the fullgame HUD element: registering it and pushing what changed.
namespace p2sr::fullgame {
	namespace {
		// its parts the HUD editor shows or hides, in the values after the common options. layouts save them
		// by id.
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

		// what the element's document reads.
		model_binder_t bind{ ui, m_model };
		bind.value( "category", m_category );
		bind.value( "time", m_time_parts.m_whole );
		bind.value( "time_fraction", m_time_parts.m_fraction );
		bind.value( "pb", m_pb );
		bind.value( "split", m_split );
		bind.value( "split_time", m_split_time );
		bind.value( "delta", m_delta );
		bind.value( "delta_ahead", m_delta_ahead );
		bind.value( "delta_behind", m_delta_behind );
		bind.value( "gold", m_gold );
		bind.value( "flash", m_flash );
		bind.value( "sum_of_best", m_sum_of_best );
		bind.value( "show_sum_of_best", m_show_sum_of_best );

		// the CM timer's corner, which the fullgame layout leaves to it. hidden in the layouts of the other
		// modes until the player shows it there.
		hud::hud_element_t element{ };
		element.m_id       = element_id;
		element.m_document = document;
		element.m_label    = "Full game timer";
		element.m_x        = 0.025f;
		element.m_y        = 0.044f;
		element.m_visible  = true;
		element.m_anchor   = hud::anchor_t::top_left;

		element.m_hidden_in = hud::layout_bit( hud::layout_id_t::challenge_mode ) |
		                      hud::layout_bit( hud::layout_id_t::practice );

		// its settings.
		element.m_options       = options;
		element.m_option_count  = option_count;
		element.m_apply         = member_callback< &FullgameHud::on_options >;
		element.m_apply_context = this;

		// all of it, or none.
		if( !bind.m_bound || !registry.add( element ) ) {
			remove( );
			return false;
		}

		m_registry = &registry;

		if( !events.add_listener< frame_event_t >( member_callback< &FullgameHud::on_frame >, this ) ) {
			remove( );
			return false;
		}

		// show the timer as it is now.
		m_events = &events;
		m_held   = -1;
		update( );

		return true;
	}

	void FullgameHud::remove( ) {
		// nothing calls or shows it any more.
		if( m_events )
			m_events->remove_listeners( this );

		if( m_registry )
			m_registry->remove_element( element_id );

		if( m_ui && m_model != invalid_model )
			m_ui->destroy_model( m_model );

		m_events   = nullptr;
		m_registry = nullptr;
		m_model    = invalid_model;
		m_ui       = nullptr;
		m_timer    = nullptr;

		// the next install pushes everything again.
		m_last_category = nullptr;
		m_last_ticks    = -1;
		m_last_splits   = no_splits;
		m_last_pb       = no_time;
		m_pb[ 0 ]       = '\0';
		m_flash         = false;
		m_clock         = 0.0;
	}

	void FullgameHud::on_options( const char*, const hud::option_values_t& values ) {
		// its own come after the common ones, in the order of options.
		const bool sum_of_best = values[ hud::common_option_count ] != 0;
		m_gold_flash           = values[ hud::common_option_count + 1 ] != 0;

		if( sum_of_best == m_show_sum_of_best )
			return;

		m_show_sum_of_best = sum_of_best;

		if( m_model != invalid_model )
			push( "show_sum_of_best" );
	}

	void FullgameHud::on_frame( const frame_event_t& event ) {
		update( event.m_frame_time, event.m_state->m_demo_playback );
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

		// the layouts show it; while the timer is off, or a demo plays that isn't a fullgame run's, it has nothing to
		// say. on a map that is no part of the category (single player's in coop) it would stand at zero.
		const Timer&       timer = *m_timer;
		const bool         says  = timer.enabled( ) && ( !playback || timer.watching( ) );
		const bool         shown = says && ( playback || timer.run_here( ) );
		const std::int32_t held  = shown ? 0 : 1;
		if( held != m_held && m_registry ) {
			m_registry->hold( element_id, held != 0 );
			m_held = held;
		}

		// the HUD editor shows a held one too, so its texts stay right.
		if( !says )
			return;

		// what changed since the last frame.
		if( &timer.category( ) != m_last_category ) {
			m_last_category = &timer.category( );
			copy_text( m_category, m_last_category->m_name );
			push( "category" );

			// the splits and the sum of best are read again: the new category's.
			m_last_splits = no_splits;
		}

		if( timer.ticks( ) != m_last_ticks ) {
			m_last_ticks = timer.ticks( );
			display::format_time( m_last_ticks, m_time, sizeof( m_time ), timer.interval_per_tick( ) );

			if( display::split_time( m_time, m_time_parts ) )
				push( "time" );

			push( "time_fraction" );
		}

		if( timer.split_count( ) != m_last_splits )
			show_splits( timer );

		if( timer.pb_ticks( ) != m_last_pb )
			show_pb( timer );
	}

	void FullgameHud::show_pb( const Timer& timer ) {
		m_last_pb = timer.pb_ticks( );
		m_pb[ 0 ] = '\0';

		if( m_last_pb != no_time )
			display::format_time( m_last_pb, m_pb, sizeof( m_pb ), timer.interval_per_tick( ) );

		push( "pb" );
	}

	void FullgameHud::show_splits( const Timer& timer ) {
		// a split just reached that set a gold lights its row up.
		const bool reached = m_last_splits != no_splits && timer.split_count( ) > m_last_splits;

		// nothing until there is a split.
		m_last_splits     = timer.split_count( );
		m_split[ 0 ]      = '\0';
		m_split_time[ 0 ] = '\0';
		m_delta[ 0 ]      = '\0';
		m_delta_ahead     = false;
		m_delta_behind    = false;
		m_gold            = false;
		m_flash           = false;

		if( m_last_splits > 0 ) {
			// the last one, and whether it is a gold.
			const timer::live_split_t& last = timer.splits( )[ m_last_splits - 1 ];
			copy_text( m_split, last.m_split.m_name );
			display::format_time( last.m_split.m_ticks, m_split_time, sizeof( m_split_time ),
			                      timer.interval_per_tick( ) );

			m_gold  = last.m_new_gold;
			m_flash = reached && m_gold && m_gold_flash;
			if( m_flash )
				m_flash_until = m_clock + hud::gold_flash_seconds;

			// how far from the PB it is, when the PB has this split.
			const std::int32_t ticks    = last.m_split.m_ticks;
			const std::int32_t pb_ticks = last.m_pb_delta == no_time ? no_time : ticks - last.m_pb_delta;
			std::int64_t       centiseconds{ };

			if( timer::delta_centiseconds( ticks, pb_ticks, centiseconds, timer.interval_per_tick( ) ) ) {
				timer::format_delta_centiseconds( centiseconds, m_delta, sizeof( m_delta ) );
				m_delta_ahead  = centiseconds < 0;
				m_delta_behind = centiseconds > 0;
			}
		}

		// the best the golds add up to.
		display::format_time( timer.sum_of_best( ), m_sum_of_best, sizeof( m_sum_of_best ),
		                      timer.interval_per_tick( ) );

		for( const char* name :
		     { "split", "split_time", "delta", "delta_ahead", "delta_behind", "gold", "flash", "sum_of_best" } )
			push( name );
	}
}
