#include "triggers.h"

#include "blake3.h"
#include "callback.h"
#include "files.h"
#include "text.h"

#include <cstdio>
#include <cstring>
#include <utility>

// matches the engine's events against the map's trigger set, and starts, splits and stops the run.
namespace p2sr::triggers {
	listener_t timer_listener( timer::Timer& timer ) noexcept {
		listener_t listener{ };
		listener.m_context = &timer;
		listener.m_split   = member_callback< &timer::Timer::split >;

		return listener;
	}

	Matcher::~Matcher( ) {
		remove( );
	}

	bool Matcher::install( Events& events, const listener_t& listener, const robot_source_t& robot ) {
		remove( );
		m_events   = &events;
		m_listener = listener;
		m_robot    = robot;

		// everything a rule can watch; entity inputs only while a rule wants them.
		const bool added =
		    events.add_listener< level_start_event_t >( member_callback< &Matcher::on_level_start_event >, this ) &&
		    events.add_listener< level_end_event_t >( member_callback< &Matcher::on_level_end_event >, this ) &&
		    events.add_listener< portal_placed_event_t >( member_callback< &Matcher::on_portal_event >, this ) &&
		    events.add_listener< cm_flags_event_t >( member_callback< &Matcher::on_flags_event >, this ) &&
		    events.add_listener< frame_event_t >( member_callback< &Matcher::on_frame_event >, this ) &&
		    events.add_listener< crouch_fly_event_t >( member_callback< &Matcher::on_crouch_fly_event >, this );

		if( !added )
			remove( );
		else
			listen_inputs( );

		return added;
	}

