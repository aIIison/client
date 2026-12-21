#pragma once

#include "demos/demo_robot_track.h"
#include "demos/demos.h"
#include "demos/map_io.h"
#include "files.h"
#include "meetings/meetings.h"
#include "recorded_partner/partner_body.h"
#include "recorded_partner/partner_links.h"
#include "recorded_partner/partner_relations.h"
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

	inline recorded_partner::partner_outcome_t outcome( std::int32_t tick, recorded_partner::outcome_kind_t kind, const char* name, std::int32_t entity = -1, const vector_t& at = { } ) {
		recorded_partner::partner_outcome_t one{ };
		one.m_tick     = tick;
		one.m_kind     = kind;
		one.m_entity   = entity;
		one.m_position = at;
		copy_text( one.m_name, sizeof( one.m_name ), name );
		return one;
	}

	inline demos::gate_t gate( const char* name, demos::gate_kind_t kind, std::int32_t open, std::int32_t close, const vector_t& at, std::int32_t owner = 0 ) {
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

	inline void add_entity( demos::map_io_t& io, const char* class_name, const char* name, const vector_t& origin, std::initializer_list< output_t > outputs = { } ) {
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

	// a robot from its last moment on to a place it is at on a tick, a
	// moment a tick; its first is at 0, there already.
	inline void moves( demos::robot_track_t& track, std::int32_t last, const vector_t& to ) {
		const std::int32_t first = track.m_moments.empty( ) ? 0 : track.m_moments.back( ).m_tick;
		const vector_t     from  = track.m_moments.empty( ) ? to : track.m_moments.back( ).m_position;
		for( std::int32_t tick = track.m_moments.empty( ) ? 0 : first + 1; tick <= last; ++tick ) {
			const float part = last > first ? static_cast< float >( tick - first ) / static_cast< float >( last - first ) : 1.0f;
			track.m_moments.push_back( { tick, { from.m_x + ( to.m_x - from.m_x ) * part, from.m_y + ( to.m_y - from.m_y ) * part, from.m_z + ( to.m_z - from.m_z ) * part }, { }, false } );
		}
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

	// every coop chamber's record pair (tests/game/partner_full_runs.ps1), by board demo id.
	struct board_pair_t {
		const char* m_name;
		const char* m_blue;
		const char* m_orange;
	};
	inline constexpr board_pair_t board_pairs[]{
	    { "Doors", "184545", "184544" },
	    { "Buttons", "111781", "111780" },
	    { "Lasers", "67590", "67591" },
	    { "Rat Maze", "185505", "185504" },
	    { "Laser Crusher", "156180", "156179" },
	    { "Behind the Scenes", "84064", "84065" },
	    { "Flings", "131849", "131850" },
	    { "Infinifling", "160256", "160257" },
	    { "Team Retrieval", "126674", "126673" },
	    { "Vertical Flings", "95163", "95164" },
	    { "Catapults", "174733", "174734" },
	    { "Multifling", "139389", "139388" },
	    { "Fling Crushers", "124195", "124194" },
	    { "Industrial Fan", "159484", "159483" },
	    { "Cooperative Bridges", "158705", "158704" },
	    { "Bridge Swap", "58948", "58947" },
	    { "Fling Block", "144537", "144538" },
	    { "Catapult Block", "111166", "111165" },
	    { "Bridge Fling", "84830", "84831" },
	    { "Turret Walls", "106471", "106472" },
	    { "Turret Assassin", "111201", "111200" },
	    { "Bridge Testing", "129454", "129453" },
	    { "Cooperative Funnels", "158095", "158096" },
	    { "Funnel Drill", "109592", "109591" },
	    { "Funnel Catch", "143921", "143923" },
	    { "Funnel Laser", "111799", "111800" },
	    { "Cooperative Polarity", "85113", "85112" },
	    { "Funnel Hop", "145642", "145643" },
	    { "Advanced Polarity", "160008", "160009" },
	    { "Funnel Maze", "158499", "158500" },
	    { "Turret Warehouse", "184368", "184367" },
	    { "Repulsion Jumps", "127362", "127363" },
	    { "Double Bounce", "109520", "109519" },
	    { "Bridge Repulsion", "63892", "63893" },
	    { "Wall Repulsion", "85066", "85067" },
	    { "Propulsion Crushers", "144628", "144627" },
	    { "Turret Ninja", "97171", "97172" },
	    { "Propulsion Retrieval", "151101", "151102" },
	    { "Vault Entrance", "175094", "175095" },
	    { "Separation", "144261", "144260" },
	    { "Triple Axis", "96211", "96212" },
	    { "Catapult Catch", "56453", "56452" },
	    { "Bridge Gels", "139238", "139239" },
	    { "Maintenance", "171525", "171526" },
	    { "Bridge Catch", "89245", "89246" },
	    { "Double Lift", "187335", "187336" },
	    { "Gel Maze", "183767", "183768" },
	    { "Crazier Box", "145511", "145512" },
	};

	// a board pair read as Replay::load reads it, with its track and links
	// built, and its map's entities; other "" for a run with only the partner's demo.
	inline bool board_links( const char* id, const char* other, recorded_partner::replay_demo_t& demo, demos::robot_track_t& runner, demos::robot_track_t& partner,
	                         demos::map_io_t& io ) {
		const std::string    folder = os::environment_variable( "P2SR_TEST_DEMOS" );
		const std::string    game   = os::environment_variable( "P2SR_TEST_GAME" );
		std::string          bytes, other_bytes;
		demos::robot_track_t seen, hosts;
		if( folder.empty( ) || game.empty( ) || !read_file( folder + "/board_" + id + ".dem", bytes, 64u << 20 ) )
			return false;
		const robot_t robot  = demos::recorded_robot( bytes_of( bytes ), bytes.size( ) );
		const robot_t theirs = robot == robot_t::blue ? robot_t::orange : robot_t::blue;
		if( !recorded_partner::read_replay( bytes_of( bytes ), bytes.size( ), robot == robot_t::orange ? 1 : 0, 0, demo ) ||
		    !demos::read_robot_track( bytes_of( bytes ), bytes.size( ), robot, partner ) || !demos::read_robot_track( bytes_of( bytes ), bytes.size( ), theirs, runner ) )
			return false;
		if( other[ 0 ] && read_file( folder + "/board_" + other + ".dem", other_bytes, 64u << 20 ) ) {
			demos::robot_track_t own;
			recorded_partner::share_timer( bytes_of( other_bytes ), other_bytes.size( ), demo );
			if( recorded_partner::share_gates( bytes_of( other_bytes ), other_bytes.size( ), demo ) && demos::read_robot_track( bytes_of( other_bytes ), other_bytes.size( ), theirs, own ) ) {
				demos::continue_track( own, runner );
				seen   = std::move( runner );
				runner = std::move( own );
			}
			if( demo.m_lag > 0 )
				demos::read_robot_track( bytes_of( other_bytes ), other_bytes.size( ), robot, hosts );
			recorded_partner::share_outcomes( bytes_of( other_bytes ), other_bytes.size( ), demo );
		}
		meetings::meetings_t meetings;
		std::string          error;
		const bool           has_meetings = meetings::read_meetings( fixture_path( "../src/features/meetings/base" ), demo.m_map, meetings, error );
		const bool           has_io       = demos::read_map_io( demos::map_file( game, demo.m_map ), io );
		if( has_meetings )
			recorded_partner::build_track( demo, meetings, &runner );
		demos::take_grounds( demo.m_lag > 0 ? partner : runner, demo.m_lag > 0 ? hosts : seen );
		recorded_partner::build_body( demo, partner, &runner );
		recorded_partner::build_links( demo, has_meetings ? &meetings : nullptr, has_io ? &io : nullptr, &runner, &partner );
		return has_meetings && has_io;
	}
}
