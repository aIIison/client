#pragma once

#include "bridge/bridge_logic.h"
#include "callback.h"
#include "demo_files/demo_carried.h"
#include "demo_files/demo_carriers.h"
#include "demo_files/demo_gates.h"
#include "demo_files/demo_lag.h"
#include "demo_files/demo_lasers.h"
#include "demo_files/demo_positions.h"
#include "demo_files/demo_presses.h"
#include "demo_files/demo_runner.h"
#include "demo_files/demo_signals.h"
#include "demo_files/demo_usercmds.h"
#include "demos/demo_values.h"
#include "events.h"
#include "game_state.h"
#include "partner_body.h"
#include "partner_links.h"
#include "partner_relations.h"
#include "robot.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <string>
#include <thread>
#include <vector>

// one player driven from a demo's recorded inputs: the recorded
// partner's replay, on its own so that
// another player can be driven the same way (the test mode's
// p2sr_test_drive). A Replay reads one demo on a thread of its own, puts its
// commands and positions on the run's server clock, and from a level's start
// feeds them to one split-screen player through the engine's command source.
// As p2-practice plays a partner, the player is placed on its
// run every tick, clear of the other player; from there the game runs its
// command, for its next step, crouch, view, shots and uses. Its pings and taunts are
// sent and what it drops is put on the run's path. Without the engine's
// placement it doesn't play at all (fail closed). Its owner says when the
// level starts and when the challenge mode timer starts (the run's own start), and follows it once a frame. Nothing
// allocates per frame.
namespace p2sr::recorded_partner {
	// the buttons of a shot or use.
	inline constexpr std::uint32_t fire_buttons{ button_attack | button_attack2 | button_use };

	// ---- the timeline: the run's server clock ---------------------------------

	// how long a board demo goes on after its run, in ticks.
	inline constexpr std::int32_t demo_tail{ 16 };

	// the run's server tick where it starts when the demo doesn't have its
	// timer (m_timer_start is the timer's own): a demo ends demo_tail ticks
	// after its run, so its last packet's server tick less those and the
	// run's final time. the first packet's without a time or when the demo
	// starts later than that, and for a guest that recorded on after its run:
	// its demo starts with the run. -1 without any.
	std::int32_t run_start_tick( const std::vector< demos::server_tick_t >& ticks, std::int32_t final_ticks,
	                             bool guest ) noexcept;

	// the run's server tick for ours: as far into the run as the server is
	// past start_tick, the tick of ours that stands for the run's start.
	std::int32_t run_tick_for( std::int32_t server_tick, std::int32_t start_tick, std::int32_t run_start ) noexcept;

	// puts a demo's commands and moments on the run's server clock: a
	// command's tick becomes the tick the run's server ran it on, its
	// tick_count plus lag (demos::command_lag: a guest's ran a round trip
	// late), a moment's the tick of the command before it, each sorted
	// by it (the file's order among equal ones). commands of another slot or
	// without a tick_count, and moments before any command, are left out.
	void to_run_clock( std::vector< demos::demo_usercmd_t >& commands, std::vector< demos::demo_moment_t >& moments,
	                   std::int32_t lag = 0 );

	// moments further apart than this, in ticks, weren't sent in between
	// (a load): no path is made up between them.
	inline constexpr std::int32_t max_moment_gap{ 30 };
	// the step from one moment to the next is one a path is drawn along: neither
	// a portal nor a gap.
	bool drawn_step( const demos::demo_moment_t& from, const demos::demo_moment_t& to ) noexcept;
	// where the run had the player at a tick, as p2-practice fills in a
	// run's path: exact on a moment; between two (a guest's demo has
	// one every 3 or 4 ticks) a curve through both with the velocity at each
	// (moment_velocity), on no axis past either, the velocity in between
	// going from one to the other. across a portal (a step faster than a
	// player can move, or one marked m_portal) each side goes on with its
	// own velocity, the near one up to half the step, with m_portal. the
	// angles of the moment before. the first moment before the first, the
	// last after the last, the moment before past a gap; false without any.
	struct path_t {
		vector_t m_position;
		vector_t m_velocity;
		vector_t m_angles;
		bool     m_portal;
	};
	bool path_at( const std::vector< demos::demo_moment_t >& moments, std::int32_t tick, path_t& path ) noexcept;
	// the run's velocity at a moment (an index into moments): its change
	// across the moments either side, or the one step on one side next to a
	// portal, a gap or an end; the moment's own with neither.
	vector_t moment_velocity( const std::vector< demos::demo_moment_t >& moments, std::size_t index ) noexcept;
	// marks a robot's portal trips (its track's m_trips) on its moments: within
	// max_step of each, every step that is shorter through a pair of portals than
	// straight, or longer than jump_reach a tick. a guest's moments are 3 ticks
	// apart or more, so a trip isn't always faster than a player can move (Turret
	// Walls; Turret Assassin's orange goes 135 units in 3 at 677, Bridge
	// Fling's 590 in 11 at 672).
	void mark_trips( std::vector< demos::demo_moment_t >& moments, const std::vector< std::int32_t >& trips,
	                 const std::vector< demos::gate_t >& gates ) noexcept;
	void mark_trips( demos::robot_track_t& track, const std::vector< demos::gate_t >& gates ) noexcept;
	// leaving the ground, the run's velocity barely rises for a tick or two,
	// and the game finding the player a little above the floor and not
	// rising fast puts it back down: the rise it makes since before is taken
	// when that is faster, unless it is a portal (jump_reach in a tick).
	void give_rise( path_t& path, const path_t& before ) noexcept;
	// a placement further than this from where the player is, in units for
	// each tick since the last, is a teleport, drawn without the motion in
	// between (a portal, a skip); nearer it is drawn smoothly.
	inline constexpr float jump_reach{ 64.0f };
	// a player is this wide and this tall standing, this tall crouched.
	inline constexpr float player_width{ 32.0f };
	inline constexpr float player_height{ 72.0f };
	inline constexpr float ducked_height{ 36.0f };
	// where a player is placed at position (its feet; crouched when ducked)
	// when the other player is in the way there: as a partner who runs into
	// you, it gives way, out of them the shortest way across or up and down;
	// the place itself when they aren't in each other or the other isn't
	// known.
	vector_t clear_of( const vector_t& position, bool ducked, const player_state_t& other ) noexcept;
	// the same for a partner with a body (partner_body.h), whose narrower
	// sweep stops it at them: only the rest of its width, sideways, never up
	// or down. a player who walks into it moves it no further.
	vector_t beside( const vector_t& position, bool ducked, const player_state_t& other ) noexcept;

	// a shot of the player's own moves a portal of its pair; with the other
	// player going into that pair, our shot can come a tick or two off the
	// run's order (Doors' orange portal 2 at 564, Infinifling's
	// orange portal 1 at 761). the shot waits, as Replay::shot_until has
	// it, for at most shot_wait_most ticks (within outcome_late, so it
	// still counts as the run's portal).
	inline constexpr std::int32_t shot_wait_most{ 4 };
	// the other player is going into a portal at portal: their middle
	// closing on it, from no further than shot_wait_reach, fast enough to
	// be within portal_mouth (half a portal's height) of it in
	// shot_wait_most ticks. moving away, they are coming out of it.
	// (Doors' blue at 562 has its feet 34 units below the floor portal, its
	// middle 10 units from the portal's.)
	inline constexpr float shot_wait_reach{ 128.0f };
	inline constexpr float portal_mouth{ 56.0f };
	bool                   going_into( const player_state_t& other, const vector_t& portal ) noexcept;

	// a recorded command presses attack, attack2 or use, which the one before
	// it (null for none) didn't hold.
	bool fires( const demos::usercmd_t& command, const demos::usercmd_t* before ) noexcept;

	// a recorded command's inputs for the engine (the weapon stays the
	// player's own: it names an entity of the recording's game, as what it
	// uses does: Replay::use_ours).
	void command_from( const demos::usercmd_t& recorded, player_command_t& command ) noexcept;

	// the most ticks one server step of a driven player spans: the server's
	// frame (two ticks in single player), or its newest command behind the
	// server's tick. a longer one was a hitch, not the game's pace.
	inline constexpr std::int32_t max_step{ 4 };
	inline constexpr float        ticks_per_second{ 60.0f };

	// what the run's player saw at a tick of the run's clock: the
	// view of the packet after its command there, which has a portal's turn
	// and the server's own view changes; between a guest's packets, its
	// command's angles (the last at or before the tick). moments_lag is how
	// much later than its moments a demo's commands run
	// (demos::command_lag). false before the first command.
	bool view_at( const std::vector< demos::demo_usercmd_t >& commands,
	              const std::vector< demos::demo_moment_t >& moments, std::int32_t moments_lag, std::int32_t tick,
	              vector_t& angles ) noexcept;

	// how far apart two views are, in degrees: the larger of the pitch's and
	// the yaw's (around the circle) differences.
	float view_apart( const vector_t& one, const vector_t& other ) noexcept;

	// part of the way from one view to another (0 to 1): the yaw the short
	// way around.
	vector_t view_between( const vector_t& from, const vector_t& to, float part ) noexcept;