	void Matcher::listen_inputs( ) {
		// does an active set have an entity rule?
		bool wanted = false;

		for( const rule_t& rule : m_set.m_rules )
			wanted = wanted || rule.m_kind == rule_kind_t::entity;

		wanted = wanted && m_active && m_events;
		if( wanted == m_listening_inputs )
			return;

		// start or stop listening.
		if( wanted )
			wanted = m_events->add_listener< entity_input_event_t >( member_callback< &Matcher::on_entity_input >,
			                                                         this );
		else
			m_events->remove_listener< entity_input_event_t >( member_callback< &Matcher::on_entity_input >, this );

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
		const conditions_t& conditions    = set.m_conditions;
		const bool          coop_fits     = conditions.m_coop == -1 || ( conditions.m_coop == 1 ) == coop;
		bool                category_fits = conditions.m_categories.empty( );

		for( const std::string& wanted : conditions.m_categories )
			category_fits = category_fits || ( category && wanted == category );

		if( !coop_fits || !category_fits )
			return true;

		m_set = set;
		m_states.assign( m_set.m_rules.size( ), rule_state_t{ false, -1 } );

		// which rule does each one wait for?
		for( std::size_t index = 0; index < m_set.m_rules.size( ); ++index ) {
			const std::string& after = m_set.m_rules[ index ].m_after;
			if( after.empty( ) )
				continue;

			for( std::size_t other = 0; other < m_set.m_rules.size( ); ++other ) {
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

		m_jump_held[ 0 ] = false;
		m_jump_held[ 1 ] = false;

		++m_revision;
		listen_inputs( );
	}

	const char* finish_name( const trigger_set_t& set ) noexcept {
		for( const rule_t& rule : set.m_rules ) {
			if( action_of( set, rule ) == action_t::stop && !rule.m_name.empty( ) )
				return rule.m_name.c_str( );
		}

		return "Finish";
	}

	std::size_t Matcher::split_names( const char** names, std::size_t capacity ) const noexcept {
		std::size_t count = 0;

		for( const rule_t& rule : m_set.m_rules ) {
			if( count < capacity && action_of( m_set, rule ) == action_t::split )
				names[ count++ ] = rule.m_name.c_str( );
		}

		return count;
	}

	bool Matcher::load_map( const char* user_data, const char* map, bool coop, const char* category ) {
		clear( );

		// leaving a map: nothing to match.
		if( !map || !map[ 0 ] ) {
			m_status[ 0 ] = '\0';
			return true;
		}

		trigger_set_t set;
		std::string   error;

		// no set is fine; a broken one the player should hear about.
		if( !load_for_map( user_data, map, set, error ) ) {
			if( error.empty( ) ) {
				std::snprintf( m_status, sizeof( m_status ), "no set for %s", map );
				return true;
			}

			copy_text( m_status, error );
			return false;
		}

		// which set it is.
		const std::string text   = write_set( set );
		const char* const origin = file_exists( user_path( user_data, map ) ) ? "user" : "base";

		// match it, and say how that went.
		const bool taken = this->set( set, coop, category );

		m_origin = origin;
		m_digest = short_blake3( text );

		if( !taken )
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

	void Matcher::forget_fired( ) noexcept {
		for( rule_state_t& state : m_states )
			state.m_fired = false;
	}

	void Matcher::restart( std::int32_t tick ) {
		forget_fired( );
		m_running = true;

		if( m_listener.m_start )
			m_listener.m_start( m_listener.m_context, tick );
	}

	void Matcher::fire( std::size_t index, std::int32_t tick ) {
		const rule_t& rule = m_set.m_rules[ index ];
		tick               = cycle_tick( rule, tick );

		switch( action_of( m_set, rule ) ) {
		case action_t::start:
			if( !m_running )
				restart( tick );

			break;
		case action_t::force_start:
			restart( tick );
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

	void Matcher::fire_kind( rule_kind_t kind, std::int32_t player, std::int32_t tick ) {
		if( !m_active )
			return;

		for( std::size_t index = 0; index < m_set.m_rules.size( ); ++index ) {
			if( m_set.m_rules[ index ].m_kind == kind && eligible( index, player ) )
				fire( index, tick );
		}
	}

	// -- the events --

	void Matcher::on_level_start( std::int32_t tick ) {
		if( !m_active )
			return;

		// a new level is a new chance for every rule.
		forget_fired( );
		m_jump_held[ 0 ] = false;
		m_jump_held[ 1 ] = false;

		fire_kind( rule_kind_t::load, -1, tick );
	}

	void Matcher::on_level_end( std::int32_t tick ) {
		fire_kind( rule_kind_t::end, -1, tick );
	}

	void Matcher::on_entity_input( const entity_input_event_t& event ) {
		if( !m_active )
			return;

		for( std::size_t index = 0; index < m_set.m_rules.size( ); ++index ) {
			const rule_t& rule = m_set.m_rules[ index ];
			if( rule.m_kind != rule_kind_t::entity || !eligible( index, -1 ) )
				continue;

			// the entity it is about.
			if( !rule.m_target_name.empty( ) && !name_matches( rule.m_target_name, event.m_target_name ) )
				continue;

			if( !rule.m_class_name.empty( ) && !name_matches( rule.m_class_name, event.m_class_name ) )
				continue;

			// what the entity was told.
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
			if( rule.m_kind != rule_kind_t::portal || !eligible( index, player ) )
				continue;

			// the right colour, in the right place?
			const bool colour_fits = rule.m_portal == -1 || rule.m_portal == portal;
			if( colour_fits && in_zone( rule.m_zone, position ) )
				fire( index, tick );
		}
	}

	void Matcher::on_flags( std::int32_t player, std::int32_t tick ) {
		fire_kind( rule_kind_t::flags, player, tick );
	}

	void Matcher::crouch_fly( std::int32_t player, std::int32_t tick ) {
		fire_kind( rule_kind_t::crouch_fly, player, tick );
	}

	// -- savestates --

	void Matcher::save_progress( progress_t& progress ) const noexcept {
		progress.m_revision = m_revision;
		progress.m_running  = m_running;
		progress.m_count    = m_states.size( );

		for( std::size_t index = 0; index < progress.m_count; ++index )
			progress.m_fired[ index ] = m_states[ index ].m_fired;
	}

	bool Matcher::restore_progress( const progress_t& progress ) noexcept {
		if( progress.m_revision != m_revision || progress.m_count != m_states.size( ) )
			return false;

		m_running = progress.m_running;

		for( std::size_t index = 0; index < progress.m_count; ++index )
			m_states[ index ].m_fired = progress.m_fired[ index ];

		m_jump_held[ 0 ] = false;
		m_jump_held[ 1 ] = false;

		return true;
	}

	// -- every frame --

	void Matcher::on_state( const game_state_t& state, robot_t robot ) {
		if( !m_active )
			return;

		// a rule's player is a robot: 0 is blue, 1 is orange, whoever plays them.
		const player_state_t* players[]{ &state.m_player, &state.m_partner };
		if( robot == robot_t::orange )
			std::swap( players[ 0 ], players[ 1 ] );

		for( std::int32_t player = 0; player < 2; ++player ) {
			const player_state_t& seen = *players[ player ];
			if( !seen.m_known )
				continue;

			// a jump: the jump button goes down while standing on the ground.
			const bool held       = ( seen.m_buttons & sdk::IN_JUMP ) != 0;
			const bool jumped     = held && !m_jump_held[ player ] && seen.m_grounded;
			m_jump_held[ player ] = held;

			// zones the player is in, and places they jumped from.
			for( std::size_t index = 0; index < m_set.m_rules.size( ); ++index ) {
				const rule_t& rule = m_set.m_rules[ index ];
				const bool    zone = rule.m_kind == rule_kind_t::zone || ( rule.m_kind == rule_kind_t::jump && jumped );
				if( zone && eligible( index, player ) && in_zone( rule.m_zone, seen.m_position ) )
					fire( index, state.m_tick );
			}
		}
	}

	// -- what the engine sends --

	void Matcher::on_level_start_event( const level_start_event_t& event ) {
		on_level_start( event.m_tick );
	}

	void Matcher::on_level_end_event( const level_end_event_t& event ) {
		on_level_end( event.m_tick );
	}

	void Matcher::on_portal_event( const portal_placed_event_t& event ) {
		on_portal( event.m_player, event.m_portal, event.m_position, event.m_tick );
	}

	void Matcher::on_flags_event( const cm_flags_event_t& event ) {
		on_flags( event.m_player, event.m_tick );
	}

	void Matcher::on_crouch_fly_event( const crouch_fly_event_t& event ) {
		crouch_fly( event.m_player, event.m_tick );
	}

	void Matcher::on_frame_event( const frame_event_t& event ) {
		const robot_t robot = m_robot.m_robot ? m_robot.m_robot( m_robot.m_context ) : robot_t::none;
		on_state( *event.m_state, robot );
	}
}
