#pragma once

#include "bridge/bridge_logic.h"
#include "demo_files/demo_gates.h"
#include "demo_files/demo_positions.h"
#include "demo_files/demo_robot_track.h"
#include "demo_files/demo_usercmds.h"
#include "demos/demo_values.h"
#include "game_state.h"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

// a run's player on the run's server clock: where they were, what they saw and pressed at a tick, and
// where a player of ours is placed for it. to_run_clock comes first; path_at and view_at then answer.
namespace p2sr::recorded_partner {
	// -- places and views --

	inline vector_t raised( const vector_t& at, float height ) noexcept {
		return { at.m_x, at.m_y, at.m_z + height };
	}

	inline vector_t offset_by( const vector_t& at, const vector_t& way, float times = 1.0f ) noexcept {
		return { at.m_x + way.m_x * times, at.m_y + way.m_y * times, at.m_z + way.m_z * times };
	}

	// how far apart two places are, in units.
	inline float apart( const vector_t& one, const vector_t& other ) noexcept {
		const float x = one.m_x - other.m_x, y = one.m_y - other.m_y, z = one.m_z - other.m_z;
		return std::sqrt( x * x + y * y + z * z );
	}

	// the way a view's angles face.
	vector_t forward_of( const vector_t& angles ) noexcept;

	// the view, pitch and yaw, from one place toward another.
	vector_t facing( const vector_t& from, const vector_t& to ) noexcept;

	// a view turned toward another, by at most most degrees in pitch and yaw.
	vector_t turned_toward( const vector_t& from, const vector_t& to, float most ) noexcept;

	// how far apart two views are, in degrees: the larger of the pitch's and
	// the yaw's (around the circle) differences.
	float view_apart( const vector_t& one, const vector_t& other ) noexcept;

	// part of the way from one view to another (0 to 1), the yaw the short way around.
	vector_t view_between( const vector_t& from, const vector_t& to, float part ) noexcept;

	// -- the run's server clock --

	inline constexpr float ticks_per_second{ 60.0f };

	// how long a board demo goes on after its run, in ticks.
	inline constexpr std::int32_t demo_tail{ 16 };

	// the most ticks one server step of a driven player spans: the server's frame (two in single player),
	// or its newest command behind the server's tick. a longer one was a hitch, not the game's pace.
	inline constexpr std::int32_t max_step{ 4 };

	// the run's server tick where it starts when the demo doesn't have its timer: demo_tail and the run's
	// final time before the last packet. -1 without any packet.
	// the first packet's without a time, when the demo starts later than that, and for a guest that
	// recorded on after its run (its demo starts with the run).
	std::int32_t run_start_tick( const std::vector< demos::server_tick_t >& ticks, std::int32_t final_ticks,
	                             bool guest ) noexcept;

	// the run's server tick for ours: as far into the run as the server is
	// past start_tick, the tick of ours that stands for the run's start.
	std::int32_t run_tick_for( std::int32_t server_tick, std::int32_t start_tick, std::int32_t run_start ) noexcept;

	// puts a demo's commands and moments on the run's server clock, each sorted by it (the file's order
	// among equal ones).
	// a command's tick becomes the one the run's server ran it on: its tick_count and the lag
	// (demos::command_lag: a guest's ran a round trip late). a moment's is that of the command before it.
	// commands of another slot or without a tick_count, and moments before any command, are left out.
	void to_run_clock( std::vector< demos::demo_usercmd_t >& commands, std::vector< demos::demo_moment_t >& moments,
	                   std::int32_t lag = 0 );

	// -- where the run was --

	// moments further apart than this, in ticks, weren't sent in between
	// (a load): no path is made up between them.
	inline constexpr std::int32_t max_moment_gap{ 30 };

	// a placement further than this from where the player is, in units for each tick since the last, is a
	// teleport (a portal, a skip), drawn without the motion in between. nearer it is drawn smoothly.
	inline constexpr float jump_reach{ 64.0f };

	struct path_t {
		vector_t m_position;
		vector_t m_velocity;
		vector_t m_angles;
		bool     m_portal;  // on its way across a portal
	};

	// the step from one moment to the next is one a path is drawn along: neither
	// a portal nor a gap.
	bool drawn_step( const demos::demo_moment_t& from, const demos::demo_moment_t& to ) noexcept;

	// the run's velocity at a moment (an index into moments): its change across the moments either side,
	// or the one step on one side next to a portal, a gap or an end. the moment's own with neither.
	vector_t moment_velocity( const std::vector< demos::demo_moment_t >& moments, std::size_t index ) noexcept;