	// view_at and path_at between two ticks: the run's view and place
	// part of the way from one tick to the next, as the client draws them
	// between its positions. across a portal, the place of the tick before.
	// the view goes from one packet's to the next's when they are at most
	// max_step apart, across a portal the next's at once.
	bool view_at( const std::vector< demos::demo_usercmd_t >& commands,
	              const std::vector< demos::demo_moment_t >& moments, std::int32_t moments_lag, double tick,
	              vector_t& angles ) noexcept;
	bool path_at( const std::vector< demos::demo_moment_t >& moments, double tick, path_t& path ) noexcept;

	// the tick, with its fraction, that the client draws its player at:
	// it shows the player between the last two positions the
	// server sent, step ticks apart (2 in single player, where the server
	// runs two ticks a frame), so a step behind the newest (newest) plus
	// the seconds since it came, never past it.
	double drawn_tick( std::int32_t newest, std::int32_t step, float since ) noexcept;

	// ---- pings, countdowns and taunts -----------------------------------

	// a signal of the run as the console line the player plays it with.
	struct partner_signal_t {
		std::int32_t m_tick;  // the run's server tick
		std::string  m_command;
	};

	// how far behind its tick a signal still plays (after a jump it doesn't).
	inline constexpr std::int32_t signal_late_ticks{ 3 };
	// how far a ping without a place looks for one, in units.
	inline constexpr float point_reach{ 8192.0f };

	// the console line for one of the demo's signals, sent as the
	// split-screen player slot (0, 1): a ping or a taunt as cmd<n> signify or
	// taunt, as the game's own menus send them (docs/re/coop.md). a ping
	// whose place the demo doesn't have looks along angles (the run's view
	// at its tick) from the player's eye with a VScript trace, which then
	// sends the ping. false for a signal the game wouldn't take.
	bool signal_command( const demos::demo_signal_t& signal, std::int32_t slot, const vector_t& angles,
	                     std::string& command );

	// the first signal at or after a tick; signals in tick order.
	std::size_t first_signal( const std::vector< partner_signal_t >& signals, std::int32_t tick ) noexcept;

	// ---- what the player carried --------------------------------------------

	// an object the run's player let go of: the run's ticks it is put on
	// its recorded path, from the first tick after the last packet that had
	// it in hand to where it came to rest, and the path from that last
	// packet on. the entity in our game is found at its first tick. where it
	// rests is compared with the run's at m_check.
	struct partner_drop_t {
		std::int32_t                        m_entity;  // the run's index
		std::int32_t                        m_from;
		std::int32_t                        m_to;
		std::int32_t                        m_check;
		std::vector< demos::demo_moment_t > m_path;
		std::int32_t                        m_ours{ -2 };  // our index; -1 none, -2 not looked for yet
		bool                                m_checked{ };  // its rest compared with the run's
	};

	// an object of the run that fell with nobody's hand in it (falls.h), from the
	// tick it left its place or was made until it lay still.
	struct partner_fall_t {
		std::int32_t                        m_entity;  // the run's index
		std::vector< demos::demo_moment_t > m_path;
		bool                                m_lay{ };      // it lay before, not made in the air
		std::int32_t                        m_ours{ -1 };  // our index while it is on the way
		std::int32_t                        m_at{ };       // the tick of the way it is at
		vector_t                            m_off{ };      // and how far from it, easing away
		std::int32_t                        m_easing{ };
	};

	// how far our object may be from the run's to be taken for it, in units:
	// a hold in our game ends some way from the run's.
	inline constexpr float match_reach{ 96.0f };
	// how far our object in the run's own index may be: an object made
	// during the run (a dropper's cube) comes some ticks later in our game
	// than in the run, still falling when the run took it (Buttons' 225
	// units above).
	inline constexpr float own_reach{ 512.0f };
	// the edicts looked through for it.
	inline constexpr std::int32_t max_entity_index{ 2048 };
	// how long after its rest a dropped object's place is compared with the
	// run's, and how long at least before the run's player picks it up
	// again (ours may press a few ticks sooner).
	inline constexpr std::int32_t rest_check_ticks{ 60 };
	inline constexpr std::int32_t pickup_margin{ 8 };

	// a class a player can pick up: cubes, physics props, turrets and balls.
	bool carriable( const char* class_name ) noexcept;

	// the drops of what the demo's player carried, in drop order: one held to
	// the end, or without a place after its last packet in hand, has none.
	void drops_from( const std::vector< demos::carried_t >& carried, std::vector< partner_drop_t >& drops );

	// one of our server's entities by index; false for none.
	using entity_fn_t = bool ( * )( void* context, std::int32_t index, server_entity_t& entity );

	// our entity for the run's object at a tick where the run had it at
	// position: the one in the run's own index when it can be carried and is
	// within reach or own_reach, else the nearest such within reach; -1 for
	// none.
	std::int32_t match_entity( std::int32_t recorded, const vector_t& position, entity_fn_t entity, void* context,
	                           float reach = match_reach );

	// the first drop whose rest isn't checked by a tick; drops in order.
	std::size_t first_drop( const std::vector< partner_drop_t >& drops, std::int32_t tick ) noexcept;

	// an object the run's player held: from the first packet it is
	// held in to the first it isn't (the demo's end when held to it), and
	// where it was in each packet in hand. while the run holds it, ours is
	// kept in front of the player as the run held its own (Replay's
	// held sync): through a portal of its own that didn't land in our game
	// the player is moved past the wall, and what it holds would stay
	// behind it (Bridge Testing's ball, which opens the first door once it
	// is taken in by the laser's socket).
	struct partner_held_t {
		std::int32_t                        m_entity;  // the run's index
		std::int32_t                        m_from;
		std::int32_t                        m_to;
		std::vector< demos::demo_moment_t > m_path;
		std::int32_t                        m_ours{ -2 };  // our index; -1 none, -2 not looked for yet
		std::int32_t                        m_off{ };      // ticks in a row ours was away from the player's hands
		std::int32_t m_moved{ -1 };  // the run's last tick it moved before the pickup (carried_t::m_moved)
		std::vector< demos::demo_moment_t >
		     m_coming{ };      // caught in flight: its places before the pickup (carried_t::m_coming)
		char m_name[ 64 ]{ };  // its m_iName (carried_t::m_name)
		bool m_guessed{ };     // its path is a guess (carried_t::m_guessed)
		bool m_flown{ };       // ours was put on its flight this level (Replay::fly)
	};

	// the spans the demo's player held something, in pickup order.
	void held_from( const std::vector< demos::carried_t >& carried, std::vector< partner_held_t >& held );

	// a laser's beam end this near what the run held is on it:
	// a reflection cube's middle is 27 units from where a beam meets it.
	inline constexpr float laser_reach{ 48.0f };
	// the strikes, by tick, whose beam end was on what the run held then
	// (laser_reach): what the run's held object turned on those ticks
	// happened on its laser's thinks (Turret Ninja's reflection cube, whose
	// beam burns turret_1 on one think and turret_2 on the next).
	void strikes_on_held( std::vector< demos::laser_strike_t >& strikes, const std::vector< partner_held_t >& held );

	// how high a player's eye and its middle are above its feet, standing.
	inline constexpr float eye_height{ 64.0f };
	inline constexpr float ducked_eye_height{ 28.0f };
	inline constexpr float middle_height{ 36.0f };
	// where an object the run's player at then held at object is held by a
	// player at to: the same distance from its eye, along its view.
	vector_t held_in_front( const path_t& then, const vector_t& object, const path_t& to ) noexcept;

	// an object made during the run (a dropper's cube) has no places in
	// the demo: its class's baseline comes in a string table update, which
	// the demo reader doesn't read. while held, it is taken to be
	// held_distance in front of the player's eye (moments), one place for
	// each of the player's moments in hand.
	inline constexpr float held_distance{ 64.0f };
	void guess_held_path( const std::vector< demos::demo_moment_t >& moments, demos::carried_t& carried );

	// ---- what the run did to the world ---------------------------------------

	// one thing the run's player did to the world: a button it pressed by
	// touch (and let go of again) or by use, an object it picked up or
	// dropped, a portal it placed.
	enum class outcome_kind_t : std::uint8_t {
		press,    // a floor button went down under it
		release,  // and came up again as it left
		use,      // a pedestal or wall button it used
		pickup,
		drop,
		portal,
	};

	// an outcome on the run's clock, with what it was done to, and what came
	// of it in our game since the level started.
	struct partner_outcome_t {
		std::int32_t   m_tick;  // the server tick of the run's first packet that has it
		outcome_kind_t m_kind;
		std::int32_t   m_entity;           // the run's index; -1 for a portal
		char           m_name[ 96 ];       // a button's targetname; a portal's gate name ("orange portal 1")
		vector_t       m_position;         // the button's, the object's or the portal's place in the run
		std::int32_t   m_portal;           // a portal's 1 or 2
		vector_t       m_angles;           // a portal's facing in the run
		std::int32_t   m_landed{ -1 };     // our server tick it happened on in our game; -1 not yet
		std::int32_t   m_delivered{ -1 };  // our server tick it was done for the player; -1 not
		bool           m_echoed{ };        // what was done was heard back (relay_heard)
		bool           m_missed{ };        // neither: it couldn't be done
		std::int32_t   m_armed{ -1 };      // the run's tick its relay was last looked for
		bool           m_misplaced{ };     // a portal: our shot put it elsewhere in its turn
		std::int32_t   m_needed{
            -1 };  // a portal: the track tick of the first step that goes through it; -1 none (build_body)
		// a portal: how far m_position is from the run's place, clear of a portal the partner still needs
		vector_t     m_beside{ };
		std::int32_t m_shot{ -1 };  // a portal: the run's tick our shot of it was made on; -1 not yet
	};

