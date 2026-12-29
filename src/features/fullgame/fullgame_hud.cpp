#include "fullgame_hud.h"

#include "client.h"
#include "client/run_part.h"
#include "hud/hud_timer.h"
#include "text.h"

namespace p2sr::fullgame {
	FullgameHud::FullgameHud( ) : HudElement{ "fullgame", "Full game timer" } {
		// the challenge mode timer's corner, which the fullgame layout leaves to it.
		place( hud::anchor_t::top_left, 0.025f, 0.044f );
		hidden_in( hud::layout_id_t::challenge_mode );
		hidden_in( hud::layout_id_t::practice );

		option( hud::on( "sum_of_best", "Sum of best" ) );
		option( hud::on( "gold_flash", "Gold highlight" ), m_gold_flash );

		value( "category", m_category );
		value( "time", m_time_parts.m_whole );
		value( "time_fraction", m_time_parts.m_fraction );
		value( "pb", m_pb );
		value( "split", m_split );
		value( "split_time", m_split_time );
		value( "delta", m_delta );
		value( "delta_ahead", m_delta_ahead );
		value( "delta_behind", m_delta_behind );
		value( "gold", m_gold );
		value( "flash", m_flash );
		value( "sum_of_best", m_sum_of_best );
	}

	void FullgameHud::install( ) {
		if( client( ).feature_available( feature_t::autosplitter ) )
			HudElement::install( );
	}

	const Timer& FullgameHud::timer( ) const noexcept {
		return client( ).run( ).m_fullgame;
	}

	// while the timer is off, or a demo plays that isn't a fullgame run's, it has nothing to say. on a map that is no
	// part of the category (single player's in coop) it would stand at zero.
	bool FullgameHud::held( const hud::hud_frame_t& frame ) const {
		if( !timer( ).enabled( ) )
			return true;

		return frame.m_state.m_demo_playback ? !timer( ).watching( ) : !timer( ).run_here( );
	}

	void FullgameHud::update( const hud::hud_frame_t& frame ) {
		// the gold highlight ends with its animation.
		if( m_flash && frame.m_clock >= m_flash_until )
			m_flash = false;

		// another category has its own splits and sum of best.
		if( &timer( ).category( ) != m_shown_category ) {
			m_shown_category = &timer( ).category( );
			m_shown_splits   = no_splits;
			copy_text( m_category, m_shown_category->m_name );
		}

		if( fresh( ) || timer( ).ticks( ) != m_shown_ticks ) {
			m_shown_ticks = timer( ).ticks( );
			display::format_time( m_shown_ticks, m_time, sizeof( m_time ), timer( ).interval_per_tick( ) );
			display::split_time( m_time, m_time_parts );
		}

		if( fresh( ) || timer( ).split_count( ) != m_shown_splits )
			show_splits( frame.m_clock );

		if( fresh( ) || timer( ).pb_ticks( ) != m_shown_pb )
			show_pb( );
	}

	void FullgameHud::show_pb( ) {
		m_shown_pb = timer( ).pb_ticks( );
		m_pb[ 0 ]  = '\0';

		if( m_shown_pb != no_time )
			display::format_time( m_shown_pb, m_pb, sizeof( m_pb ), timer( ).interval_per_tick( ) );
	}

	void FullgameHud::show_splits( double now ) {
		const std::size_t before = m_shown_splits;
		m_shown_splits           = timer( ).split_count( );
		show_last_split( );

		// a split reached since the last time, mostly while the next map loaded, lights its row up when it set a gold.
		if( m_shown_splits != before ) {
			const bool reached = before != no_splits && m_shown_splits > before;

			m_flash       = reached && m_gold && m_gold_flash;
			m_flash_until = now + hud::gold_flash_seconds;
		}

		// the best the golds add up to.
		display::format_time( timer( ).sum_of_best( ), m_sum_of_best, sizeof( m_sum_of_best ),
		                      timer( ).interval_per_tick( ) );
	}

	void FullgameHud::show_last_split( ) {
		// nothing until there is a split.
		m_split[ 0 ]      = '\0';
		m_split_time[ 0 ] = '\0';
		m_delta[ 0 ]      = '\0';
		m_delta_ahead     = false;
		m_delta_behind    = false;
		m_gold            = false;

		if( m_shown_splits == 0 )
			return;

		// the last one, and whether it is a gold.
		const timer::live_split_t& last     = timer( ).splits( )[ m_shown_splits - 1 ];
		const float                interval = timer( ).interval_per_tick( );
		const std::int32_t         ticks    = last.m_split.m_ticks;

		copy_text( m_split, last.m_split.m_name );
		display::format_time( ticks, m_split_time, sizeof( m_split_time ), interval );
		m_gold = last.m_new_gold;

		// how far from the PB it is, when the PB has this split.
		const std::int32_t pb_ticks = last.m_pb_delta == no_time ? no_time : ticks - last.m_pb_delta;
		std::int64_t       centiseconds{ };

		if( timer::delta_centiseconds( ticks, pb_ticks, centiseconds, interval ) ) {
			timer::format_delta_centiseconds( centiseconds, m_delta, sizeof( m_delta ) );
			m_delta_ahead  = centiseconds < 0;
			m_delta_behind = centiseconds > 0;
		}
	}
}
