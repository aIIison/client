#pragma once

#include "demo_files/demo_robot_track.h"
#include "demos/demos.h"
#include "demo_files/map_io.h"
#include "files.h"
#include "recorded_partner/partner_body.h"
#include "recorded_partner/partner_links.h"
#include "recorded_partner/partner_relations.h"
#include "recorded_partner/press_ticks.h"
#include "recorded_partner/replay.h"
#include "test_support.h"
#include "text.h"
#include "user_data.h"

#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <string>
#include <utility>
#include <vector>

// what the partner's tests build a run from; and a board run's two demos
// (board_<id>.dem in the folder P2SR_TEST_DEMOS, its maps from the game in
// P2SR_TEST_GAME), for the tests that read them: none are committed and CI has none.
namespace p2sr::tests {
	// ---- a run built in a test ---------------------------------------------------

	inline recorded_partner::partner_outcome_t outcome( std::int32_t tick, recorded_partner::outcome_kind_t kind,
	                                                    const char* name, std::int32_t entity = -1,
	                                                    const vector_t& at = { } ) {
		recorded_partner::partner_outcome_t one{ };
		one.m_tick     = tick;
		one.m_kind     = kind;
		one.m_entity   = entity;
		one.m_position = at;
		copy_text( one.m_name, sizeof( one.m_name ), name );

		return one;
	}

	inline demos::gate_t gate( const char* name, demos::gate_kind_t kind, std::int32_t open, std::int32_t close,
	                           const vector_t& at, std::int32_t owner = 0 ) {
		demos::gate_t one{ };
		copy_text( one.m_name, sizeof( one.m_name ), name );
		one.m_kind     = kind;
		one.m_open     = open;
		one.m_close    = close;
		one.m_position = at;
		one.m_owner    = owner;
		one.m_angles   = { 0.0f, 90.0f, 0.0f };

		return one;
	}

	struct output_t {
		const char* m_output;
		const char* m_target;
		const char* m_input;
		const char* m_parameter{ "" };
	};

	inline void add_entity( demos::map_io_t& io, const char* class_name, const char* name, const vector_t& origin,
	                        std::initializer_list< output_t > outputs = { } ) {
		demos::map_io_entity_t entity;
		entity.m_class_name   = class_name;
		entity.m_target_name  = name;
		entity.m_origin       = origin;
		entity.m_first_output = io.m_outputs.size( );

		for( const output_t& output : outputs ) {
			demos::map_io_output_t one;
			one.m_output    = output.m_output;
			one.m_target    = output.m_target;
			one.m_input     = output.m_input;
			one.m_parameter = output.m_parameter;
			io.m_outputs.push_back( one );
		}

		entity.m_output_count = outputs.size( );
		io.m_entities.push_back( entity );
	}

	inline demos::press_change_t press( std::int32_t tick, bool down, const char* name, std::int32_t entity = 9 ) {
		demos::press_change_t one{ };
		one.m_tick   = tick;
		one.m_entity = entity;
		one.m_down   = down;
		copy_text( one.m_name, sizeof( one.m_name ), name );

		return one;
	}

	// ---- a board run -----------------------------------------------------------------

	inline const std::uint8_t* bytes_of( const std::string& text ) noexcept {
		return reinterpret_cast< const std::uint8_t* >( text.data( ) );
	}

	// a board pair read as Replay::load reads it, with its links
	// built, and its map's entities; other "" for a run with only the partner's demo.
	inline bool board_links( const char* id, const char* other, recorded_partner::replay_demo_t& demo,
	                         demos::robot_track_t& runner, demos::robot_track_t& partner, demos::map_io_t& io ) {
		// the demo and the game, both from the environment.
		const std::string    folder = os::environment_variable( "P2SR_TEST_DEMOS" );
		const std::string    game   = os::environment_variable( "P2SR_TEST_GAME" );
		std::string          bytes, other_bytes;
		demos::robot_track_t seen, hosts;

		if( folder.empty( ) || game.empty( ) || !read_file( folder + "/board_" + id + ".dem", bytes, 64u << 20 ) )
			return false;

		// the partner's demo, as its own robot; the runner is the other one.
		const robot_t robot  = demos::recorded_robot( bytes_of( bytes ), bytes.size( ) );
		const robot_t theirs = robot == robot_t::blue ? robot_t::orange : robot_t::blue;

		if( !recorded_partner::read_replay( bytes_of( bytes ), bytes.size( ), robot == robot_t::orange ? 1 : 0, 0,
		                                    demo ) ||
		    !demos::read_robot_track( bytes_of( bytes ), bytes.size( ), robot, partner ) ||
		    !demos::read_robot_track( bytes_of( bytes ), bytes.size( ), theirs, runner ) )
			return false;

		// the run's other demo: its timer, gates, outcomes and the runner's own track.
		if( other[ 0 ] && read_file( folder + "/board_" + other + ".dem", other_bytes, 64u << 20 ) ) {
			demos::robot_track_t own;
			recorded_partner::share_timer( bytes_of( other_bytes ), other_bytes.size( ), demo );

			if( recorded_partner::share_gates( bytes_of( other_bytes ), other_bytes.size( ), demo ) &&
			    demos::read_robot_track( bytes_of( other_bytes ), other_bytes.size( ), theirs, own ) ) {
				demos::continue_track( own, runner );
				seen   = std::move( runner );
				runner = std::move( own );
			}

			if( demo.m_lag > 0 )
				demos::read_robot_track( bytes_of( other_bytes ), other_bytes.size( ), robot, hosts );

			recorded_partner::share_outcomes( bytes_of( other_bytes ), other_bytes.size( ), demo );
		}

		// the map's entities, then the body and the links.
		const bool has_io = demos::read_map_io( demos::map_file( game, demo.m_map ), io );
		demos::take_grounds( demo.m_lag > 0 ? partner : runner, demo.m_lag > 0 ? hosts : seen );
		recorded_partner::time_presses( demo, partner );
		recorded_partner::mark_trips( demo.m_moments, partner.m_trips, demo.m_gates );
		recorded_partner::turn_views( demo );
		recorded_partner::mark_trips( runner, demo.m_gates );
		recorded_partner::build_body( demo, partner, &runner );
		recorded_partner::build_links( demo, has_io ? &io : nullptr, &runner, &partner );

		return has_io;
	}
}