	// how far, in the run's ticks, an outcome in our game may come before the
	// run's packet that has it, and after it before it is done for the
	// player: the run's own moment lies up to a guest's packet step (3 or 4
	// ticks) before its packet.
	inline constexpr std::int32_t outcome_early{ 6 };
	inline constexpr std::int32_t outcome_late{ 6 };
	// a portal our shot put more than portal_reach from the run's place in
	// its turn is placed for the player on the run's tick, not outcome_late
	// after it (Doors' orange portal 1 at 545, shot from inside the
	// floor portal, landed 687 units off; placed 8 ticks late, blue came out
	// of it after orange's next shot had moved the pair).
	bool misplaced( const partner_outcome_t& outcome, std::int32_t portal, const vector_t& position,
	                std::int32_t tick ) noexcept;
	// a step is asked for a tick before it, and ahead of that tick's outcomes:
	// what it needs of them is done this many ticks before it.
	inline constexpr std::int32_t step_lead{ 2 };
	// the track tick an outcome that didn't happen by itself is done on: outcome_late
	// after the run's.
	// - a portal its own path goes through no later than that step needs, once
	//   its shot had its tick. it is there the tick after its shot: once ours is
	//   made and it isn't, it missed, and waiting longer only makes the portal late
	//   (14 of the records' guests' came 0.1 s after the run's).
	// - a floor button the tick after the run's: our own foot was never later in
	//   the records, and more would mix up a button let go of and pressed again
	//   (Fling Crushers' orange, off it from 683 to 687, where our smoothed path
	//   stays on it).
	std::int32_t due_tick( const partner_outcome_t& outcome ) noexcept;
	// how long before its press can be seen a shot is fired, in ticks
	// (press_act).
	inline constexpr std::int32_t shot_span{ 4 };
	// how far a shot's view may be off the line from its eye to where it lands, in degrees:
	// further off it went through a portal.
	inline constexpr float straight_shot{ 10.0f };
	// the run's ticks before an outcome its entity is set up to say when it
	// happens in our game (Replay's relay).
	inline constexpr std::int32_t outcome_arm{ 30 };
	// a floor button went down under the run's player when the player's middle
	// or what it held was this near it, in units, and nearer than the other player.
	inline constexpr float touch_reach{ 96.0f };
	// a button went down from the run's player's use when its eye was this
	// near it, in units, within use_lead ticks after the use.
	inline constexpr float        use_reach{ 192.0f };
	inline constexpr std::int32_t use_lead{ 12 };
	// how far a use reaches from the eye to what it uses at a run tick:
	// straight, or through a pair of portals open then (the run's gates),
	// from the eye to one and from the other to it. a use goes through
	// portals: Buttons' two lower race_buttons are used through the
	// floor portals beside them. entry and exit are set to the pair's two
	// when through them is shorter.
	float use_distance( const std::vector< demos::gate_t >& gates, std::int32_t tick, const vector_t& eye,
	                    const vector_t& target, const demos::gate_t** entry = nullptr,
	                    const demos::gate_t** exit = nullptr ) noexcept;

	// an object the run held is put back in the player's hands (Replay's
	// held sync) once ours has been this far from there, in units, for
	// held_grace ticks in a row: the run's packets are 3 or 4 ticks apart,
	// and a portal moves the player and what it holds at once.
	inline constexpr float        held_reach{ 128.0f };
	inline constexpr std::int32_t held_grace{ 4 };

	// the outcome's kind as a word: press, release, use, pickup, drop, portal.
	const char* outcome_kind_name( outcome_kind_t kind ) noexcept;
	// it is something going down (pressed, used, picked up), not coming up.
	bool outcome_down( outcome_kind_t kind ) noexcept;
	// whose portals a robot's are: blue's fired by player 1, orange's by 2;
	// 0 for none.
	std::int32_t portal_owner( robot_t robot ) noexcept;
	// the VScript expression for the split-screen player slot's (0, 1) entity.
	const char* player_script( std::int32_t slot ) noexcept;

	// the console line that has our game say when an outcome's entity does
	// it (its OnPressed and OnUnPressed, or OnPhysGunPickup and
	// OnPhysGunDrop): an input on the relay entity (outcome_relay, made by
	// the line if it isn't there) with "p2sr <slot> <the run's index> <1 or
	// 0>" as its parameter (relay_heard). our entity is the button named
	// as in the run nearest its place, or the object or unnamed button of
	// class nearest at. false for a portal, which our game says itself.
	inline constexpr const char* outcome_relay{ "p2sr_outcome" };
	bool relay_command( const partner_outcome_t& outcome, std::int32_t slot, const char* class_name, const vector_t& at,
	                    std::string& command );
	// an input heard in our game that is the relay's: the slot, the run's
	// entity and whether it went down (pressed, picked up) or up.
	bool relay_heard( const char* target, const char* input, const char* parameter, std::int32_t& slot,
	                  std::int32_t& entity, bool& down ) noexcept;
	// the console line that does an outcome for the player slot in our game
	// as the run's player did it, with the player as the activator: PressIn
	// or PressOut on a floor button, Use on a button or on the object (of
	// class, at at) to pick it up, the player's ForceDropPhysObjects to drop
	// what it holds. false for a portal.
	bool deliver_command( const partner_outcome_t& outcome, std::int32_t slot, const char* class_name,
	                      const vector_t& at, std::string& command );

	// ---- the run's portals ---------------------------------------------------

	// a portal the player placed in our game (0 the pair's first, 1 its
	// second) on the run's tick is the run's portal outcome: the same one of
	// the pair, within portal_reach of the run's place, from outcome_early
	// before the run's tick to outcome_late after it.
	bool portal_lands( const partner_outcome_t& outcome, std::int32_t portal, const vector_t& position,
	                   std::int32_t tick ) noexcept;

	// where our game last placed one of the player's own portals since the
	// level started; not known before its first placement there.
	struct own_portal_t {
		vector_t m_position;
		bool     m_known;
	};

	// the prop_portal of the player slot's (0, 1) own pair, 1 or 2:
	// the one whose linkage group is the player's portal gun's, with that
	// number (m_bIsPortal2), the first by index; -1 for none, or when the
	// game doesn't say (docs/re/portal_placement.md). a pair's portals
	// exist from the level's start, at the world's origin until first
	// placed, and one of them may be the map's own (Bridge Testing's
	// orange portal 1).
	std::int32_t linked_portal( entity_fn_t entity, void* context, std::int32_t slot, std::int32_t portal );

	// what becomes of a portal of the run's once its turn is past
	// (outcome_late): its own shot landed it, or the player's own portal of
	// that pair is moved to the run's place and facing: the one of its
	// linkage group (linked, from linked_portal), else the one where our
	// game last placed it (place); with neither it is missed.
	enum class portal_fallback_t : std::uint8_t {
		landed,
		linked,
		place,
		no_portal,
	};
	portal_fallback_t portal_fallback( const partner_outcome_t& outcome, const own_portal_t& ours,
	                                   std::int32_t linked ) noexcept;

	// how near where our game last placed it, in units, the player's own
	// portal is looked for.
	inline constexpr float portal_find_reach{ 8.0f };
	// the console line that moves the player's own portal to the run's place
	// and facing with its NewLocation input: the same step that ends a
	// placement by a shot, without the shot (docs/re/portal_placement.md).
	// linked: the prop_portal of that index; place: the prop_portal at
	// ours. false for any other outcome or fallback.
	bool place_portal_command( const partner_outcome_t& outcome, portal_fallback_t fallback, const own_portal_t& ours,
	                           std::int32_t linked, std::string& command );
	// the console line that takes the prop_portal of that index down.
	std::string close_portal_command( std::int32_t index );

	// ---- one demo, one player ---------------------------------------------------------

