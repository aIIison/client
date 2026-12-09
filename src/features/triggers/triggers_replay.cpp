#include "triggers.h"

#include "text.h"

namespace p2sr::triggers {
	namespace {
		// whether positions alone decide when this rule fires, or it can be
		// left out: flags and end rules that only stop the run.
		bool replayable_rule( const trigger_set_t& set, const rule_t& rule ) noexcept {
			if( rule.m_kind == rule_kind_t::load || rule.m_kind == rule_kind_t::zone )
				return true;

			const action_t action = rule.m_action == action_t::inherit ? set.m_default_action : rule.m_action;
			return ( rule.m_kind == rule_kind_t::flags || rule.m_kind == rule_kind_t::end ) && action == action_t::stop;
		}

		struct collector_t {
			split_t*     m_splits;
			std::size_t  m_capacity;
			std::size_t  m_count;
			std::int32_t m_start_tick;
			bool         m_started;
		};
	}

	bool replayable( const trigger_set_t& set ) noexcept {
		for( const rule_t& rule : set.m_rules ) {
			if( !replayable_rule( set, rule ) )
				return false;
		}

		return true;
	}

	std::size_t replay_splits( const trigger_set_t& set, const char* category, const replay_point_t* points, std::size_t count, split_t* splits, std::size_t capacity ) {
		if( !points || count == 0 || !splits || capacity == 0 || !replayable( set ) )
			return 0;

		collector_t collector{ splits, capacity, 0, 0, false };
		listener_t  listener{ };
		listener.m_context = &collector;
		listener.m_start   = []( void* context, std::int32_t tick ) {
            auto* collector         = static_cast< collector_t* >( context );
            collector->m_count      = 0;  // a forced start begins the run again
            collector->m_start_tick = tick;
            collector->m_started    = true;
		};
		listener.m_split = []( void* context, const char* name, std::int32_t tick ) {
			auto* collector = static_cast< collector_t* >( context );
			if( collector->m_count >= collector->m_capacity )
				return;
			split_t& split = collector->m_splits[ collector->m_count++ ];
			copy_text( split.m_name, sizeof( split.m_name ), name );
			split.m_ticks = tick - collector->m_start_tick;
		};

		Matcher matcher;
		matcher.listen( listener );
		if( !matcher.set( set, false, category ) )
			return 0;

		matcher.on_level_start( points[ 0 ].m_tick );
		game_state_t state{ };
		state.m_player.m_known = true;
		for( std::size_t index = 0; index < count; ++index ) {
			state.m_tick              = points[ index ].m_tick;
			state.m_player.m_position = points[ index ].m_position;
			matcher.on_state( state );
		}

		return collector.m_started ? collector.m_count : 0;
	}
}
