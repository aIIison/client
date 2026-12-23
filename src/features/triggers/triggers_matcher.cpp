#include "triggers.h"

#include "text.h"

#include <cstdio>
#include <cstring>

namespace p2sr::triggers {
	listener_t timer_listener( timer::Timer& timer ) noexcept {
		listener_t listener{ };
		listener.m_context = &timer;
		listener.m_split   = []( void* context, const char* name, std::int32_t tick ) {
            static_cast< timer::Timer* >( context )->split( name, tick );
		};

		return listener;
	}

	Matcher::~Matcher( ) {
		remove( );
	}

	bool Matcher::install( Events& events, const listener_t& listener ) {
		remove( );
		m_events   = &events;
		m_listener = listener;

		const bool added = events.add_listener< level_start_event_t >( &on_level_start_event, this ) &&
		                   events.add_listener< level_end_event_t >( &on_level_end_event, this ) &&
		                   events.add_listener< portal_placed_event_t >( &on_portal_event, this ) &&
		                   events.add_listener< cm_flags_event_t >( &on_flags_event, this ) &&
		                   events.add_listener< frame_event_t >( &on_frame_event, this ) &&
		                   events.add_listener< crouch_fly_event_t >( &on_crouch_fly_event, this );
		if( !added )
			remove( );
		else
			listen_inputs( );

		return added;
	}

	void Matcher::listen_inputs( ) {
		bool wanted = false;

		for( const rule_t& rule : m_set.m_rules )
			wanted = wanted || rule.m_kind == rule_kind_t::entity;

		wanted = wanted && m_active && m_events;
		if( wanted == m_listening_inputs )
			return;

		if( wanted )
			wanted = m_events->add_listener< entity_input_event_t >( &on_entity_input_event, this );
		else
			m_events->remove_listener< entity_input_event_t >( &on_entity_input_event, this );

		m_listening_inputs = wanted;
	}

	void Matcher::remove( ) {
		if( m_events )
			m_events->remove_listeners( this );

		m_events           = nullptr;
		m_listening_inputs = false;
		m_listener         = { };
		m_status[ 0 ]      = '\0';
	}

	bool Matcher::set( const trigger_set_t& set, bool coop, const char* category ) {
		clear( );

		std::string error;

		if( set.m_rules.size( ) > max_rules || !validate( set, error ) )
			return false;

		// a set whose conditions don't hold is kept off, not refused.
		const bool coop_ok     = set.m_conditions.m_coop == -1 || ( set.m_conditions.m_coop == 1 ) == coop;
		bool       category_ok = set.m_conditions.m_categories.empty( );

		for( const std::string& wanted : set.m_conditions.m_categories )
			category_ok = category_ok || ( category && wanted == category );

		if( !coop_ok || !category_ok )
			return true;

		m_set = set;
		m_states.assign( m_set.m_rules.size( ), rule_state_t{ false, -1 } );

		for( std::size_t index = 0; index < m_set.m_rules.size( ); ++index ) {
			const std::string& after = m_set.m_rules[ index ].m_after;
			for( std::size_t other = 0; other < m_set.m_rules.size( ) && !after.empty( ); ++other ) {
				if( m_set.m_rules[ other ].m_name == after )
					m_states[ index ].m_after = static_cast< std::int32_t >( other );
			}
		}

		m_active = true;
		++m_revision;
		listen_inputs( );

		return true;
	}

	void Matcher::clear( ) {
		m_active  = false;
		m_running = false;
		m_set     = { };
		m_states.clear( );
		m_jump_held[ 0 ] = m_jump_held[ 1 ] = false;
		++m_revision;
		listen_inputs( );
	}

	const char* finish_name( const trigger_set_t& set ) noexcept {
		for( const rule_t& rule : set.m_rules ) {
			if( ( rule.m_action == action_t::inherit ? set.m_default_action : rule.m_action ) == action_t::stop &&
			    !rule.m_name.empty( ) )
				return rule.m_name.c_str( );
		}

		return "Finish";
	}

	std::size_t Matcher::split_names( const char** names, std::size_t capacity ) const noexcept {
		std::size_t count = 0;

		for( const rule_t& rule : m_set.m_rules ) {
			const action_t action = rule.m_action == action_t::inherit ? m_set.m_default_action : rule.m_action;
			if( count < capacity && action == action_t::split )
				names[ count++ ] = rule.m_name.c_str( );
		}

		return count;
	}