	// what a Replay plays, read from a demo: its commands and positions on
	// the run's clock, its signals and drops, the recording player's state
	// in each packet (its crouch, for the game tests), the run's start (its
	// timer's, when the demo has it) and the lag (-1: no packet tells), the
	// run's gates (from both demos of the run once the other's is
	// shared), and from its header the runner and the map.
	struct replay_demo_t {
		std::vector< demos::demo_usercmd_t > m_commands;
		std::vector< demos::demo_moment_t >  m_moments;
		std::vector< partner_signal_t >      m_signals;
		std::vector< partner_drop_t >        m_drops;
		std::vector< partner_fall_t >        m_falls;
		std::vector< demos::object_place_t > m_objects;  // where every cube and ball went in the demo (falls_from)
		std::vector< partner_held_t >        m_held;
		std::vector< demos::press_change_t > m_presses;       // the buttons' changes it saw
		std::vector< demos::press_change_t > m_host_presses;  // a guest's: the host's demo's (take_presses)
		std::vector< demos::taken_t >        m_host_taken;    // and what it saw this robot pick up
		std::vector< partner_outcome_t >     m_outcomes;      // what its player did to the world
		std::vector< std::int32_t >          m_deaths;        // the ticks its robot died on (its own track's)
		std::vector< demos::taken_t >        m_taken;         // what the other robot picked up
		std::vector< demos::runner_state_t > m_runner_states;
		std::vector< demos::gate_change_t >  m_gate_changes;
		std::vector< demos::gate_t >         m_gates;     // on the server's clock, like m_run_start
		std::vector< demos::carrier_use_t >  m_carriers;  // both robots' bridges and funnels, by tick
		std::vector< demos::bridge_box_t >   m_bridges;   // both demos' bridges' boxes, each demo's by tick
		std::vector< demos::laser_strike_t >
		                      m_strikes;  // both demos' lasers' strikes; on what it held, once loaded (strikes_on_held)
		std::vector< link_t > m_links;    // by block tick (build_links, partner_links.h)
		// on the ground or at rest in a funnel, so it can wait there, for each tick from 0 to its last moment
		// (build_body, partner_body.h)
		std::vector< bool >         m_on_ground;
		std::vector< bool >         m_rests;    // of those, at rest in a funnel
		std::vector< flight_t >     m_flights;  // off it, by tick (build_body)
		std::vector< body_item_t >  m_items;    // what its path needs of the world, by first tick (build_body)
		std::vector< std::int32_t > m_acts;     // the ticks before its shots and uses: it aims from there (build_body)
		std::vector< tie_t >        m_ties;     // by block tick (build_relations, partner_relations.h)
		std::vector< demos::track_moment_t >
		             m_runner_moments;  // where the run's runner was (build_body); none without their track
		std::int32_t m_run_start{ -1 };
		std::int32_t m_timer_start{ -1 };  // the run's timer's own start; -1 when the demo hasn't it
		std::int32_t m_timer_seen{ -1 };   // the last packet's tick that had the timer
		std::int32_t m_last_server{ -1 };  // the server's tick of its last packet
		bool         m_shared_timer{ };    // its timer's start is the other robot's demo's
		std::int32_t m_lag{ -1 };
		std::vector< demos::server_tick_t > m_packets;  // a guest's demo's (demos::ran_tick); none for a host's
		robot_t                             m_robot{ robot_t::none };  // the recording player's in coop
		char                                m_runner[ 64 ]{ };
		char                                m_map[ max_map_name ]{ };
	};

	// reads a demo's bytes for the split-screen player slot (its signals
	// are sent as that player). the run starts where its timer did, else
	// final_ticks (the run's time, 0 when it isn't known) before its end,
	// else at the demo's first packet. false when it has no commands,
	// positions or server ticks.
	bool read_replay( const std::uint8_t* data, std::size_t size, std::int32_t slot, std::int32_t final_ticks,
	                  replay_demo_t& demo );

	// how far apart the last commands (or packets) of two demos of one coop
	// run are at most, in ticks: a second.
	inline constexpr std::int32_t same_run_ticks{ 60 };

	// two demos' last commands (on their server clocks, -1 without any) are of
	// one run.
	bool same_run( std::int32_t last_command, std::int32_t other_last_command ) noexcept;

	// a coop run's two demos share the server's ticks, and a guest's has the
	// run's timer seldom or never, so it can miss that the timer was
	// stopped and started again. the demo that had the timer last knows its
	// last start: the demo takes the other robot's (other_start) when that one
	// had it later (other_seen) and is of the same run (other_last, its last
	// packet, within same_run_ticks of this one's). false, and the demo as it
	// was, otherwise.
	bool take_timer( std::int32_t other_start, std::int32_t other_seen, std::int32_t other_last,
	                 replay_demo_t& demo ) noexcept;
	// the same from the other demo's bytes.
	bool share_timer( const std::uint8_t* other, std::size_t size, replay_demo_t& demo );
	// the other robot's demo of the same run adds what it saw to the gates:
	// its view had what this one's didn't; its robot's bridges
	// and funnels; and its lasers' strikes: a host's packets
	// come every tick, a guest's don't. false, and the gates as they were, for a demo of
	// another run or one whose entities can't be read.
	bool share_gates( const std::uint8_t* other, std::size_t size, replay_demo_t& demo );

	// what the run's player did to the world, by tick, from the
	// demo's moments, commands, buttons (m_presses), what it held and its
	// robot's portals: each floor button that went down within touch_reach
	// of the player's middle or of what it held and nearer than the other
	// player (other's moments; null: no check), and its coming up again; for
	// each use, the nearest button that went down within use_reach of its eye
	// (use_distance) up to use_lead ticks after it; each object it picked up
	// and dropped; each portal of its own it placed.
	void outcomes_from( const replay_demo_t& demo, const std::vector< demos::demo_moment_t >* other,
	                    std::vector< partner_outcome_t >& outcomes );
	// the other robot's demo of the same run tells which buttons it pressed
	// itself: the outcomes are made again with its positions. false, and
	// the outcomes as they were, for a demo of another run.
	bool share_outcomes( const std::uint8_t* other, std::size_t size, replay_demo_t& demo );

	// ---- the partner's clock (partner_clock.cpp) ----------------------------

	// how near the run's place a portal must land to be the run's own, in
	// units: a portal is 64 wide.
	inline constexpr float portal_reach{ 48.0f };
	// a portal's opening, in units: 64 wide, 112 tall.
	inline constexpr float portal_width{ 64.0f };
	inline constexpr float portal_height{ 112.0f };
	// a portal this near another's plane is on its surface, in units: one on
	// a surface beside it (a floor by a wall) is at least half a portal off.
	inline constexpr float portal_surface_reach{ 8.0f };
	// how near a gate's middle, in units, the run's path went through it.
	inline constexpr float gate_reach{ 128.0f };
	// standing at a link, the partner looks at the player when they are this
	// near, in units, turning at most idle_turn degrees a tick; once it
	// goes on its view eases back to the run's over idle_ease ticks.
	inline constexpr float        idle_watch_reach{ 512.0f };
	inline constexpr float        idle_turn{ 1.5f };
	inline constexpr std::int32_t idle_ease{ 15 };
	// a laser thinks every portal_laser_normal_update, 0.05 s: 3 ticks
	// (docs/re/lasers.md). on the run's strike its think saw what the run's
	// tick before had done; ours sees the track's tick before its think. in
	// the phase_lead ticks before a strike on what the run held, once ours
	// is in its hands, a track
	// whose tick before the strike won't play just before our laser's think
	// plays at phase_rate until it does: at most 6 ticks to come 2 ticks
	// later.
	inline constexpr std::int64_t laser_think_ticks{ 3 };
	inline constexpr std::int32_t phase_lead{ 60 };
	inline constexpr double       phase_rate{ 2.0 / 3.0 };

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
	// the view, pitch and yaw, from one place toward another.
	vector_t facing( const vector_t& from, const vector_t& to ) noexcept;
	// a view turned toward another, by at most most degrees in pitch and yaw.
	vector_t turned_toward( const vector_t& from, const vector_t& to, float most ) noexcept;

	// a portal at position does a portal gate's job for the partner (kind
	// 1): it is on the run's portal's surface (within
	// portal_surface_reach of its plane) and its opening overlaps the run's
	// (less than a portal's width and height apart along that surface). the
	// partner is put on its own path, so it crosses where the run did: what
	// it needs is the runner's portal there, not at the run's exact spot. on
	// Lasers blue's first portal 2, 108 units along the wall, isn't.
	bool serves( const demos::gate_t& gate, const vector_t& position ) noexcept;
	// the way a portal's angles face.
	vector_t forward_of( const vector_t& angles ) noexcept;
	// how far a live portal stands beside the recorded one on the same wall, floor or
	// ceiling: level, 0 within its reach (serves). false on any other
	// surface, and on a slanted one, where a level step leaves the plane.
	bool portal_shift( const demos::gate_t& gate, const vector_t& position, vector_t& shift ) noexcept;
	// a portal's middle, corners and the middles of its sides.
	std::array< vector_t, 9 > portal_spots( const vector_t& place, const vector_t& angles ) noexcept;
	// the place nearest to a portal's of the run's on its surface where it takes down
	// none of the live ones: itself, or right beside, over or under one of them.
	// usable says whether a portal can stand at a place. false when there is none.
	bool place_clear( const demos::gate_t& gate, const std::vector< vector_t >& live,
	                  const std::function< bool( const vector_t& ) >& usable, vector_t& place );

	// a robot going no faster than this, in units a second, stands.
	inline constexpr float standing_speed{ 4.0f };
	// a moment of the partner's (an index into m_moments) is on the ground: as
	// its demo says (m_on_ground). one without its robot's track goes by the
	// motion, which can't tell the top of a jump from the ground: up or down no
	// faster than standing_speed, or a fall that ends there.
	bool grounded( const replay_demo_t& demo, std::size_t index ) noexcept;
	// the last moment on the ground from earliest to latest, or latest; -1
	// when latest is before earliest.
	std::int32_t standing_tick( const replay_demo_t& demo, std::int32_t earliest, std::int32_t latest ) noexcept;
	// one of our movers watched; m_index -2 before it is looked up, -1 for
	// none of that name.
	struct watched_t {
		std::int32_t m_index{ -2 };
		vector_t     m_rest{ };
		vector_t     m_rest_angle{ };
		bool         m_moving{ };
		std::int32_t m_moved{ -1 };  // our server tick it last started moving
	};

