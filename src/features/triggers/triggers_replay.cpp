#include "triggers.h"

#include "callback.h"
#include "text.h"

// gives a recorded run its split times: the run's events and positions through a Matcher.
namespace p2sr::triggers {
	namespace {
		// the splits of the run so far.
		struct collector_t {
			split_t*     m_splits;
			std::size_t  m_capacity;
			std::size_t  m_count;
			std::int32_t m_start_tick;
			bool         m_started;

			// a forced start begins the run again.
			void start( std::int32_t tick ) noexcept {
				m_count      = 0;
				m_start_tick = tick;
				m_started    = true;
			}

			void split( const char* name, std::int32_t tick ) noexcept {
				if( m_count >= m_capacity )
					return;

				split_t& split = m_splits[ m_count++ ];
				copy_text( split.m_name, sizeof( split.m_name ), name );
				split.m_ticks = tick - m_start_tick;
			}
		};

		void send_event( Matcher& matcher, const replay_event_t& event ) {
			if( !event.m_rule ) {
				matcher.on_portal( event.m_player, event.m_portal, event.m_position, event.m_tick );
				return;
			}

			// the input the rule waits for, as the engine would send it.
			const rule_t&        rule = *event.m_rule;
			entity_input_event_t input{ };
			input.m_target_name = rule.m_target_name.c_str( );
			input.m_class_name  = rule.m_class_name.c_str( );
			input.m_input_name  = rule.m_input_name.c_str( );
			input.m_parameter   = rule.m_parameter.c_str( );
			input.m_tick        = event.m_tick;

			matcher.on_entity_input( input );
		}
	}

	bool replayable_rule( const trigger_set_t& set, const rule_t& rule ) noexcept {
		// the ones positions judge.
		if( rule.m_kind == rule_kind_t::load || rule.m_kind == rule_kind_t::zone )
			return true;

		// the ones that only stop the run.
		const bool at_end = rule.m_kind == rule_kind_t::flags || rule.m_kind == rule_kind_t::end;
		return at_end && action_of( set, rule ) == action_t::stop;
	}

	bool replayable( const trigger_set_t& set ) noexcept {
		for( const rule_t& rule : set.m_rules ) {
			if( !replayable_rule( set, rule ) )
				return false;
		}

		return true;
	}

	std::size_t replay_splits( const trigger_set_t& set, const char* category, const replay_point_t* points,
	                           std::size_t count, split_t* splits, std::size_t capacity ) {
		return replayable( set ) ? replay_splits( set, category, points, count, nullptr, 0, splits, capacity ) : 0;
	}

	std::size_t replay_splits( const trigger_set_t& set, const char* category, const replay_point_t* points,
	                           std::size_t count, const replay_event_t* events, std::size_t events_count,
	                           split_t* splits, std::size_t capacity ) {
		if( !points || count == 0 || !splits || capacity == 0 )
			return 0;

		// collect what the matcher splits.
		collector_t collector{ splits, capacity, 0, 0, false };
		listener_t  listener{ };
		listener.m_context = &collector;
		listener.m_start   = member_callback< &collector_t::start >;
		listener.m_split   = member_callback< &collector_t::split >;

		Matcher matcher;
		matcher.listen( listener );

		if( !matcher.set( set, false, category ) )
			return 0;

		// the level starts on the first point's tick.
		const std::int32_t start_tick = points[ 0 ].m_tick;
		matcher.on_level_start( start_tick );

		game_state_t state{ };
		state.m_player.m_known = true;
		std::size_t next{ };

		for( std::size_t index = 0; index < count; ++index ) {
			// first the events up to this point's tick; the ones before the run's start are passed over.
			for( ; events && next < events_count && events[ next ].m_tick <= points[ index ].m_tick; ++next ) {
				if( events[ next ].m_tick >= start_tick )
					send_event( matcher, events[ next ] );
			}

			// then where the player stood.
			state.m_tick              = points[ index ].m_tick;
			state.m_player.m_position = points[ index ].m_position;
			matcher.on_state( state );
		}

		return collector.m_started ? collector.m_count : 0;
	}
}