	bool Matcher::load_map( const char* user_data, const char* map, bool coop, const char* category ) {
		clear( );

		if( !map || !map[ 0 ] ) {
			m_status[ 0 ] = '\0';
			return true;
		}

		trigger_set_t set;
		std::string   error;

		if( !load_for_map( user_data, map, set, error ) ) {
			if( error.empty( ) ) {
				std::snprintf( m_status, sizeof( m_status ), "no set for %s", map );
				return true;
			}

			copy_text( m_status, error );
			return false;
		}

		if( !this->set( set, coop, category ) )
			std::snprintf( m_status, sizeof( m_status ), "%s for %s has more than %u rules", set.m_name.c_str( ), map,
			               static_cast< unsigned >( max_rules ) );
		else if( !m_active )
			std::snprintf( m_status, sizeof( m_status ), "%s for %s doesn't apply here (coop or category)",
			               set.m_name.c_str( ), map );
		else
			std::snprintf( m_status, sizeof( m_status ), "%s for %s, %u rules", set.m_name.c_str( ), map,
			               static_cast< unsigned >( set.m_rules.size( ) ) );

		return true;
	}

	bool Matcher::eligible( std::size_t index, std::int32_t player ) const noexcept {
		const rule_t&       rule  = m_set.m_rules[ index ];
		const rule_state_t& state = m_states[ index ];
		if( state.m_fired )
			return false;

		// a player filter applies when the event knows its player.
		if( rule.m_player != -1 && player != -1 && rule.m_player != player )
			return false;

		return state.m_after == -1 || m_states[ static_cast< std::size_t >( state.m_after ) ].m_fired;
	}

	std::int32_t Matcher::cycle_tick( const rule_t& rule, std::int32_t tick ) const noexcept {
		if( rule.m_cycle_every <= 0 )
			return tick;

		// the next tick at or after this one that ends a cycle, counted from
		// the cycle's start, as SAR schedules it.
		const std::int32_t every    = rule.m_cycle_every;
		std::int32_t       position = ( tick - rule.m_cycle_start ) % every;
		if( position < 0 )
			position += every;

		return position == every - 1 ? tick : tick + every - position - 1;
	}

	void Matcher::fire( std::size_t index, std::int32_t tick ) {
		const rule_t&  rule   = m_set.m_rules[ index ];
		const action_t action = rule.m_action == action_t::inherit ? m_set.m_default_action : rule.m_action;
		tick                  = cycle_tick( rule, tick );

		const auto restart = [ & ]( ) {
			for( rule_state_t& state : m_states )
				state.m_fired = false;

			m_running    = true;
			m_start_tick = tick;

			if( m_listener.m_start )
				m_listener.m_start( m_listener.m_context, tick );
		};

		switch( action ) {
		case action_t::start:
			if( !m_running )
				restart( );

			break;
		case action_t::force_start:
			restart( );
			break;
		case action_t::split:
			if( m_running && m_listener.m_split )
				m_listener.m_split( m_listener.m_context, rule.m_name.c_str( ), tick );

			break;
		case action_t::stop:
			if( m_running ) {
				m_running = false;

				if( m_listener.m_stop )
					m_listener.m_stop( m_listener.m_context, tick );
			}

			break;
		case action_t::pause:
			if( m_running && m_listener.m_pause )
				m_listener.m_pause( m_listener.m_context, tick );

			break;
		case action_t::resume:
			if( m_running && m_listener.m_resume )
				m_listener.m_resume( m_listener.m_context, tick );

			break;
		default:
			break;
		}

		// a rule fires once per run; the one that started the run counts too.
		m_states[ index ].m_fired = true;
	}

	void Matcher::on_level_start( std::int32_t tick ) {
		if( !m_active )
			return;

		// a new level is a new chance for every rule.
		for( rule_state_t& state : m_states )
			state.m_fired = false;

		m_jump_held[ 0 ] = m_jump_held[ 1 ] = false;

		for( std::size_t index = 0; index < m_set.m_rules.size( ); ++index ) {
			if( m_set.m_rules[ index ].m_kind == rule_kind_t::load && eligible( index, -1 ) )
				fire( index, tick );
		}
	}

	void Matcher::on_level_end( std::int32_t tick ) {
		if( !m_active )
			return;

		for( std::size_t index = 0; index < m_set.m_rules.size( ); ++index ) {
			if( m_set.m_rules[ index ].m_kind == rule_kind_t::end && eligible( index, -1 ) )
				fire( index, tick );
		}
	}

	void Matcher::on_entity_input( const entity_input_event_t& event ) {
		if( !m_active )
			return;

		for( std::size_t index = 0; index < m_set.m_rules.size( ); ++index ) {
			const rule_t& rule = m_set.m_rules[ index ];
			if( rule.m_kind != rule_kind_t::entity || !eligible( index, -1 ) )
				continue;

			if( !rule.m_target_name.empty( ) && !name_matches( rule.m_target_name, event.m_target_name ) )
				continue;

			if( !rule.m_class_name.empty( ) && !name_matches( rule.m_class_name, event.m_class_name ) )
				continue;

			if( rule.m_input_name != ( event.m_input_name ? event.m_input_name : "" ) )
				continue;

			if( rule.m_has_parameter && rule.m_parameter != ( event.m_parameter ? event.m_parameter : "" ) )
				continue;

			fire( index, event.m_tick );
		}
	}