	// one link of the track in our game (Replay, per server tick): when its
	// live check first passed (an event's tick; -1 not passing), whether it
	// is free (kept once it is), and the server ticks the partner stood at it.
	struct link_state_t {
		std::int32_t m_since{ -1 };
		bool         m_free{ };
		std::int32_t m_blocked{ };
	};

	// what a link's live check found of our game (Replay::look_up): the
	// gate's entity (a mover's with its rest), and a link that can't be read
	// in this game (an entity or field it hasn't), which is never waited for.
	struct link_live_t {
		watched_t m_entity{ };
		bool      m_unreadable{ };
	};

	// a test's hold (Replay::hold): the track stands at m_tick until it has
	// been blocked there m_ticks server ticks.
	struct test_hold_t {
		std::int32_t m_tick;
		std::int32_t m_ticks;
		link_state_t m_state;
	};

	// how many server ticks back the track's position is kept (command_for).
	inline constexpr std::size_t track_history{ 16 };

	// the clock, the links' and the ties' states as a savestate saw them, and
	// why the partner was off its track (none: on it): a load puts them back.
	// m_kept false: nothing saved.
	struct clock_save_t {
		bool                        m_kept{ };
		std::int32_t                m_start_tick{ -1 };
		std::int32_t                m_track_tick{ -1 };
		double                      m_into{ };
		double                      m_rate{ 1.0 };
		std::int32_t                m_waited{ };
		bool                        m_ended{ };
		body_reason_t               m_fell{ body_reason_t::none };
		vector_t                    m_off{ };  // how far beside its path it was (partner_aside.h)
		std::vector< link_state_t > m_links;
		std::vector< link_state_t > m_holds;
		std::vector< tie_state_t >  m_ties;
	};

	// ---- catching an object in flight ----------------------------------------

	// an object the run caught in flight comes on the world's clock (Bridge
	// Testing's ball_fake, flung across the room every 300 ticks), so ours is
	// put on the run's flight (flight_start) and never waited for. a catch is
	// one that moved catch_travel units or more in its flight
	// (demos::carried_t::m_coming), far from the player (catch_apart) at its
	// last moment on the ground at least catch_lead ticks before the catch.
	inline constexpr std::int32_t catch_lead{ 30 };
	inline constexpr float        catch_travel{ 256.0f };
	inline constexpr float        catch_apart{ 128.0f };
	inline constexpr float        catch_reach{ 48.0f };
	// the run's tick of that moment before the catch of held, and where its
	// object was then; false when held isn't a catch.
	bool catch_hold( const replay_demo_t& demo, const partner_held_t& held, std::int32_t& tick,
	                 vector_t& place ) noexcept;

	// the world's clock of an object it catches: Bridge Testing's
	// ball_fake comes on a cycle of the map's own (made, it falls into a pit
	// and is made again, about every 300 ticks) that started at the map's
	// load, not at the run's start, and the demo never sees it made: the
	// player first sees it in flight. so the cycle can't be lined up from
	// the demo; the flight is. where the run's object was at the start of
	// its kept flight (carried_t::m_coming), ours of the same name is put
	// there with the run's speed: it flies on as the run's did. ours already within
	// catch_reach is left alone (a dropper's cube that falls in step).
	// false when held isn't a catch, has no name, or its flight is one
	// place.
	bool flight_start( const replay_demo_t& demo, const partner_held_t& held, demos::demo_moment_t& start,
	                   vector_t& velocity ) noexcept;

	// presses made together: two movers of one make (twins: their
	// moves as long, within twin_slack ticks; Bridge Testing's two end
	// levers, which hold their state only while they swing) opened within
	// pair_window ticks of each other, at least one by this player's use
	// (own_press: a use up to use_lead ticks before it opened, its eye
	// within use_reach and nearer it than any other mover that started
	// then). the presses must come as close together as in the run, the
	// other player's or its own (Bridge Testing's orange presses both, 10
	// ticks apart):
	// - the other player's first in the run: its press waits for the
	//   other's to move in our game (a press link, partner_links.h);
	// - its own didn't move press_late ticks after the run's did, or its
	//   twin moved later than the run's lead and pair_slack allow: its
	//   own is pressed again with Open, press_most times at most,
	//   press_gap ticks apart (Replay::press_together).
	// in our game a mover's start is seen by watching it (a use isn't an
	// input; its first input may come when it is fully open): moved_least
	// units or degrees from where it was first seen, pair_watch ticks before
	// the press, until pair_give_up ticks after it opened in the run.
	inline constexpr std::int32_t twin_slack{ 4 };
	inline constexpr std::int32_t pair_window{ 30 };
	inline constexpr std::int32_t pair_watch{ 120 };
	inline constexpr std::int32_t pair_give_up{ 600 };
	inline constexpr std::int32_t press_late{ 4 };
	inline constexpr std::int32_t pair_slack{ 10 };
	inline constexpr std::int32_t press_most{ 3 };
	inline constexpr std::int32_t press_gap{ 10 };
	inline constexpr float        moved_least{ 1.0f };
	struct press_pair_t {
		demos::gate_t m_own{ };
		demos::gate_t m_other{ };
		std::int32_t  m_use{ };     // the run's tick of its use
		bool          m_theirs{ };  // the other player pressed its twin
		// in our game:
		watched_t    m_own_mover{ };
		watched_t    m_other_mover{ };
		std::int32_t m_pressed_from{ -1 };  // the server tick it got to its use
		std::int32_t m_pressed_at{ -1 };    // and last pressed again
		std::int32_t m_presses{ };
	};
	// the run's tick of the use that opened gate, a mover; -1 when this
	// player didn't.
	std::int32_t own_press( const replay_demo_t& demo, const demos::gate_t& gate ) noexcept;
	void         press_pairs( const replay_demo_t& demo, std::vector< press_pair_t >& pairs );
	// the console line that opens our mover named name; false for a name the
	// line can't hold.
	bool press_command( const char* name, std::string& command );

	// the engine's side of a replay: the command source, teleport,
	// and placement for one player (0, 1), a console
	// command for its signals, for what it drops one of the server's
	// entities and a teleport of it (optional: without them a dropped object
	// goes where the inputs put it), problem saying once why something
	// can't be done, and the player's own view on its client (optional:
	// false when that player's view isn't this client's to set).
	struct replay_sources_t {
		bool ( *m_set_source )( void* context, std::int32_t player, command_source_fn_t source, void* source_context );
		bool ( *m_teleport )( void* context, std::int32_t player, const vector_t* position, const vector_t* angles,
		                      const vector_t* velocity );
		run_command_fn_t m_run;
		entity_fn_t      m_entity;
		bool ( *m_move )( void* context, std::int32_t index, const vector_t* position, const vector_t* angles,
		                  const vector_t* velocity );
		void ( *m_problem )( void* context, const char* why );
		void* m_context;
		bool ( *m_set_view )( void* context, std::int32_t player, const vector_t& angles );
		// placement every tick: the player put at a place with a
		// velocity without a teleport.
		bool ( *m_place )( void* context, std::int32_t player, const vector_t& position, const vector_t& velocity );
		// the value of a server entity's data map field by name (AT1,
		// EngineBridge::server_entity_field): optional; without it a gate
		// link that reads a field is never waited for.
		bool ( *m_field )( void* context, std::int32_t index, const char* field, std::int64_t& value );
		// the gel under a place (EngineBridge::paint_at): optional;
		// without it a gel link is never waited for.
		bool ( *m_paint )( void* context, const vector_t& place, std::int32_t& power );
		// what a box meets on its way, and whether the robots block each other
		// (EngineBridge::sweep, players_collide): optional; without the sweep
		// (or where it answers nothing) the partner has no body and the
		// timing is Exact.
		bool ( *m_sweep )( void* context, const vector_t& from, const vector_t& to, const vector_t& mins,
		                   const vector_t& maxs, const std::int32_t* only, std::size_t count, std::int32_t skip,
		                   sweep_t& out );
		bool ( *m_players_collide )( void* context );
		// a player's m_takedamage (EngineBridge::set_player_damage), 0 while its
		// run plays: a turret's spread is random. optional: without it, or
		// without m_field, the game can kill it.
		bool ( *m_set_damage )( void* context, std::int32_t player, std::uint8_t mode );
	};

	// what a tick of following did, for the owner to say.
	enum class follow_t : std::uint8_t {
		none,
		ended,   // the run's last command is past, once
		failed,  // it can't be placed in this game: it stopped (fail closed)
	};

	// a start's tick while the run's isn't there yet: its timer's start sets it.
	inline constexpr std::int32_t starts_later{ ( std::numeric_limits< std::int32_t >::max )( ) };

	class Replay {
	public:
		Replay( ) = default;
		~Replay( );
		Replay( const Replay& )            = delete;
		Replay& operator=( const Replay& ) = delete;

		// the engine's side, and the name its console lines start with
		// (a literal). the replay in play is cleared first.
		void set_sources( const replay_sources_t& sources, const char* name );

