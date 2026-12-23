#pragma once

#include "game_state.h"
#include "robot.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// where the recording player's origin (feet) was on each recorded tick of a
// Portal 2 demo, for split times and ghosts: call read_positions( ), then
// keep_run( ). and the ticks a demo's packets have: its own, the server's and
// the first. docs/re/engine_events.md has the file's layout.
namespace p2sr::demos {
	struct frame_t;  // demo_reader.h

	// -- positions --

	struct demo_position_t {
		std::int32_t m_tick;
		vector_t     m_origin;
	};

	// the positions of every packet frame at tick 0 or later, in file order.
	// false for a file that isn't a Portal 2 demo or ends inside a frame;
	// positions then holds what was read before the error.
	bool read_positions( const std::uint8_t* bytes, std::size_t size, std::vector< demo_position_t >& positions );

	// the same from a file (UTF-8 path). Reads the whole file: not for the
	// game thread's frame path.
	bool read_positions_file( const std::string& path, std::vector< demo_position_t >& positions );

	// -- the run in it --

	// the longest a demo starts after its run, in ticks: longer than any
	// elevator ride. one missing more isn't of the whole run.
	inline constexpr std::int32_t max_late_start{ 900 };

	// the run on its own timeline: a demo ends with its run, so the final
	// time says where it began. a coop demo starts before that (its players
	// load in and drop first) and loses what comes before; one started late,
	// some way into the elevator (docs/re/ghost.md), waits at its first
	// position. the first position is then at the run's start. nothing
	// changes without a time.
	void keep_run( std::vector< demo_position_t >& positions, std::int32_t final_ticks );

	// the same with the demo's tick the run started on known (a single
	// player demo's own timer says it, demo_runner.h): the run's start is
	// the first position.
	void keep_run_from( std::vector< demo_position_t >& positions, std::int32_t start );

	// -- whose demo it is --

	// the robot of the player who recorded a coop demo, from the player slot
	// the server gave them (docs/re/ghost.md); none for a single player demo.
	// the file version reads the file's start only.
	robot_t recorded_robot( const std::uint8_t* bytes, std::size_t size );
	robot_t recorded_robot_file( const std::string& path );

	// -- the server's ticks --

	// a packet's tick in the demo and the server's tick it holds. demos of the
	// same run from both coop players share the server's ticks; a demo's own
	// skip where its game waited, so they don't map one to one.
	struct server_tick_t {
		std::int32_t m_tick;
		std::int32_t m_server;
		std::int32_t m_acknowledged{ };  // the newest command (by its number) the server had run by then
	};

	// the server's tick in a packet frame; false when the packet starts with
	// another message.
	bool packet_server_tick( const frame_t& frame, std::int32_t& tick ) noexcept;

	// every packet's, in file order; empty for a demo that can't be read. the
	// file version reads the whole file: never per frame.
	//
	// about one in five starts with a text, a sound or an effect: only with every
	// are those in too. command_lag goes by the fewest ticks late, which they pull
	// below the real lag.
	void read_server_ticks( const std::uint8_t* bytes, std::size_t size, std::vector< server_tick_t >& ticks,
	                        bool every = false );
	void read_server_ticks_file( const std::string& path, std::vector< server_tick_t >& ticks );

	// the server's tick of the demo's last packet, also when a text or a sound
	// comes before it; -1 without any.
	std::int32_t last_server_tick( const std::uint8_t* bytes, std::size_t size );

	// the demo's tick at the packet nearest to a server tick; -1 without any.
	std::int32_t demo_tick_at( const std::vector< server_tick_t >& ticks, std::int32_t server_tick ) noexcept;

	// -- where its playback starts --

	// the tick of the demo's first packet after its sync tick with a tick
	// above 0: where its recording's tick pairs start (the demo start fix,
	// demo_start.h). false, with tick -1, when the file has none or
	// isn't a Portal 2 demo. The file version reads the whole file: once
	// per demo played, never per frame.
	bool first_packet_tick( const std::uint8_t* bytes, std::size_t size, std::int32_t& tick );
	bool first_packet_tick_file( const std::string& path, std::int32_t& tick );
}
