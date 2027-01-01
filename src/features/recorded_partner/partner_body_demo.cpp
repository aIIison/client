#include "partner_body.h"

#include "replay.h"

#include <algorithm>

// what the partner's body asks its demo: where it was, on what, and through what.
namespace p2sr::recorded_partner {
	vector_t place_at( const replay_demo_t& demo, std::int32_t tick ) noexcept {
		path_t path{ };
		path_at( demo.m_moments, tick, path );

		return path.m_position;
	}

	vector_t place_beside( const replay_demo_t& demo, std::int32_t tick, const body_world_t& world ) noexcept {
		const vector_t at = place_at( demo, tick );

		// only there and on the next tick is it known how far beside.
		if( world.m_aside_tick < 0 || tick < world.m_aside_tick || tick > world.m_aside_tick + 1 )
			return at;

		return offset_by( at, world.m_aside[ tick - world.m_aside_tick ] );
	}

	bool on_ground_at( const std::vector< bool >& on_ground, std::int32_t tick ) noexcept {
		return tick >= 0 && static_cast< std::size_t >( tick ) < on_ground.size( ) &&
		       on_ground[ static_cast< std::size_t >( tick ) ];
	}

	bool on_ground_at( const replay_demo_t& demo, std::int32_t tick ) noexcept {
		return on_ground_at( demo.m_on_ground, tick );
	}

	bool rests_at( const replay_demo_t& demo, std::int32_t tick ) noexcept {
		return on_ground_at( demo.m_rests, tick );
	}

	bool trips_on( const replay_demo_t& demo, std::int32_t tick ) noexcept {
		return std::any_of( demo.m_items.begin( ), demo.m_items.end( ), [ & ]( const body_item_t& item ) {
			return item.m_kind == body_item_kind_t::trip && item.m_tick == tick;
		} );
	}

	std::int32_t last_tick( const replay_demo_t& demo ) noexcept {
		return static_cast< std::int32_t >( demo.m_on_ground.size( ) ) - 1;
	}

	const demos::gate_t& entry_of( const replay_demo_t& demo, const body_item_t& item ) noexcept {
		return demo.m_gates[ static_cast< std::size_t >( item.m_gates[ 0 ] ) ];
	}

	const demos::gate_t& exit_of( const replay_demo_t& demo, const body_item_t& item ) noexcept {
		return demo.m_gates[ static_cast< std::size_t >( item.m_gates[ 1 ] ) ];
	}

	const demos::gate_change_t& state_of( const replay_demo_t& demo, const body_item_t& item ) noexcept {
		return demo.m_gate_changes[ static_cast< std::size_t >( item.m_state ) ];
	}

	std::int32_t part_of( const replay_demo_t& demo, const body_item_t& item ) noexcept {
		if( item.m_kind == body_item_kind_t::gate )
			return item.m_gates[ 0 ];

		if( item.m_state < 0 )
			return none;

		// a floor's own gates are the portals it is seen through.
		const demos::gate_change_t& state = state_of( demo, item );

		for( std::size_t index = 0; index < demo.m_gates.size( ); ++index ) {
			if( demo.m_gates[ index ].m_kind == state.m_kind && names_part( demo.m_gates[ index ], state.m_name ) )
				return static_cast< std::int32_t >( index );
		}

		return none;
	}
}