		// reads the demo at path for player slot (0, 1) on a thread of its
		// own; done( ) says when take( ) has it. the demo in play goes; a
		// level already started for the same slot keeps its start, and the
		// new demo plays from it once taken. other, when not empty, is the
		// other robot's demo of the run, for its timer (share_timer) and
		// gates (share_gates). game_root, when given, is where the map's own
		// file is read (read only), for the links its entities give (build_links).
		void load( const std::string& path, std::int32_t slot, std::int32_t final_ticks, const std::string& other = { },
		           const std::string& game_root = { } );

		// the read is done; take( ) makes it the replay's, false (and nothing
		// to play) when the demo couldn't be read.
		bool done( ) const noexcept {
			return m_loaded.load( std::memory_order_acquire );
		}
		bool take( );

		// a demo read elsewhere becomes the replay's, for player slot (tests).
		void use( replay_demo_t& demo, std::int32_t slot );

		// the player it drives, before its demo is there (a level can start
		// first, as the partner's waits for a download); load( ) sets it too.
		// another player's controls go back first.
		void set_slot( std::int32_t slot );

		// the level started on the server's level_tick, which stands for
		// the run's start until the challenge mode timer starts: the
		// timeline starts over, and the player's commands come from the
		// demo. false when its controls can't be taken over or it can't be
		// placed in this game. a demo still being read plays once taken.
		bool start( std::int32_t level_tick );

		// our challenge mode timer started on the server's tick: it
		// stands for the run's start from now on, so the run's time is
		// ours. in coop it starts again once both players are in, as the
		// run's did; the last start counts.
		void timer_started( std::int32_t tick );
		// each tick: the run is where its timer counted the ticks ours has,
		// so a tick our timer missed doesn't put the run ahead of
		// it. only for a demo with its timer; ticks -1 changes nothing.
		void timer_ticks( std::int32_t server_tick, std::int32_t ticks ) noexcept;

		// the player gets its own controls back; the demo stays for the next
		// start.
		void release( );

		// release( ), and the demo and a read in progress go.
		void clear( );

		// once per server tick (another call on the same tick does nothing):
		// the run's signals and drops up to it, and the player placed where
		// the run was after the last command the player ran, clear of
		// the other player (watch). the first placement the game refuses stops
		// it, saying why once (problem), and says failed.
		follow_t follow( std::int32_t server_tick, const player_state_t& player );

		// once per frame, with the seconds since the last one: the player's
		// view on its client the run's at the moment the client draws it
		// (drawn_tick), between the run's ticks, so it turns as smoothly as
		// the player moves. the run's tick it is for, -1 for none.
		double view( std::int32_t server_tick, float frame_time );

		// where the player's own portals land, to compare with the run's (its
		// portal outcomes).
		void portal( const portal_placed_event_t& event );
		// an input in our game on the server's tick: the relay's (outcome)
		// say an outcome's entity did it; a press group's logic hearing
		// the runner's part, or its undoing, is its press link's event.
		void heard( const char* target, const char* input, const char* parameter, std::int32_t server_tick );

		// the tests' slower player (the test mode's drive, Replay's tests):
		// the track stands at its tick for ticks server ticks, as at a link
		// that is freed after that long blocked. kept in both choices of
		// Partner timing; each level start stands again.
		void hold( std::int32_t tick, std::int32_t ticks );
		// Partner timing: Adaptive (false) plays the track's
		// links against our game's state, with a body; Exact (true) plays it on
		// its own clock, one track tick a server tick, and looks at no link.
		// takes effect at the next level start.
		void set_exact( bool exact ) noexcept {
			m_exact_next = exact;
		}
		bool exact( ) const noexcept {
			return m_exact;
		}
		// the test drive's runner shoots each portal with the other button
		// (p2sr_test_drive_swap_portals): its recorded attack and attack2
		// exchanged, and its portals the other of its pair.
		void set_swap_portals( bool swap ) noexcept {
			m_swap_portals = swap;
		}
		// the other player, whom the partner keeps clear of, looks at while
		// it stands, and whose state its links read; set before each follow.
		// a replay that stands in for a person (the test drive) doesn't give
		// way (as p2-practice's driven players give way only to people).
		void watch( const player_state_t& other ) noexcept {
			m_watched = other;
		}
		void set_gives_way( bool gives_way ) noexcept {
			m_gives_way = gives_way;
		}
		// the server ticks the partner stood (rate 0) since the level's start.
		std::int32_t waited( ) const noexcept {
			return m_waited;
		}
		// the track's position: its tick, with the fraction of a tick played.
		double track( ) const noexcept {
			return m_demo.m_run_start + m_into;
		}
		// one state for each of the demo's links (m_links), for the HUD.
		const std::vector< link_state_t >& link_states( ) const noexcept {
			return m_states;
		}
		// the link the partner stands at now (an index into m_links); -1
		// while it plays, or stands for a test's hold.
		std::int32_t blocked_link( ) const noexcept {
			return m_blocked_link;
		}
		// why its body can't take its next step now (partner_body.h) or was
		// released, none while it can, and the server ticks it has stood for that
		// alone (not at a link).
		body_reason_t stand( ) const noexcept {
			return m_stand;
		}
		// the tie it stands at (an index into the demo's m_ties); -1 for a need
		// of its body, or none.
		std::int32_t stand_tie( ) const noexcept {
			return m_stand == body_reason_t::keep || m_stand == body_reason_t::sync || m_stand == body_reason_t::ready
			           ? m_stand_tie
			           : -1;
		}
		// why it was released: the game moves it from then on, unless
		// it takes the same jump up again. none while it is on its track.
		body_reason_t fell( ) const noexcept {
			return m_fell;
		}
		std::int32_t stood( ) const noexcept {
			return m_stood;
		}
		// the track's tick for our server's: played, or as it plays on.
		std::int32_t run_tick( std::int32_t server_tick ) const noexcept;
		// a savestate is taken, or loaded: the clock and the links' states as
		// they are, or as they were then.
		void save_clock( clock_save_t& save ) const;
		void load_clock( const clock_save_t& save );

		// the run's start is that of another demo of the same run, whose
		// clock this one shares (a coop run's two demos have the same server
		// ticks).
		void set_run_start( std::int32_t run_start ) noexcept {
			m_demo.m_run_start = run_start;
		}

		std::int32_t slot( ) const noexcept {
			return m_slot;
		}
		// a demo is taken, with commands to play.
		bool ready( ) const noexcept {
			return !m_demo.m_commands.empty( );
		}
		// the player's controls are the replay's.
		bool started( ) const noexcept {
			return m_source_set;
		}
		// our server's tick that stands for the run's start: the level's,
		// then our timer's; -1 before the level starts.
		std::int32_t start_tick( ) const noexcept {
			return m_start_tick;
		}
		const replay_demo_t& demo( ) const noexcept {
			return m_demo;
		}
		// the run's server tick of its last command.
		std::int32_t last_command( ) const noexcept {
			return m_last_command;
		}
		// the run's tick the player's position stands for: that of the
		// newest command it was given, when that is at most max_step behind
		// the server's, else the server's (server_tick on the run's clock).
		std::int32_t player_tick( std::int32_t server_tick ) const noexcept;
		// placements that were teleports (jump_reach) and dropped objects
		// put on the run's path since the replay was taken.
		std::uint32_t jumps( ) const noexcept {
			return m_jumps;
		}
		std::uint32_t placed_drops( ) const noexcept {
			return m_placed;
		}
		// the run's outcomes since the level started: those that
		// happened in our game on their own, those done for the player, and
		// those that couldn't be done.
		std::uint32_t outcomes_landed( ) const noexcept {
			return m_outcomes_landed;
		}
		std::uint32_t outcomes_delivered( ) const noexcept {
			return m_outcomes_delivered;
		}
		std::uint32_t outcomes_missed( ) const noexcept {
			return m_outcomes_missed;
		}
		// the counts' line, once for each play of the run that got to an
		// outcome: at its end, a restart or when the demo goes.
		void report_outcomes( );

	private:
		static bool command_for( void* context, std::int32_t tick, player_command_t& command );

