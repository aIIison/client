#include "restart/restart.h"

#include <cmath>

namespace p2sr::restart {
	bool behind_pace( std::int32_t ticks, std::int32_t pb_ticks, const timer::live_split_t* splits, std::size_t split_count, std::int32_t margin_ticks ) noexcept {
		if( pb_ticks == no_time || pb_ticks < 0 )
			return false;
		if( ticks > pb_ticks + margin_ticks )
			return true;

		for( std::size_t index = 0; splits && index < split_count; ++index ) {
			const std::int32_t delta = splits[ index ].m_pb_delta;
			if( delta != no_time && delta > margin_ticks )
				return true;
		}
		return false;
	}

	std::int32_t margin_ticks( float seconds, float interval_per_tick ) noexcept {
		if( !std::isfinite( seconds ) || seconds <= 0.0f || !std::isfinite( interval_per_tick ) || interval_per_tick <= 0.0f )
			return 0;
		return static_cast< std::int32_t >( std::lround( seconds / interval_per_tick ) );
	}

	Restart::~Restart( ) {
		remove( );
	}

	bool Restart::install( const restart_sources_t& sources ) {
		if( m_installed || !sources.m_events || !sources.m_config || !sources.m_timer || !sources.m_state || !sources.m_run )
			return false;

		m_sources      = sources;
		Config& config = *sources.m_config;
		m_key_setting  = config.find( restart_key_setting );
		if( m_key_setting == invalid_setting ) {
			setting_info_t key{ };
			key.m_name        = restart_key_setting;
			key.m_owner       = "client";
			key.m_section     = "Challenge mode";
			key.m_label       = "Restart";
			key.m_description = "Restart the challenge mode chamber the way the game's own Restart does.";
			key.m_type        = setting_type_t::key;
			key.m_default     = default_restart_key;
			m_key_setting     = config.add( key );
		}
		m_margin_setting = config.find( margin_setting );
		if( m_margin_setting == invalid_setting ) {
			setting_info_t margin{ };
			margin.m_name        = margin_setting;
			margin.m_owner       = "client";
			margin.m_section     = "Challenge mode";
			margin.m_label       = "Auto-restart margin";
			margin.m_description = "With auto-restart on, restart once you are this many seconds behind your PB.";
			margin.m_type        = setting_type_t::decimal;
			margin.m_default     = default_margin_seconds;
			margin.m_minimum     = 0.0;
			margin.m_maximum     = 60.0;
			m_margin_setting     = config.add( margin );
		}

		Events&    events = *sources.m_events;
		const bool ok     = m_key_setting != invalid_setting && m_margin_setting != invalid_setting && events.add_listener< cm_timer_start_event_t >( &on_start, this ) &&
		                events.add_listener< frame_event_t >( &on_frame, this ) && ( !sources.m_hotkeys || sources.m_hotkeys->bind( m_key_setting, &on_key, this ) );
		m_installed = true;
		if( !ok )
			remove( );
		return ok;
	}

	void Restart::remove( ) {
		if( !m_installed )
			return;
		m_sources.m_events->remove_listeners( this );
		if( m_sources.m_hotkeys )
			m_sources.m_hotkeys->unbind( this );
		m_installed = false;
		m_armed     = false;
	}

	void Restart::say_once( const char* why ) {
		if( m_said == why )
			return;
		m_said = why;
		if( m_sources.m_print )
			m_sources.m_print( m_sources.m_print_context, why );
	}

	bool Restart::request( ) {
		const game_state_t& state = *m_sources.m_state;
		if( !state.m_map[ 0 ] || !state.m_challenge_mode ) {
			say_once( "[p2sr] restart: only in challenge mode" );
			return false;
		}
		// the host's restart restarts both players, as the stock one does.
		if( state.m_coop_role == coop_role_t::guest ) {
			say_once( "[p2sr] restart: in coop only the host can restart" );
			return false;
		}

		m_said  = nullptr;
		m_armed = false;
		return m_sources.m_run( m_sources.m_run_context, state.m_coop_role == coop_role_t::host ? "mp_restart_level" : "restart_level" );
	}

	void Restart::on_key( void* context ) {
		static_cast< Restart* >( context )->request( );
	}

	// an attempt starts: the comparison is read once, here.
	void Restart::on_start( void* context, const cm_timer_start_event_t& ) {
		static_cast< Restart* >( context )->arm( );
	}

	void Restart::arm( ) {
		// the timer's listener ran first and loaded the PB.
		const timer::Timer& timer = *m_sources.m_timer;
		m_seen_splits             = 0;
		m_armed                   = false;
		if( timer.state( ) != timer::timer_state_t::running || timer.pb_ticks( ) == no_time )
			return;

		m_margin   = margin_ticks( m_sources.m_config->decimal( m_margin_setting ), timer.interval_per_tick( ) );
		m_deadline = timer.pb_ticks( ) + m_margin;
		m_armed    = true;
	}

	// off: one branch. on: one comparison a frame, plus the new split when one came.
	void Restart::on_frame( void* context, const frame_event_t& ) {
		auto* restart = static_cast< Restart* >( context );
		if( !restart->m_auto.load( std::memory_order_relaxed ) || !restart->m_armed )
			return;

		const timer::Timer& timer = *restart->m_sources.m_timer;
		if( timer.state( ) != timer::timer_state_t::running ) {
			restart->m_armed = false;
			return;
		}
		bool behind = timer.ticks( ) > restart->m_deadline;
		if( !behind && timer.split_count( ) != restart->m_seen_splits ) {
			behind                 = behind_pace( timer.ticks( ), timer.pb_ticks( ), timer.splits( ), timer.split_count( ), restart->m_margin );
			restart->m_seen_splits = timer.split_count( );
		}
		if( !behind )
			return;

		// at most once per attempt; the next start arms it again.
		restart->m_armed = false;
		if( restart->request( ) )
			++restart->m_auto_restarts;
	}
}
