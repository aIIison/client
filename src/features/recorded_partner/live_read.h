#pragma once

#include "replay.h"

#include <cstddef>
#include <cstdint>
#include <cstring>

// reading one of our game's entities by index, and which of its fields the
// partner's links and ties go by. any of it may be missing in a game.
namespace p2sr::recorded_partner {
	// more light bridges than a chamber has.
	inline constexpr std::size_t max_bridges{ 64 };

	// one of our entities; false for none, or when the game's can't be read.
	inline bool read_entity( const replay_sources_t& sources, std::int32_t index, server_entity_t& found ) {
		return sources.m_entity && sources.m_entity( sources.m_context, index, found );
	}

	// a field of one of them; false when it hasn't it (no name: never).
	inline bool read_field( const replay_sources_t& sources, std::int32_t index, const char* field,
	                        std::int64_t& value ) {
		return field && sources.m_field && sources.m_field( sources.m_context, index, field, value );
	}

	inline bool of_class( const server_entity_t& found, const char* name ) noexcept {
		return found.m_class && std::strcmp( found.m_class, name ) == 0;
	}

	// the data map field a gate's opening prop is (demos::gate_t::m_prop);
	// null for a mover, which is watched, and a portal.
	inline const char* field_name( demos::gate_prop_t prop ) noexcept {
		switch( prop ) {
		case demos::gate_prop_t::sequence:
			return "m_nSequence";
		case demos::gate_prop_t::playback_rate:
			return "m_flPlaybackRate";
		case demos::gate_prop_t::disabled:
			return "m_bDisabled";
		case demos::gate_prop_t::enabled:
			return "m_bEnabled";
		case demos::gate_prop_t::active:
			return "m_bActive";
		case demos::gate_prop_t::movement:
		case demos::gate_prop_t::activated:
			break;
		}

		return nullptr;
	}

	// a value is one of those the gate was open with in the recording.
	inline bool opens_with( const demos::gate_t& gate, std::int64_t value ) noexcept {
		for( std::int32_t index = 0; index < gate.m_value_count && index < 4; ++index ) {
			if( gate.m_values[ index ] == value )
				return true;
		}

		return false;
	}

	// the runner's field that says they touch a thing of a kind; null for
	// one told by their place alone.
	inline const char* touch_field( thing_kind_t kind ) noexcept {
		switch( kind ) {
		case thing_kind_t::bridge:
		case thing_kind_t::body:
			return "m_hGroundEntity";
		case thing_kind_t::funnel:
			return "m_PortalLocal.m_hTractorBeam";
		case thing_kind_t::object:
			return "m_hAttachedObject";
		case thing_kind_t::portals:
		case thing_kind_t::gate:
			break;
		}

		return nullptr;
	}
}