		// partner_clock.cpp: the clock's step to the server's tick,
		// in "The partner's clock" order: watch, free, skip loitering, rate,
		// play.
		void advance( std::int32_t server_tick, const player_state_t& player );
		// 1, 2: watch the links near the track, and free those whose check is
		// old enough.
		void watch_links( std::int32_t server_tick );
		// 3: the recording's loitering before the next link, once that is free,
		// skipped only to take back lateness: never past the recording's time
		// (into on time before this tick plays).
		void skip_loitering( );
		// since when a door is as the run's was: watched from the run's own
		// change on, over the ran ticks to come.
		void watch_doors( std::int32_t ran );
		// off its track: what it stood on went, also while a link holds it
		// there, or never came. stood: it had stopped before this tick.
		void watch_floor( std::int32_t server_tick, std::int32_t ran, bool stood, const body_world_t& world );
		// released in the air it takes the same jump up again where that leaves
		// it once its way is free (a bump against the runner), or where it lands
		// as in the run (a bridge that came a tick late): that cost it some
		// ticks, not the jump. not past the next stop, into the run.
		void take_up_jump( std::int32_t server_tick, const player_state_t& player, double stop,
		                   const body_world_t& world );
		// 5: play. a body takes one step after the other, each only if our game
		// lets it now (next_step); in the air it is released where it can't.
		void play_steps( std::int32_t server_tick, std::int32_t ran, const player_state_t& player,
		                 body_world_t& world );
		// whether the step from a position into the run can be taken now.
		// where its clock and its way stood before a tick's steps.
		struct step_start_t {
			double        m_into;
			aside_state_t m_aside;
		};
		// step_from, and a release carried out: why it stands, or none.
		body_reason_t try_step( double into, const step_start_t& start, std::int32_t server_tick, bool grounded,
		                        body_world_t& world );
		body_step_t   step_from( double into, std::int32_t server_tick, body_world_t& world );
		// the log's line about its way beside its path, just looked for.
		void report_way( std::int32_t tick, std::int32_t server_tick, double milliseconds ) const;
		// ran ticks stood at a link, or at a test's hold.
		void count_wait( std::int32_t server_tick, std::int32_t ran, std::size_t link, std::size_t held );
		// the track, before a strike on what the run held, won't play the
		// tick before the strike as our laser thinks (phase_lead).
		bool off_phase( double track );
		// the track's tick, with its fraction, at a server tick: as played,
		// or as it plays on at the rate it has.
		double track_at( std::int32_t server_tick ) const noexcept;
		// the first link the partner may not pass, at or ahead of the track:
		// its block tick into the run, the link (its index; no_link for a
		// test's hold, which is held_at), none: false.
		bool next_stop( double& into, std::size_t& link, std::size_t& held ) const noexcept;

		// live_state.cpp, down to body_world.
		// a link's live check against our game: its production is there now
		// (a state), or the runner used it (a use, kept).
		bool passes( std::size_t index );
		// player slot's two live portals serve an entry and an exit gate,
		// either way round; without an exit (no name), the entry alone.
		bool portals_serve( std::int32_t slot, const demos::gate_t& entry, const demos::gate_t& exit );
		// how far they stand beside the two on the same surfaces, the nearer way round.
		bool portals_shift( std::int32_t slot, const demos::gate_t& entry, const demos::gate_t& exit, vector_t& in,
		                    vector_t& out );
		// the ties (partner_relations.h), each server tick: what our runner does
		// about each whose turn it is.
		void watch_ties( std::int32_t server_tick );
		// the runner touches the partner's thing now, as the run's did (Rule 5's
		// table): went through its pair since the last tick (ran server ticks),
		// is on, in or against it, or has taken it. was: they did last tick, so
		// a hop on it doesn't end the touch.
		bool touches( const touch_t& touch, bool was, std::int32_t ran );
		bool went_through( const touch_t& touch, std::int32_t slot, std::int32_t ran );
		bool against_bridge( std::int32_t slot, bool was, std::int32_t ran );
		bool in_funnel( std::int32_t slot );
		bool against_partner( bool was ) const;
		// an entity handle of one of ours, as its index; -1 for none, or a field it hasn't.
		std::int32_t handle_of( std::int32_t entity, const char* field ) const;
		// a bridge or funnel out of one of a player's (0, 1) live portals.
		bool from_pair( std::int32_t entity, std::int32_t slot );
		// ours of the run's object of an entity, as the replay found it.
		std::int32_t our_object( std::int32_t entity ) const noexcept;
		// the partner has an object of the run's in its hands for the runner to
		// take (a keep), and they haven't yet.
		bool hands_over( std::int32_t entity ) const noexcept;
		// one of a player's (0, 1) live portals (1, 2), looked up once a
		// level; -1 for none.
		std::int32_t live_portal( std::int32_t slot, std::int32_t portal, std::int32_t server_tick );
		// our entities the links read, looked up at the level's start and
		// after a savestate load (a mover's rest kept from the level's
		// start); a link that can't be read is never waited for.
		void look_up( bool keep_rest );
		// the game tells the runner's touch of what a keep keeps.
		bool readable( const tie_t& tie );
		// the same for the body: the doors and moving parts on the path, their
		// recorded changes and the projectors (m_change_live, m_gate_live).
		void look_up_body( bool keep_rest );
		// ours of the run's entity of a name: at the run's index, else by name.
		void find_ours( watched_t& ours, std::int32_t recorded, const char* name, bool keep_rest );
		// the other player is there and our game lets the two block each other.
		bool robots_collide( ) const;
		// the light bridges of our game.
		body_entities_t bridges( );
		// one of a pair of live portals is within reach of a place.
		bool portal_near( const vector_t& place, float reach );
		// how far the pair that serves two gates stands beside them, the nearer
		// player's; false when none does.
		bool pair_shift( const demos::gate_t& entry, const demos::gate_t& exit, vector_t& in, vector_t& out );
		// our game as the body's rules read it, now.
		body_world_t body_world( );
		// where it is beside its path at a track tick, for the placements: written as the
		// track comes to the tick and by each walking step.
		struct aside_at_t {
			std::int32_t m_tick;
			vector_t     m_off;
			vector_t     m_move;  // in its last tick; 0 through a portal
		};
		void       set_aside( const vector_t& off, bool moves );
		aside_at_t aside_at( std::int32_t tick ) const noexcept;
		void       clear_aside( );
		// a door's part has the recorded change's value; a moving part has moved.
		bool gate_open( const demos::gate_change_t& state, std::int32_t age );
		// the portals a stretch came out of are served, its projector is on.
		bool carrier_serves( const demos::carrier_use_t& use );
		// the body stands for a reason (none: it goes on), from a server tick on.
		void set_stand( body_reason_t reason, std::int32_t server_tick );
		// released: from now on the game moves it, with the view it had.
		void        let_go( body_reason_t reason, std::int32_t server_tick );
		void        hold_view( );
		const char* link_name( const link_t& link ) const noexcept;
		// follow's idle view while it stands at a track tick (standing).
		void idle( bool standing, std::int32_t tick, const player_state_t& player );
		// the run's view, or the idle view while waiting and easing back.
		vector_t idle_view( const vector_t& run ) const noexcept;

		// replay_load.cpp: a run's demos read into m_load, on the loader's thread;
		// false when the partner's can't be read.
		bool read_run( const std::string& path, std::int32_t slot, std::int32_t final_ticks, const std::string& other,
		               const std::string& game_root );
		void join_loader( );
		void forget( );
		// a level's start: the track, its stand and the views; then the run's
		// objects, presses and outcomes, all still to come.
		void reset_clock( );
		void reset_objects( );
		// nothing hurts the player. a spawn sets it afresh.
		void stop_damage( );
		// the player put where its run is, false when it can't be.
		bool place( const player_state_t& player, const path_t& path, std::int32_t ran, std::int32_t at );
		// the game refused a placement: it stops, saying why once.
		follow_t fail( );
		// how far the game's ticks had it from its run, for the run's end
		// line (the test runs' measure).
		void report_off( );
		void signal( std::int32_t tick );
		void place_drops( std::int32_t tick );
		void place( partner_drop_t& drop, std::int32_t tick );

		// falls.cpp: what falls in our game goes on the way the run's did, ran
		// server ticks further.
		void fall( std::int32_t server_tick, std::int32_t ran );
		// where a fall has ours now, false once the game has it again: at the
		// way's end, in a player's hands or in the runner's way.
		bool falling( const partner_fall_t& fall, path_t& path ) const;

		// outcomes.cpp: follow's outcomes up to the run's tick, each
		// set up outcome_arm ahead and done for the player outcome_late
		// after it unless it happened in our game; and what the run holds,
		// kept in the player's hands.
		void outcomes( std::int32_t tick, std::int32_t server_tick );
		void arm( partner_outcome_t& outcome );
		void deliver( partner_outcome_t& outcome, std::int32_t server_tick );
		// it can't even be done for the player.
		void miss( partner_outcome_t& outcome, const char* why );
		void land( partner_outcome_t& outcome, std::int32_t server_tick, const char* how );
		// a portal of the run's its own shot didn't land: placed for it.
		void place_portal( partner_outcome_t& outcome, std::int32_t server_tick );
		// player (0, 1) holds our entity.
		bool holds( std::int32_t slot, std::int32_t index ) const;
		// our object for the run's at a place: its index, class and place.
		bool ours( std::int32_t entity, const vector_t& position, std::int32_t& index, server_entity_t& found ) const;
		// an unnamed button's class in our game and the run's place of it: a
		// map's entity has the same index in every game of it.
		bool our_button( const partner_outcome_t& outcome, server_entity_t& found ) const;
		// what the run's client used at a tick, and the portal it used it
		// through, as ours in the command: the server uses what the client
		// says it found. none of ours: the server looks for itself.
		void use_ours( const demos::usercmd_t& recorded, std::int32_t tick, player_command_t& command );
		// our object is near the player's eye: in its hands.
		void hold_objects( std::int32_t tick, const path_t& player );
		// ours of an object the run catches put on the run's flight on its
		// tick (flight_start); passed over by a jump ahead.
		void fly( std::int32_t tick );
		// presses made together with the other player's (press_pairs).
		void press_together( std::int32_t tick, std::int32_t server_tick );
		// ours of the mover named name, found once (its rest where first
		// seen); moving: away from its rest.
		void watch( watched_t& watched, const char* name, std::int32_t server_tick );
		void reset_outcomes( std::size_t from, std::int32_t tick = -1 );