	// where the run had the player at a tick, as p2-practice fills in a run's path. exact on a moment; the
	// angles are the moment before's; false without any moment.
	// between two (a guest's demo has one every 3 or 4 ticks) a curve through both with the velocity at
	// each, on no axis past either.
	// across a portal (drawn_step says no) each side goes on with its own velocity, the near one up to
	// half the step. the first moment before the first, the last after the last, and the one before past a gap.
	bool path_at( const std::vector< demos::demo_moment_t >& moments, std::int32_t tick, path_t& path ) noexcept;

	// the same between two ticks, as the client draws the player between its positions: part of the way
	// from one tick's place to the next's. across a portal, the place of the tick before.
	bool path_at( const std::vector< demos::demo_moment_t >& moments, double tick, path_t& path ) noexcept;

	// marks a robot's portal trips (its track's m_trips) on its moments: within max_step of each, every step
	// that is shorter through a pair of portals than straight, or longer than jump_reach a tick.
	// speed alone can't tell: a guest's moments are 3 ticks apart or more, and a trip can be slower than a
	// player can move (Turret Assassin's orange goes 135 units in 3 at 677).
	void mark_trips( std::vector< demos::demo_moment_t >& moments, const std::vector< std::int32_t >& trips,
	                 const std::vector< demos::gate_t >& gates ) noexcept;
	void mark_trips( demos::robot_track_t& track, const std::vector< demos::gate_t >& gates ) noexcept;

	// leaving the ground, the run's velocity barely rises for a tick or two, and the game puts a player it
	// finds a little above the floor and not rising fast back down.
	// so the rise it makes since before is taken when that is faster, unless it is a portal
	// (jump_reach in a tick).
	void give_rise( path_t& path, const path_t& before ) noexcept;

	// -- what the run saw --

	// what the run's player saw at a tick of the run's clock: the view of the packet after its command there,
	// which has a portal's turn and the server's own view changes. false before the first command.
	// between a guest's packets, its command's angles (the last at or before the tick). moments_lag is
	// how much later than its moments a demo's commands run (demos::command_lag).
	bool view_at( const std::vector< demos::demo_usercmd_t >& commands,
	              const std::vector< demos::demo_moment_t >& moments, std::int32_t moments_lag, std::int32_t tick,
	              vector_t& angles ) noexcept;

	// the same between two ticks. the view goes from one packet's to the next's when they are at most
	// max_step apart; across a portal it is the next's at once.
	bool view_at( const std::vector< demos::demo_usercmd_t >& commands,
	              const std::vector< demos::demo_moment_t >& moments, std::int32_t moments_lag, double tick,
	              vector_t& angles ) noexcept;

	// the tick, with its fraction, that the client draws its player at: between the last two positions the
	// server sent, step ticks apart (2 in single player, where the server runs two ticks a frame).
	// so a step behind the newest plus the seconds since it came, never past it.
	double drawn_tick( std::int32_t newest, std::int32_t step, float since ) noexcept;

	// -- placing a player --

	// a player is this wide and this tall standing, this tall crouched.
	inline constexpr float player_width{ 32.0f };
	inline constexpr float player_height{ 72.0f };
	inline constexpr float ducked_height{ 36.0f };

	// how high a player's eye and its middle are above its feet, standing.
	inline constexpr float eye_height{ 64.0f };
	inline constexpr float ducked_eye_height{ 28.0f };
	inline constexpr float middle_height{ 36.0f };

	// where a player is placed at position (its feet) when the other player is in the way there: out of
	// them the shortest way across or up and down, as a partner who runs into you gives way.
	// the place itself when they aren't in each other or the other isn't known.
	vector_t clear_of( const vector_t& position, bool ducked, const player_state_t& other ) noexcept;

	// the same for a partner with a body (partner_body.h), whose narrower sweep stops it at them: only the
	// rest of its width, sideways, never up or down. a player who walks into it moves it no further.
	vector_t beside( const vector_t& position, bool ducked, const player_state_t& other ) noexcept;

	// -- a recorded command --

	// the buttons of a shot or use.
	inline constexpr std::uint32_t fire_buttons{ button_attack | button_attack2 | button_use };

	// a recorded command presses attack, attack2 or use, which the one before
	// it (null for none) didn't hold.
	bool fires( const demos::usercmd_t& command, const demos::usercmd_t* before ) noexcept;

	// a recorded command's inputs for the engine. the weapon stays the player's own: it names an entity of
	// the recording's game, as what it uses does (Replay::use_ours).
	void command_from( const demos::usercmd_t& recorded, player_command_t& command ) noexcept;
}