	void Matcher::on_portal( std::int32_t player, std::int32_t portal, const vector_t& position, std::int32_t tick ) {
		if( !m_active )
			return;

		for( std::size_t index = 0; index < m_set.m_rules.size( ); ++index ) {
			const rule_t& rule = m_set.m_rules[ index ];
			if( rule.m_kind == rule_kind_t::portal && ( rule.m_portal == -1 || rule.m_portal == portal ) &&
			    eligible( index, player ) && in_zone( rule.m_zone, position ) )
				fire( index, tick );
		}
	}

	void Matcher::on_flags( std::int32_t player, std::int32_t tick ) {
		if( !m_active )
			return;

		for( std::size_t index = 0; index < m_set.m_rules.size( ); ++index ) {
			if( m_set.m_rules[ index ].m_kind == rule_kind_t::flags && eligible( index, player ) )
				fire( index, tick );
		}
	}

	void Matcher::save_progress( progress_t& progress ) const noexcept {
		progress.m_revision   = m_revision;
		progress.m_running    = m_running;
		progress.m_start_tick = m_start_tick;

		progress.m_count = m_states.size( ) < max_rules ? m_states.size( ) : max_rules;
		for( std::size_t index = 0; index < progress.m_count; ++index )
			progress.m_fired[ index ] = m_states[ index ].m_fired;
	}

	bool Matcher::restore_progress( const progress_t& progress ) noexcept {
		if( progress.m_revision != m_revision || progress.m_count != m_states.size( ) )
			return false;

		m_running    = progress.m_running;
		m_start_tick = progress.m_start_tick;

		for( std::size_t index = 0; index < progress.m_count; ++index )
			m_states[ index ].m_fired = progress.m_fired[ index ];

		m_jump_held[ 0 ] = m_jump_held[ 1 ] = false;
		return true;
	}

	void Matcher::crouch_fly( std::int32_t player, std::int32_t tick ) {
		if( !m_active )
			return;

		for( std::size_t index = 0; index < m_set.m_rules.size( ); ++index ) {
			if( m_set.m_rules[ index ].m_kind == rule_kind_t::crouch_fly && eligible( index, player ) )
				fire( index, tick );
		}
	}

	void Matcher::on_state( const game_state_t& state ) {
		if( !m_active )
			return;

		const player_state_t* players[]{ &state.m_player, &state.m_partner };

		for( std::int32_t player = 0; player < 2; ++player ) {
			const player_state_t& seen = *players[ player ];
			if( !seen.m_known )
				continue;

			// a jump: the jump button goes down while standing on the ground.
			const bool held       = ( seen.m_buttons & button_jump ) != 0;
			const bool jumped     = held && !m_jump_held[ player ] && seen.m_grounded;
			m_jump_held[ player ] = held;

			for( std::size_t index = 0; index < m_set.m_rules.size( ); ++index ) {
				const rule_t& rule = m_set.m_rules[ index ];
				const bool    zone = rule.m_kind == rule_kind_t::zone || ( rule.m_kind == rule_kind_t::jump && jumped );
				if( zone && eligible( index, player ) && in_zone( rule.m_zone, seen.m_position ) )
					fire( index, state.m_tick );
			}
		}
	}

	void Matcher::on_level_start_event( void* context, const level_start_event_t& event ) {
		static_cast< Matcher* >( context )->on_level_start( event.m_tick );
	}

	void Matcher::on_level_end_event( void* context, const level_end_event_t& event ) {
		static_cast< Matcher* >( context )->on_level_end( event.m_tick );
	}

	void Matcher::on_entity_input_event( void* context, const entity_input_event_t& event ) {
		static_cast< Matcher* >( context )->on_entity_input( event );
	}

	void Matcher::on_portal_event( void* context, const portal_placed_event_t& event ) {
		static_cast< Matcher* >( context )->on_portal( event.m_player, event.m_portal, event.m_position, event.m_tick );
	}

	void Matcher::on_flags_event( void* context, const cm_flags_event_t& event ) {
		static_cast< Matcher* >( context )->on_flags( event.m_player, event.m_tick );
	}

	void Matcher::on_crouch_fly_event( void* context, const crouch_fly_event_t& event ) {
		static_cast< Matcher* >( context )->crouch_fly( event.m_player, event.m_tick );
	}

	void Matcher::on_frame_event( void* context, const frame_event_t& event ) {
		static_cast< Matcher* >( context )->on_state( *event.m_state );
	}
}
