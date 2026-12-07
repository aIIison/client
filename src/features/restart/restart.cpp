#include "restart/restart.h"

#include "coop_lobby/progress_reset.h"

#include <cmath>
#include <cstdio>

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

	reset_plan_t plan_reset( const game_state_t& state, const fullgame::category_t* category, const fullgame::start_choice_t* choice, bool practice ) noexcept {
		const bool guest = state.m_coop_role == coop_role_t::guest;
		// in practice the level restarts as a chamber does, whatever the
		// map (#832); the same commands restart a level out of challenge
		// mode (docs/re/restart.md).
		const bool level = state.m_map[ 0 ] && ( state.m_challenge_mode || practice );
		if( level || !category || !choice ) {
			if( !level )
				return { reset_kind_t::unavailable, nullptr, "[p2sr] restart: only in challenge mode, or any map in practice" };
			// the host's restart restarts both players, as the stock one does.
			if( guest )
				return { reset_kind_t::unavailable, nullptr, "[p2sr] restart: in coop only the host can restart" };
			return { reset_kind_t::chamber, state.m_coop_role == coop_role_t::host ? "mp_restart_level" : "restart_level", nullptr };
		}

		if( guest )
			return { reset_kind_t::unavailable, nullptr, "[p2sr] restart: the host resets the run for both of you" };
		if( category->m_session == fullgame::session_t::splitscreen )
			return { reset_kind_t::unavailable, nullptr, "[p2sr] restart: Solo Co-op runs can't start from the client yet" };

		const fullgame::start_plan_t plan = fullgame::start_plan( *category, *choice );
		if( plan.m_save )
			return { reset_kind_t::load_save, plan.m_save, nullptr };
		if( plan.m_session == fullgame::session_t::coop ) {
			if( state.m_coop_role != coop_role_t::host )
				return { reset_kind_t::unavailable, nullptr, "[p2sr] restart: a coop run restarts as the host, with your partner in the map" };
			return { reset_kind_t::coop_map, plan.m_map, nullptr };
		}
		return { reset_kind_t::start_map, plan.m_map, nullptr };
	}

	Restart::~Restart( ) {
		remove( );
	}

	bool Restart::install( const restart_sources_t& sources ) {
		if( m_installed || !sources.m_events || !sources.m_config || !sources.m_timer || !sources.m_state || !sources.m_run )
			return false;

		m_sources        = sources;
		Config& config   = *sources.m_config;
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
		const bool ok     = m_margin_setting != invalid_setting && events.add_listener< cm_timer_start_event_t >( &on_start, this ) && events.add_listener< frame_event_t >( &on_frame, this );
		m_installed       = true;
		if( !ok )
			remove( );
		return ok;
	}

	void Restart::remove( ) {
		if( !m_installed )
			return;
		m_sources.m_events->remove_listeners( this );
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

	reset_plan_t Restart::plan( ) const noexcept {
		if( !m_installed )
			return { reset_kind_t::unavailable, nullptr, "[p2sr] restart: not available" };
		const fullgame::Timer* fullgame = m_sources.m_fullgame;
		const bool             practice = m_sources.m_mode && m_sources.m_mode( m_sources.m_mode_context ) == run_mode_t::practice;
		return plan_reset( *m_sources.m_state, fullgame ? &fullgame->category( ) : nullptr, fullgame ? &fullgame->start_choice( ) : nullptr, practice );
	}

	bool Restart::request( ) {
		const reset_plan_t plan = this->plan( );
		switch( plan.m_kind ) {
		case reset_kind_t::chamber:
			return restart_chamber( plan.m_target );
		case reset_kind_t::unavailable:
			say_once( plan.m_why );
			return false;
		default:
			return reset_run( plan );
		}
	}

	bool Restart::restart_chamber( const char* command ) {
		m_said  = nullptr;
		m_armed = false;
		return m_sources.m_run( m_sources.m_run_context, command );
	}

	// the run ends as a reset first (its demos are filed as one, #394), then
	// the category starts again; its start rule begins the next run.
	bool Restart::reset_run( const reset_plan_t& plan ) {
		const reset_actions_t& actions = m_sources.m_reset;
		m_said                         = nullptr;
		m_sources.m_fullgame->reset_run( );

		if( plan.m_kind == reset_kind_t::load_save ) {
			if( actions.m_load && actions.m_load( actions.m_context, plan.m_target ) )
				return true;
			say_once( "[p2sr] restart: the run save isn't in the client's folder" );
			return false;
		}

		// the host's server resets every player in it, as the coop lobby's
		// reset does in a map (#399), then the course starts for both.
		if( plan.m_kind == reset_kind_t::coop_map ) {
			for( const char* command : coop_lobby::reset_progress_commands ) {
				if( !m_sources.m_run( m_sources.m_run_context, command ) ) {
					say_once( "[p2sr] restart: the game refused the progress reset" );
					return false;
				}
			}
		}
		if( actions.m_start && actions.m_start( actions.m_context, plan.m_target ) )
			return true;
		say_once( "[p2sr] restart: the run's first map couldn't start" );
		return false;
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

		// at most once per attempt; the next start arms it again. only ever
		// the chamber, never a fullgame reset.
		restart->m_armed        = false;
		const reset_plan_t plan = plan_reset( *restart->m_sources.m_state, nullptr, nullptr );
		if( plan.m_kind == reset_kind_t::chamber && restart->restart_chamber( plan.m_target ) )
			++restart->m_auto_restarts;
	}
}