		replay_sources_t m_sources{ };
		const char*      m_name{ "replay" };
		bool             m_move_failed{ };  // said once per set_sources

		std::int32_t  m_slot{ -1 };
		replay_demo_t m_demo;
		bool          m_source_set{ };
		std::int32_t  m_start_tick{ -1 };     // the server's tick that stands for the run's start
		std::int32_t  m_last_command{ };      // the run's server tick of its last command
		std::int32_t  m_last_tick{ -1 };      // the server tick last followed
		std::int32_t  m_command_tick{ -1 };   // the run's tick of the newest command the player was given
		std::int32_t  m_given_tick{ -1 };     // the newest run tick whose recorded command it was given, once
		std::int32_t  m_given_server{ -1 };   // and the server tick it was given for
		std::int32_t  m_newest_server{ -1 };  // the server tick of the newest command it was asked for
		std::int32_t  m_view_tick{ -1 };      // the server tick the view last moved on from
		std::int32_t  m_view_step{ 1 };       // how many ticks it moved on by
		float         m_view_since{ };        // seconds since
		vector_t      m_player_at{ };         // where the player was at the last server tick
		bool          m_ended{ };
		std::uint32_t m_jumps{ };   // placements further than jump_reach
		bool          m_jumped{ };  // the last placement was one, not yet seen by hold_objects
		bool          m_failed{ };  // a placement was refused, said once per set_sources
		// the last placement was on its run's place, and how far the game's
		// tick had it from its run's next one (report_off).
		bool                        m_placed_known{ };
		double                      m_off_total{ };
		std::uint32_t               m_off_ticks{ };
		std::uint32_t               m_off_trips{ };  // portal trips the game made it since its placement
		float                       m_off_most{ };
		std::int32_t                m_off_at{ };
		std::uint32_t               m_placed{ };
		std::vector< press_pair_t > m_pairs;
		// the clock (partner_clock.cpp): the track's ticks into the run at
		// server tick m_track_tick (-1: not followed since the start), its
		// rate there and the first link it may not pass (into the run); the
		// track at the last track_history server ticks, for command_for.
		double                      m_into{ };
		std::int32_t                m_track_tick{ -1 };
		double                      m_rate{ 1.0 };
		double                      m_stop{ };
		double                      m_ring[ track_history ]{ };
		std::int32_t                m_ring_ticks[ track_history ]{ };
		aside_state_t               m_aside;
		aside_at_t                  m_asides[ track_history ]{ };  // by track tick
		std::vector< link_state_t > m_states;                      // one for each of m_demo.m_links
		std::vector< link_live_t >  m_live;                        // and what its check found of our game
		std::vector< watched_t >    m_lasers;                      // our laser of each of m_demo.m_strikes
		std::vector< test_hold_t >  m_holds;                       // the tests' holds
		std::int32_t                m_blocked_link{ -1 };
		std::vector< tie_state_t >  m_tie_states;            // one for each of m_demo.m_ties
		std::int32_t                m_stand_tie{ -1 };       // the one it stands at (stand_tie)
		std::int32_t                m_funnel_ridden{ -1 };   // the trigger of the funnel the runner was last in,
		std::int32_t                m_funnel_stretch{ -1 };  // and the stretch it is of
		// the body (partner_body.h): why it doesn't take the next step and for
		// how long; ours of the recorded changes it goes past gates in and of
		// the projectors (by m_gate_changes and m_gates), the entities of each
		// door and moving part, and the light bridges.
		body_reason_t m_stand{ body_reason_t::none };
		std::int32_t  m_stood{ };
		std::uint8_t  m_damage{ };                    // its m_takedamage as the game had it; 0 not changed
		body_reason_t m_fell{ body_reason_t::none };  // why it is off its track; none on it
		double        m_asked{ -1.0 };  // m_into when its next step was asked for and its command given; -1 it wasn't
		bool          m_floored{ };     // what it stands on has been there since it came onto it
		std::int32_t  m_floorless{ };   // server ticks in a row it has stood on nothing
		std::vector< watched_t >       m_change_live;
		std::vector< watched_t >       m_gate_live;
		std::vector< std::int32_t >    m_gate_indices;
		std::vector< body_entities_t > m_gate_entities;
		std::vector< std::int32_t >    m_bridges;
		std::int32_t m_bridges_looked{ -1 };  // the server tick they were last looked for; -1 look now
		bool         m_no_trace{ };           // said once per set_sources
		std::int32_t m_waited{ };             // server ticks stood since the level's start
		bool         m_looked_up{ };
		bool         m_keep_rest{ };
		std::int32_t m_portals[ 2 ][ 2 ]{ { -2, -2 }, { -2, -2 } };  // live_portal's, by slot and portal
		std::int32_t m_portals_looked[ 2 ][ 2 ]{
		    { -1, -1 }, { -1, -1 } };  // the server tick each was last looked for: one shared timer starved the others
		vector_t       m_runner_before{ };  // the other player at the last follow
		bool           m_runner_before_known{ };
		bool           m_exact{ };       // Exact, this level
		bool           m_exact_next{ };  // from the next level start
		bool           m_swap_portals{ };
		player_state_t m_watched{ };         // the other player (watch)
		bool           m_gives_way{ true };  // placed clear of them
		vector_t       m_idle_run{ };        // the run's view where it stands
		vector_t       m_idle_now{ };        // the view while standing
		bool           m_idling{ };
		std::int32_t   m_idle_easing{ };  // ticks left easing back to the run's view
		std::size_t    m_next_signal{ };
		std::int32_t   m_signal_tick{ -1 };  // the run's tick signals were played to
		std::size_t    m_next_drop{ };
		std::int32_t   m_drop_tick{ -1 };  // the run's tick drops were placed to
		// our cubes and balls (fall).
		struct seen_object_t {
			std::int32_t m_index;
			vector_t     m_position;  // a tick ago
			vector_t     m_rest;      // and where it has been since this server tick
			std::int32_t m_since;
			std::int32_t m_left{ -1 };  // the server tick it left the place it lay at
			bool         m_touched{ };  // a player had it since it lay still
		};
		// our cubes and balls in the map, looked for now and then.
		void look_for_falling( std::int32_t server_tick );
		// one of them, found in our game, falls and isn't on a way of the run's
		// yet: down is how far it fell in a tick.
		bool starts_falling( seen_object_t& seen, std::int32_t server_tick, std::int32_t ran, server_entity_t& found,
		                     float& down );
		// put on the run's way it is on, if there is one.
		void take_way( const seen_object_t& seen, const server_entity_t& found, float down, std::int32_t server_tick,
		               std::int32_t ran );
		std::array< seen_object_t, 32 > m_seen_objects{ };
		std::size_t                     m_seen_count{ };
		std::int32_t                    m_seen_looked{ -1 };  // the server tick they were last looked for; -1 look now
		std::size_t                     m_next_outcome{ };
		std::int32_t                    m_outcome_tick{ -1 };  // the run's tick outcomes were followed to
		std::vector< std::int32_t >     m_relayed;  // the run's entities whose relay is set up since the level started
		std::int32_t  m_heard_tick{ -1 };  // the server tick and entity (2 x index + down) last heard from the relay
		std::int32_t  m_heard_key{ -1 };
		std::uint32_t m_outcomes_landed{ };
		std::uint32_t m_outcomes_delivered{ };
		std::uint32_t m_outcomes_missed{ };
		bool          m_outcomes_reported{ };
		own_portal_t  m_own_portals[ 2 ]{ };  // where our game last placed the player's own, since the level started
		// a shot waiting for the other player to be through its pair (going_into):
		// the run's tick of its command, the command, and the run's tick it is
		// fired at (-1 still waiting); the run's tick last decided for, as a
		// batch's older commands come again.
		std::int32_t     m_shot_from{ -1 };
		player_command_t m_shot{ };
		std::int32_t     m_shot_fire{ -1 };
		std::int32_t     m_shot_decided{ -1 };
		std::int32_t     shot_until( std::uint32_t buttons, std::int32_t tick ) const noexcept;
		bool             coming( const vector_t& place, float reach ) const;
		void             wait_shot( const demos::usercmd_t& recorded, const demos::usercmd_t* before, std::int32_t tick,
		                            player_command_t& command );
		// a shot that spares a portal it still goes through.
		void         spare_portals( std::int32_t tick, player_command_t& command );
		void         move_beside( partner_outcome_t& outcome, std::int32_t tick );
		bool         on_surface( const vector_t& place, const vector_t& angles ) const;
		bool         surface_behind( const vector_t& at, const vector_t& out ) const;
		std::int32_t last_trip( std::int32_t tick, const vector_t& place );
		// the run's portals the shots made on its tick are for (due_tick).
		void shot_made( std::uint32_t buttons, std::int32_t tick ) noexcept;

		// the demo is read here, then taken on the game thread.
		std::thread         m_loader;
		std::atomic< bool > m_loaded{ };
		bool                m_load_ok{ };
		replay_demo_t       m_load;
	};
}
