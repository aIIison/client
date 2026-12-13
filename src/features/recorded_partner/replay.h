#pragma once

#include "bridge_logic.h"
#include "callback.h"
#include "demos/demo_carried.h"
#include "demos/demo_gates.h"
#include "demos/demo_lag.h"
#include "demos/demo_positions.h"
#include "demos/demo_presses.h"
#include "demos/demo_runner.h"
#include "demos/demo_signals.h"
#include "demos/demo_usercmds.h"
#include "demos/demo_values.h"
#include "events.h"
#include "game_state.h"
#include "robot.h"

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <string>
#include <thread>
#include <vector>

// one player driven from a demo's recorded inputs (#915): the recorded
// partner's replay (#797, #852, #853, #856, #912, #914), on its own so that
// another player can be driven the same way (the test mode's
// p2sr_test_drive). A Replay reads one demo on a thread of its own, puts its
// commands and positions on the run's server clock, and from a level's start
// feeds them to one split-screen player through the engine's command source:
// placed on its run every tick with its own movement off when the engine can
// (#1108), else steered back to the recorded path within the pull-back
// distance and moved back beyond it; put on the recorded eye before each shot
// or use, its view the
// run's, its pings and taunts sent and what it drops put on the run's path.
// Its owner says when the level starts and when the challenge mode timer
// starts (the run's own start, #916), and follows it once a frame. Nothing
// allocates per frame.
namespace p2sr::recorded_partner {
	// the ticks a steered player takes to close the distance left.
	inline constexpr std::int32_t steer_ticks{ 4 };
	// the buttons whose press puts the player on its run first.
	inline constexpr std::uint32_t sync_buttons{ button_attack | button_attack2 | button_use };
	// how far from its run, in units, the player is left where it is for a
	// shot or use: the client draws a teleport without the motion in
	// between, so a run that fires every few ticks stutters (#919).
	inline constexpr float sync_reach{ 1.0f };

	// ---- the timeline: the run's server clock ---------------------------------

	// the run's server tick where it starts when the demo doesn't have its
	// timer (#916 reads the timer's own start): a demo ends about with its
	// run, so its last packet's server tick less the run's final time. the
	// first packet's without a time or when the demo starts later than that;
	// -1 without any.
	std::int32_t run_start_tick( const std::vector< demos::server_tick_t >& ticks, std::int32_t final_ticks ) noexcept;

	// the run's server tick for ours: as far into the run as the server is
	// past start_tick, the tick of ours that stands for the run's start.
	std::int32_t run_tick_for( std::int32_t server_tick, std::int32_t start_tick, std::int32_t run_start ) noexcept;

	// puts a demo's commands and moments on the run's server clock: a
	// command's tick becomes the tick the run's server ran it on, its
	// tick_count plus lag (demos::command_lag: a guest's ran a round trip
	// late, #912), a moment's the tick of the command before it, each sorted
	// by it (the file's order among equal ones). commands of another slot or
	// without a tick_count, and moments before any command, are left out.
	void to_run_clock( std::vector< demos::demo_usercmd_t >& commands, std::vector< demos::demo_moment_t >& moments, std::int32_t lag = 0 );

	// where the run had the player at a tick: between two moments, the
	// position in between and the velocity of that step (a guest's demo has a
	// moment every 3 or 4 ticks); the angles of the moment before. across a
	// portal (a step faster than a player can move) the moment before it,
	// with m_portal and the moment after it in m_through. the first moment
	// before the first, the last after the last; false without any.
	struct path_t {
		vector_t m_position;
		vector_t m_velocity;
		vector_t m_angles;
		bool     m_portal;
		vector_t m_through;  // across a portal: where the run came out
	};
	bool path_at( const std::vector< demos::demo_moment_t >& moments, std::int32_t tick, path_t& path ) noexcept;

	// the run came out of a portal at most crossing_late ticks before tick
	// (its first moment past it is at or before tick): where it went in, the
	// moment before, in near_side. a player that many ticks behind the run is
	// still to go through, not pulled back across the portal (#1009: Flings'
	// orange at 931, Fling Crushers' at 960, Vertical Flings' blue at 765
	// and 836, each a tick or two behind).
	inline constexpr std::int32_t crossing_late{ 3 };
	bool                          just_crossed( const std::vector< demos::demo_moment_t >& moments, std::int32_t tick, vector_t& near_side ) noexcept;

	// a shot's hard sync puts the player on the run's path where it crossed
	// a portal (path.m_portal) only while the player is still on the near
	// side: one through it already, a tick ahead of the run, would be put
	// back into the portal it came out of, and its shot fired from there
	// (#1007, Doors' orange portal at 545). false: leave it where it is.
	bool sync_side( const path_t& path, const vector_t& player ) noexcept;
	// the other way round: the run came out of a portal at most
	// crossing_late ticks before tick, and the player is still at its near
	// side, within portal_slack of where the run went in (near_side). the
	// sync follows the path through the portal, a step from there, not a
	// leap of thousands of units (#1026: Fling Crushers' orange at 963,
	// at blue's wall portal while the run's packets put it through at 960).
	inline constexpr std::int32_t portal_slack{ 64 };
	bool                          sync_through( const std::vector< demos::demo_moment_t >& moments, std::int32_t tick, const vector_t& player, vector_t& near_side ) noexcept;

	// a shot of the player's own moves a portal of its pair; with the other
	// player going into that pair, our shot can come a tick or two off the
	// run's order (#1026: Doors' orange portal 2 at 564, Infinifling's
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

	// the player is further than reach from where the demo had it; with
	// reach 0 always, so it follows the recorded positions.
	bool drifted( const vector_t& position, const vector_t& recorded, std::int32_t reach ) noexcept;

	// the velocity that steers the player back to its run: across, the
	// recorded one; up and down, the player's own (#916: the recorded step
	// up of a jump, given a tick before the player jumps, lifts it off the
	// ground without its jump, and a duck held then crouches it in mid-air
	// where the run's jump uncrouched) less what the last steer added to it
	// (steered_up), so the pull doesn't pile up into a bob (#919); each plus
	// the distance left spread over steer_ticks.
	vector_t steer_velocity( const vector_t& position, const vector_t& velocity, const path_t& path, float steered_up ) noexcept;

	// a recorded command presses attack, attack2 or use, which the one before
	// it (null for none) didn't hold: the player is put on its run first.
	bool syncs( const demos::usercmd_t& command, const demos::usercmd_t* before ) noexcept;

	// a recorded command's inputs for the engine (the weapon stays the
	// player's own: it names an entity of the recording's game).
	void command_from( const demos::usercmd_t& recorded, player_command_t& command ) noexcept;

	// the most ticks one server step of a driven player spans: the server's
	// frame (two ticks in single player), or its newest command behind the
	// server's tick. a longer one was a hitch, not the game's pace.
	inline constexpr std::int32_t max_step{ 4 };

	// what the run's player saw at a tick of the run's clock (#916): the
	// view of the packet after its command there, which has a portal's turn
	// and the server's own view changes; between a guest's packets, its
	// command's angles (the last at or before the tick). moments_lag is how
	// much later than its moments a demo's commands run
	// (demos::command_lag). false before the first command.
	bool view_at( const std::vector< demos::demo_usercmd_t >& commands, const std::vector< demos::demo_moment_t >& moments, std::int32_t moments_lag, std::int32_t tick,
	              vector_t& angles ) noexcept;

	// how far apart two views are, in degrees: the larger of the pitch's and
	// the yaw's (around the circle) differences.
	float view_apart( const vector_t& one, const vector_t& other ) noexcept;

	// part of the way from one view to another (0 to 1): the yaw the short
	// way around.
	vector_t view_between( const vector_t& from, const vector_t& to, float part ) noexcept;

	// view_at and path_at between two ticks (#919): the run's view and place
	// part of the way from one tick to the next, as the client draws them
	// between its positions. across a portal, the place of the tick before.
	// the view goes from one packet's to the next's when they are at most
	// max_step apart (#922), across a portal the next's at once.
	bool view_at( const std::vector< demos::demo_usercmd_t >& commands, const std::vector< demos::demo_moment_t >& moments, std::int32_t moments_lag, double tick,
	              vector_t& angles ) noexcept;
	bool path_at( const std::vector< demos::demo_moment_t >& moments, double tick, path_t& path ) noexcept;

	// the tick, with its fraction, that the client draws its player at
	// (#919): it shows the player between the last two positions the
	// server sent, step ticks apart (2 in single player, where the server
	// runs two ticks a frame), so a step behind the newest (newest) plus
	// the seconds since it came, never past it.
	double drawn_tick( std::int32_t newest, std::int32_t step, float since ) noexcept;

	// ---- pings, countdowns and taunts (#856) -----------------------------------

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
	bool signal_command( const demos::demo_signal_t& signal, std::int32_t slot, const vector_t& angles, std::string& command );

	// the first signal at or after a tick; signals in tick order.
	std::size_t first_signal( const std::vector< partner_signal_t >& signals, std::int32_t tick ) noexcept;

	// ---- what the player carried (#914) --------------------------------------------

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

	// how far our object may be from the run's to be taken for it, in units:
	// a hold in our game ends some way from the run's.
	inline constexpr float match_reach{ 96.0f };
	// how far our object in the run's own index may be: an object made
	// during the run (a dropper's cube) comes some ticks later in our game
	// than in the run, still falling when the run took it (Buttons' 225
	// units above, #1009).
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
	std::int32_t match_entity( std::int32_t recorded, const vector_t& position, entity_fn_t entity, void* context, float reach = match_reach );

	// the first drop whose rest isn't checked by a tick; drops in order.
	std::size_t first_drop( const std::vector< partner_drop_t >& drops, std::int32_t tick ) noexcept;

	// an object the run's player held (#1000): from the first packet it is
	// held in to the first it isn't (the demo's end when held to it), and
	// where it was in each packet in hand. while the run holds it, ours is
	// kept in front of the player as the run held its own (#1004, Replay's
	// held sync): through a portal of its own that didn't land in our game
	// the player is moved past the wall, and what it holds would stay
	// behind it (Bridge Testing's ball, which opens the first door once it
	// is taken in by the laser's socket).
	struct partner_held_t {
		std::int32_t                        m_entity;  // the run's index
		std::int32_t                        m_from;
		std::int32_t                        m_to;
		std::vector< demos::demo_moment_t > m_path;
		std::int32_t                        m_ours{ -2 };     // our index; -1 none, -2 not looked for yet
		std::int32_t                        m_off{ };         // ticks in a row ours was away from the player's hands
		std::int32_t                        m_moved{ -1 };    // the run's last tick it moved before the pickup (carried_t::m_moved)
		std::vector< demos::demo_moment_t > m_coming{ };      // caught in flight: its places before the pickup (carried_t::m_coming)
		char                                m_name[ 64 ]{ };  // its m_iName (carried_t::m_name)
		bool                                m_flown{ };       // ours was put on its flight this level (Replay::fly)
	};

	// the spans the demo's player held something, in pickup order.
	void held_from( const std::vector< demos::carried_t >& carried, std::vector< partner_held_t >& held );

	// how high a player's eye is above its feet, standing.
	inline constexpr float eye_height{ 64.0f };
	// where an object the run's player at then held at object is held by a
	// player at to: the same distance in front of its eye, along its view.
	vector_t held_in_front( const path_t& then, const vector_t& object, const path_t& to ) noexcept;

	// an object made during the run (a dropper's cube) has no places in
	// the demo: its class's baseline comes in a string table update, which
	// the demo reader doesn't read. while held, it is taken to be
	// held_distance in front of the player's eye (moments), one place for
	// each of the player's moments in hand (#1004).
	inline constexpr float held_distance{ 64.0f };
	void                   guess_held_path( const std::vector< demos::demo_moment_t >& moments, demos::carried_t& carried );

	// ---- what the run did to the world (#1004) ---------------------------------------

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
		vector_t       m_angles;           // a portal's facing in the run (#1007)
		std::int32_t   m_landed{ -1 };     // our server tick it happened on in our game; -1 not yet
		std::int32_t   m_delivered{ -1 };  // our server tick it was done for the player; -1 not
		bool           m_echoed{ };        // what was done was heard back (relay_heard)
		bool           m_missed{ };        // neither: it couldn't be done
		std::int32_t   m_armed{ -1 };      // the run's tick its relay was last looked for
		bool           m_misplaced{ };     // a portal: our shot put it elsewhere in its turn (#1009)
	};

	// how far, in the run's ticks, an outcome in our game may come before the
	// run's packet that has it, and after it before it is done for the
	// player: the run's own moment lies up to a guest's packet step (3 or 4
	// ticks) before its packet.
	inline constexpr std::int32_t outcome_early{ 6 };
	inline constexpr std::int32_t outcome_late{ 6 };
	// a portal our shot put more than portal_reach from the run's place in
	// its turn is placed for the player on the run's tick, not outcome_late
	// after it (#1009: Doors' orange portal 1 at 545, shot from inside the
	// floor portal, landed 687 units off; placed 8 ticks late, blue came out
	// of it after orange's next shot had moved the pair).
	bool misplaced( const partner_outcome_t& outcome, std::int32_t portal, const vector_t& position, std::int32_t tick ) noexcept;
	// the run's ticks before an outcome its entity is set up to say when it
	// happens in our game (Replay's relay).
	inline constexpr std::int32_t outcome_arm{ 30 };
	// a floor button went down under the run's player when the player's
	// middle was this near it, in units, and nearer than the other player.
	inline constexpr float touch_reach{ 96.0f };
	// a button went down from the run's player's use when its eye was this
	// near it, in units, within use_lead ticks after the use.
	inline constexpr float        use_reach{ 192.0f };
	inline constexpr std::int32_t use_lead{ 12 };
	// how far a use reaches from the eye to what it uses at a run tick:
	// straight, or through a pair of portals open then (the run's gates),
	// from the eye to one and from the other to it. a use goes through
	// portals: Buttons' two lower race_buttons are used through the
	// floor portals beside them (#1009).
	float use_distance( const std::vector< demos::gate_t >& gates, std::int32_t tick, const vector_t& eye, const vector_t& target ) noexcept;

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
	// as in the run nearest its place, or the object of class nearest at.
	// false for a portal, which our game says itself.
	inline constexpr const char* outcome_relay{ "p2sr_outcome" };
	bool                         relay_command( const partner_outcome_t& outcome, std::int32_t slot, const char* class_name, const vector_t& at, std::string& command );
	// an input heard in our game that is the relay's: the slot, the run's
	// entity and whether it went down (pressed, picked up) or up.
	bool relay_heard( const char* target, const char* input, const char* parameter, std::int32_t& slot, std::int32_t& entity, bool& down ) noexcept;
	// the console line that does an outcome for the player slot in our game
	// as the run's player did it, with the player as the activator: PressIn
	// or PressOut on a floor button, Use on a button or on the object (of
	// class, at at) to pick it up, the player's ForceDropPhysObjects to drop
	// what it holds. false for a portal.
	bool deliver_command( const partner_outcome_t& outcome, std::int32_t slot, const char* class_name, const vector_t& at, std::string& command );

	// ---- the run's portals (#1007) ---------------------------------------------------

	// a portal the player placed in our game (0 the pair's first, 1 its
	// second) on the run's tick is the run's portal outcome: the same one of
	// the pair, within portal_reach of the run's place, from outcome_early
	// before the run's tick to outcome_late after it.
	bool portal_lands( const partner_outcome_t& outcome, std::int32_t portal, const vector_t& position, std::int32_t tick ) noexcept;

	// where our game last placed one of the player's own portals since the
	// level started; not known before its first placement there.
	struct own_portal_t {
		vector_t m_position;
		bool     m_known;
	};

	// the prop_portal of the player slot's (0, 1) own pair, 1 or 2 (#1026):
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
	portal_fallback_t portal_fallback( const partner_outcome_t& outcome, const own_portal_t& ours, std::int32_t linked ) noexcept;

	// how near where our game last placed it, in units, the player's own
	// portal is looked for.
	inline constexpr float portal_find_reach{ 8.0f };
	// the console line that moves the player's own portal to the run's place
	// and facing with its NewLocation input: the same step that ends a
	// placement by a shot, without the shot (docs/re/portal_placement.md).
	// linked: the prop_portal of that index; place: the prop_portal at
	// ours. false for any other outcome or fallback.
	bool place_portal_command( const partner_outcome_t& outcome, portal_fallback_t fallback, const own_portal_t& ours, std::int32_t linked, std::string& command );

	// ---- one demo, one player ---------------------------------------------------------

	// what a Replay plays, read from a demo: its commands and positions on
	// the run's clock, its signals and drops, the recording player's state
	// in each packet (its crouch, for the game tests), the run's start (its
	// timer's, when the demo has it) and the lag (-1: no packet tells), the
	// run's gates (#962: from both demos of the run once the other's is
	// shared), and from its header the runner and the map.
	struct replay_demo_t {
		std::vector< demos::demo_usercmd_t > m_commands;
		std::vector< demos::demo_moment_t >  m_moments;
		std::vector< partner_signal_t >      m_signals;
		std::vector< partner_drop_t >        m_drops;
		std::vector< partner_held_t >        m_held;
		std::vector< demos::press_change_t > m_presses;   // the buttons' changes it saw (#1004)
		std::vector< partner_outcome_t >     m_outcomes;  // what its player did to the world (#1004)
		std::vector< demos::taken_t >        m_taken;     // what the other robot picked up (#965)
		std::vector< demos::runner_state_t > m_runner_states;
		std::vector< demos::gate_change_t >  m_gate_changes;
		std::vector< demos::gate_t >         m_gates;  // on the server's clock, like m_run_start
		std::int32_t                         m_run_start{ -1 };
		std::int32_t                         m_timer_start{ -1 };  // the run's timer's own start; -1 when the demo hasn't it
		std::int32_t                         m_last_server{ -1 };  // the server's tick of its last packet
		bool                                 m_shared_timer{ };    // its timer's start is the other robot's demo's (#954)
		std::int32_t                         m_lag{ -1 };
		robot_t                              m_robot{ robot_t::none };  // the recording player's in coop
		char                                 m_runner[ 64 ]{ };
		char                                 m_map[ max_map_name ]{ };
	};

	// reads a demo's bytes for the split-screen player slot (its signals
	// are sent as that player). the run starts where its timer did, else
	// final_ticks (the run's time, 0 when it isn't known) before its end,
	// else at the demo's first packet. false when it has no commands,
	// positions or server ticks.
	bool read_replay( const std::uint8_t* data, std::size_t size, std::int32_t slot, std::int32_t final_ticks, replay_demo_t& demo );

	// how far apart the last commands (or packets) of two demos of one coop
	// run are at most, in ticks: a second.
	inline constexpr std::int32_t same_run_ticks{ 60 };

	// two demos' last commands (on their server clocks) are of one run.
	bool same_run( std::int32_t last_command, std::int32_t other_last_command ) noexcept;

	// a coop run's two demos share the server's ticks. a demo without its
	// run's timer (a guest's that began recording after the timer started,
	// #954) takes the timer's start from the other robot's demo of the same
	// run: other_start, where other_last (its last packet) is within
	// same_run_ticks of this one's. false, and the demo as it was, when it
	// has its own or the other hasn't one (other_start -1).
	bool take_timer( std::int32_t other_start, std::int32_t other_last, replay_demo_t& demo ) noexcept;
	// the same from the other demo's bytes.
	bool share_timer( const std::uint8_t* other, std::size_t size, replay_demo_t& demo );
	// the other robot's demo of the same run adds what it saw to the gates
	// (#962): its view had what this one's didn't. false, and the gates as
	// they were, for a demo of another run or one whose entities can't be
	// read.
	bool share_gates( const std::uint8_t* other, std::size_t size, replay_demo_t& demo );

	// what the run's player did to the world (#1004), by tick, from the
	// demo's moments, commands, buttons (m_presses), what it held and its
	// robot's portals: each floor button that went down within touch_reach
	// of the player's middle and nearer it than the other player (other's
	// moments; null: no check), and its coming up again; for each use, the
	// nearest button that went down within use_reach of its eye
	// (use_distance) up to use_lead ticks after it; each object it picked up and dropped; each
	// portal of its own it placed.
	void outcomes_from( const replay_demo_t& demo, const std::vector< demos::demo_moment_t >* other, std::vector< partner_outcome_t >& outcomes );
	// the other robot's demo of the same run tells which buttons it pressed
	// itself: the outcomes are made again with its positions. false, and
	// the outcomes as they were, for a demo of another run.
	bool share_outcomes( const std::uint8_t* other, std::size_t size, replay_demo_t& demo );

	// ---- waiting for the player (#963, docs/recorded_partner_adaptive.md) ----

	// how near a gate's middle, in units, the run's path went through it.
	inline constexpr float gate_reach{ 128.0f };
	// how near the run's a player's portal must land to be the one it went
	// through or waited for, in units: a portal is 64 wide, and on Lasers
	// blue's next pair lands 71 and 108 units from its first (#965).
	inline constexpr float portal_reach{ 48.0f };
	// the ticks after a gate opened in the run that are always played
	// before waiting for it: what the player did then may be what opened it
	// (its own way up to the exit door), and then it opens in our game too.
	inline constexpr std::int32_t hold_after_open{ 2 };
	// the most ticks the run is waited for after its gate opened in our game:
	// a door is open by then. The run may have got there much later (#964:
	// the airlock's far door), and the partner doesn't stand there that long.
	inline constexpr std::int32_t gate_settle{ 40 };
	// waiting, the partner looks at the player when they are this near, in
	// units (#964), turning at most idle_turn degrees a tick; once it goes on
	// its view eases back to the run's over idle_ease ticks.
	inline constexpr float        idle_watch_reach{ 512.0f };
	inline constexpr float        idle_turn{ 1.5f };
	inline constexpr std::int32_t idle_ease{ 15 };
	// the view, pitch and yaw, from one place toward another.
	vector_t facing( const vector_t& from, const vector_t& to ) noexcept;
	// a view turned toward another, by at most most degrees in pitch and yaw.
	vector_t turned_toward( const vector_t& from, const vector_t& to, float most ) noexcept;

	// an input in our game (the entity_input event's) that opens the gate
	// named gate of kind: Open on a door or one of its entities (named
	// gate-...), or Disable on its player block (an airlock's func_brush),
	// or SetAnimation open (a prop exit door); Disable on a fizzler; Open,
	// Close or SetPosition on a mover; Use on an object picked up (#965).
	// names, inputs and the parameter match in any case, as the game's do:
	// its string pool keeps the first spelling it saw, so Open arrives as
	// open on a map that wrote open before (#1000).
	bool opens( const char* gate, demos::gate_kind_t kind, const char* target, const char* class_name, const char* input, const char* parameter = "" ) noexcept;
	// a portal placed in our game by the player (not the partner) that
	// opens a portal gate: the same one of the pair, within portal_reach of
	// the run's (#965).
	bool opens( const demos::gate_t& gate, const portal_placed_event_t& event, std::int32_t partner ) noexcept;

	// a portal moved to a portal gate's place, within portal_reach, by its
	// NewLocation input ("x y z pitch yaw roll"): the client places a portal
	// of a run that way when its shot didn't land (#1007), with no
	// portal_placed event, so a driven player's placed portal opens the
	// partner's hold as its shot would have (#1009).
	bool moved_to( const demos::gate_t& gate, const char* class_name, const char* input, const char* parameter );

	// a run's moment is on the ground when it goes up or down no faster
	// than this, in units a second.
	inline constexpr float standing_speed{ 4.0f };
	// the run's tick to wait at for a gate: the last before its path came
	// within gate_reach of the gate after it opened, and not before
	// hold_after_open ticks after the opening; where the path was in the
	// air then, the last moment on the ground before (#964), if there was
	// one since. -1 when the path never came that near (it didn't go
	// through) or the gate's place isn't known.
	std::int32_t hold_tick( const demos::gate_t& gate, const std::vector< demos::demo_moment_t >& moments ) noexcept;

	// waiting, the partner keeps this far from the other player, in units:
	// a player is 32 wide, and nearer they get stuck in each other (#965).
	inline constexpr float player_clearance{ 40.0f };
	// a player is this tall: one standing on or under the other, nearer
	// across than player_clearance, is in them too.
	inline constexpr float player_height{ 72.0f };
	// whether players at these two places (their feet) are in each other:
	// nearer than player_clearance across and player_height up or down.
	bool too_near( const vector_t& one, const vector_t& other ) noexcept;
	// how far back along its run it goes for that, at most, in units, and
	// how fast it walks there, in units a second.
	inline constexpr float clear_back_reach{ 256.0f };
	inline constexpr float clear_speed{ 150.0f };
	// where a partner waiting at a run's tick stands clear of the other
	// player at other: the latest moment of the run at or before the tick
	// that is on the ground and not too_near other, not back
	// through a portal nor further than clear_back_reach; false for none.
	bool clear_spot( const std::vector< demos::demo_moment_t >& moments, std::int32_t tick, const vector_t& other, vector_t& spot ) noexcept;

	// the other robot's actions a step of the partner's run (its portal
	// shot) waits for in our game: those this many ticks before it (#965).
	inline constexpr std::int32_t depends_window{ 90 };
	// where the run waits for the player, with the gate it waits for and
	// how long after its opening the run got there.
	struct run_hold_t {
		std::int32_t  m_tick;
		demos::gate_t m_gate;
		std::int32_t  m_after;
		bool          m_step;  // before its own portal shot or press, not at the gate
	};
	// every hold of a run (#963 to #965), by tick:
	// - each door, fizzler and mover that opened during the run and the
	//   path went through (hold_tick), the run's lead capped by gate_settle;
	// - each pair of the other robot's portals the path went through, at
	//   its approach to the entry;
	// - before each of its own portal shots, each of the other robot's
	//   portals and named pickups depends_window before the shot, at the
	//   last moment on the ground since then.
	// - before each of its presses the run made after the other robot's
	//   press of its twin (press_pairs), for the twin, at the last moment
	//   on the ground depends_window before it (#1032).
	void run_holds( const replay_demo_t& demo, std::vector< run_hold_t >& holds );
	// a run tick the run waits at: until its gate opened in our game as
	// long before as it had in the run (a door takes a while to open), or
	// for a number of server ticks (the test mode's slower drive).
	// one of our movers watched; m_index -2 before it is looked up, -1 for
	// none of that name.
	struct watched_t {
		std::int32_t m_index{ -2 };
		vector_t     m_rest{ };
		vector_t     m_rest_angle{ };
		bool         m_moving{ };
		std::int32_t m_moved{ -1 };  // our server tick it last started moving
	};
	struct replay_hold_t {
		std::int32_t  m_tick;
		std::int32_t  m_ticks;    // -1: for the gate
		std::int32_t  m_after;    // the run got there this long after the gate opened
		demos::gate_t m_gate;     // its name empty for a hold by ticks
		std::int32_t  m_opened;   // our server tick the gate opened at; -1 not yet
		std::int32_t  m_waited;   // server ticks waited there
		bool          m_open;     // done with: let go, or passed without waiting
		bool          m_waiting;  // the run got there before it was done with
		bool          m_twin{ };  // a mover with a twin (has_twin): watched
		watched_t     m_mover{ };
	};

	// a hold whose gate hasn't opened in our game lets go this long past the
	// run's own lead there (m_after), in server ticks (60 s, #1000): the
	// partner never stands still for good when its gate opens through
	// something it doesn't hear of, or doesn't open in our game at all.
	inline constexpr std::int32_t hold_give_up{ 3600 };

	// ---- catching an object in flight (#1026) ----------------------------------------

	// an object the run caught in flight comes on the world's clock (Bridge
	// Testing's ball_fake, flung across the room every 300 ticks): the
	// partner's run reaches the catch out of step with it when our run
	// started at another point of the world's cycle than the run's did.
	// before such a catch the replay waits, standing, until one of our
	// objects that can be carried is within catch_reach of where the run's
	// object was there, then goes on: the object and the partner come to the
	// catch together. a catch is one that moved catch_travel units or more
	// in its flight (demos::carried_t::m_coming), far from the player
	// (catch_apart) where the wait is. the wait is at the last moment on the
	// ground from catch_window to catch_lead ticks before the catch, and
	// gives up after catch_give_up ticks (two of Bridge Testing's cycles).
	inline constexpr std::int32_t catch_lead{ 30 };
	inline constexpr float        catch_travel{ 256.0f };
	inline constexpr float        catch_apart{ 128.0f };
	inline constexpr float        catch_reach{ 48.0f };
	inline constexpr std::int32_t catch_give_up{ 600 };
	// the run's tick to wait at before the catch of held, and where its
	// object was then; false when held isn't a catch.
	bool catch_hold( const replay_demo_t& demo, const partner_held_t& held, std::int32_t& tick, vector_t& place ) noexcept;

	// the world's clock of an object it catches (#1032): Bridge Testing's
	// ball_fake comes on a cycle of the map's own (made, it falls into a pit
	// and is made again, about every 300 ticks) that started at the map's
	// load, not at the run's start, and the demo never sees it made: the
	// player first sees it in flight. so the cycle can't be lined up from
	// the demo; the flight is. where the run's object was at the start of
	// its kept flight (carried_t::m_coming), ours of the same name is put
	// there with the run's speed: it flies on as the run's did, and the
	// catch's wait (catch_hold) ends at once. ours already within
	// catch_reach is left alone (a dropper's cube that falls in step).
	// false when held isn't a catch, has no name, or its flight is one
	// place.
	bool flight_start( const replay_demo_t& demo, const partner_held_t& held, demos::demo_moment_t& start, vector_t& velocity ) noexcept;

	// presses made together (#1032): two movers of one make (twins: their
	// moves as long, within twin_slack ticks; Bridge Testing's two end
	// levers, which hold their state only while they swing) opened within
	// pair_window ticks of each other, at least one by this player's use
	// (own_press: a use up to use_lead ticks before it opened, its eye
	// within use_reach and nearer it than any other mover that started
	// then). the presses must come as close together as in the run, the
	// other player's or its own (Bridge Testing's orange presses both, 10
	// ticks apart):
	// - the other player's first in the run: its press waits for the
	//   other's to move in our game (run_holds, a step hold);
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
	// a mover with a twin opened within pair_window ticks of it, pressed by
	// either player: a hold for it is ended by watching it start to move
	// (Replay::watch_movers), as its first input can come ~30 ticks later.
	bool has_twin( const replay_demo_t& demo, const demos::gate_t& gate ) noexcept;
	// the run's tick of the use that opened gate, a mover; -1 when this
	// player didn't.
	std::int32_t own_press( const replay_demo_t& demo, const demos::gate_t& gate ) noexcept;
	void         press_pairs( const replay_demo_t& demo, std::vector< press_pair_t >& pairs );
	// the console line that opens our mover named name; false for a name the
	// line can't hold.
	bool press_command( const char* name, std::string& command );

	// ---- skipping ahead to the player (#967) ----------------------------------

	// the player waits at a gate ahead of the partner while they stay this
	// near its middle, or the partner's place in its run at the hold there,
	// in units.
	inline constexpr float skip_reach{ 256.0f };
	// how long the player waits there before the partner skips ahead, in
	// server ticks (3 s).
	inline constexpr std::int32_t skip_after{ 180 };
	// a skip gains at least this many of the run's ticks (1 s): a shorter
	// way the partner walks.
	inline constexpr std::int32_t skip_least{ 60 };
	// it lands this many ticks before what it does itself on the way.
	inline constexpr std::int32_t skip_lead{ 30 };

	// the hold ahead of the run's tick from that the player at player waits
	// at: the first door, fizzler or mover hold after from with the player
	// within skip_reach of its gate's middle or of the run's place there,
	// each hold before it done with or its gate opened in our game. null
	// when a gate before it isn't open, or the player is near none.
	const replay_hold_t* skip_hold( const std::vector< replay_hold_t >& holds, const std::vector< demos::demo_moment_t >& moments, std::int32_t from,
	                                const vector_t& player ) noexcept;

	// the run's tick a skip from the run's tick from toward the hold at to
	// lands on: the last moment on the ground at or before to, and skip_lead
	// before the first thing on the way the partner does itself, a shot or
	// use (syncs) or the opening of a door, fizzler or mover no hold waits
	// for (its own button may open it). an object it picks up later lay
	// still for some time before the run took it: the skip gains no more
	// than that, less skip_lead, as the world's clock doesn't skip (#1026).
	// -1 when that gains less than skip_least.
	std::int32_t skip_landing( const replay_demo_t& demo, const std::vector< replay_hold_t >& holds, std::int32_t from, std::int32_t to ) noexcept;

	// the engine's side of a replay: the command source and teleport for
	// one player (0, 1), a console command for its signals, for what it
	// drops one of the server's entities and a teleport of it (optional:
	// without them a dropped object goes where the inputs put it; problem
	// says once why it can't be moved), and the player's own view on its
	// client (optional: false when that player's view isn't this client's
	// to set).
	struct replay_sources_t {
		bool ( *m_set_source )( void* context, std::int32_t player, command_source_fn_t source, void* source_context );
		bool ( *m_teleport )( void* context, std::int32_t player, const vector_t* position, const vector_t* angles, const vector_t* velocity );
		run_command_fn_t m_run;
		entity_fn_t      m_entity;
		bool ( *m_move )( void* context, std::int32_t index, const vector_t* position, const vector_t* angles, const vector_t* velocity );
		void ( *m_problem )( void* context, const char* why );
		void* m_context;
		bool ( *m_set_view )( void* context, std::int32_t player, const vector_t& angles );
		// placement every tick (#1108; optional: without them the player is
		// steered and pulled back): the player put at a place with a
		// velocity without a teleport, and its own movement off or on.
		bool ( *m_place )( void* context, std::int32_t player, const vector_t& position, const vector_t& velocity );
		bool ( *m_set_moves )( void* context, std::int32_t player, bool moves );
	};

	// what a tick of following did, for the owner to say.
	enum class follow_t : std::uint8_t {
		none,
		pulled_back,  // moved back to its run at once
		ended,        // the run's last command is past, once
		skipped,      // moved ahead along its run to the other player (#967)
	};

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
		// gates (share_gates).
		void load( const std::string& path, std::int32_t slot, std::int32_t final_ticks, const std::string& other = { } );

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
		// demo. false when its controls can't be taken over in this game. a
		// demo still being read plays once taken.
		bool start( std::int32_t level_tick );

		// our challenge mode timer started on the server's tick (#916): it
		// stands for the run's start from now on, so the run's time is
		// ours. in coop it starts again once both players are in, as the
		// run's did; the last start counts.
		void timer_started( std::int32_t tick );
		// each tick: the run is where its timer counted the ticks ours has
		// (#916), so a tick our timer missed doesn't put the run ahead of
		// it. only for a demo with its timer; ticks -1 changes nothing.
		void timer_ticks( std::int32_t server_tick, std::int32_t ticks ) noexcept;

		// the player gets its own controls back; the demo stays for the next
		// start.
		void release( );

		// release( ), and the demo and a read in progress go.
		void clear( );

		// once per server tick (another call on the same tick does nothing):
		// the run's signals and drops up to it, and the player, as the server
		// has it, steered back within reach or moved back beyond it, against
		// where the run was after the last command the player ran (#919). at
		// the run's end it stands still. signals off plays none.
		follow_t follow( std::int32_t server_tick, const player_state_t& player, std::int32_t reach, bool signals );

		// once per frame, with the seconds since the last one: the player's
		// view on its client the run's at the moment the client draws it
		// (drawn_tick), between the run's ticks, so it turns as smoothly as
		// the player moves (#919). the run's tick it is for, -1 for none.
		double view( std::int32_t server_tick, float frame_time );

		// where the player's portals land, to compare with the run's (its
		// portal outcomes); the other player's open the portal gates it
		// places (opens).
		void portal( const portal_placed_event_t& event );
		// an input in our game on the server's tick: the relay's (outcome)
		// say an outcome's entity did it (#1004).
		void heard( const char* target, const char* input, const char* parameter, std::int32_t server_tick );

		// the run waits at the run's tick for ticks server ticks, or until
		// the gate opened in our game (gate_opened, portal) at least after
		// ticks ago, as the run got there that long after it opened: the
		// player stands still there with the run's view, its signals and
		// drops wait too, and the run goes on later by the time waited.
		// holds go with the demo; each level start waits at them again. a
		// gate's hold that hasn't opened lets go hold_give_up past after.
		void hold( std::int32_t tick, std::int32_t ticks );
		void hold( std::int32_t tick, const demos::gate_t& gate, std::int32_t after = 0 );
		// an input in our game on the server's tick, with its parameter: the
		// gates it opens (opens) are open.
		void gate_opened( const char* target, const char* class_name, const char* input, std::int32_t server_tick, const char* parameter = "" );
		// the other player, whom the partner looks at while it waits; set
		// before each follow.
		void watch( const player_state_t& other ) noexcept {
			m_watched = other;
		}
		// the server ticks the run waited since the level's start: its clock
		// is that much behind ours.
		std::int32_t waited( ) const noexcept {
			return m_shift;
		}
		const std::vector< replay_hold_t >& holds( ) const noexcept {
			return m_holds;
		}
		// the hold the run waits at now; null while it doesn't wait (#966).
		const replay_hold_t* waiting_at( ) const noexcept;
		// no holds any more (Wait for me turned off, #966): a wait in
		// progress ends, the time waited stays.
		// a catch's wait (catch_hold) stays: it is the world's, not the
		// player's.
		void clear_holds( ) noexcept {
			m_holds.erase( std::remove_if( m_holds.begin( ), m_holds.end( ),
			                               []( const replay_hold_t& hold ) {
				                               return hold.m_gate.m_kind != demos::gate_kind_t::catches;
			                               } ),
			               m_holds.end( ) );
		}
		// Skip ahead to me (#967): with the other player waiting at a gate
		// ahead (skip_hold) for skip_after ticks, follow moves the player
		// ahead along its run to where skip_landing says, never past a gate
		// that isn't open in our game, and says skipped.
		void set_skip( bool skip ) noexcept {
			if( skip != m_skip )
				m_skip_from = -1;
			m_skip = skip;
		}
		// the run's ticks skipped since the level's start: its clock is that
		// much ahead of ours.
		std::int32_t skipped( ) const noexcept {
			return m_skipped;
		}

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
		// pull-backs, hard syncs (shots and uses) and dropped objects put on
		// the run's path since the replay was taken.
		// placed on its run every tick (#1108), not steered.
		bool placing( ) const noexcept {
			return m_sources.m_place && m_sources.m_set_moves;
		}
		std::uint32_t jumps( ) const noexcept {
			return m_jumps;
		}
		std::uint32_t pull_backs( ) const noexcept {
			return m_pull_backs;
		}
		// pull-backs since the run last started (start), and how far the
		// last one moved the player, in units.
		std::uint32_t run_pull_backs( ) const noexcept {
			return m_run_pull_backs;
		}
		float pulled_by( ) const noexcept {
			return m_pulled_by;
		}
		std::uint32_t hard_syncs( ) const noexcept {
			return m_syncs;
		}
		std::uint32_t placed_drops( ) const noexcept {
			return m_placed;
		}
		// the run's outcomes since the level started (#1004): those that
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

		// the run's tick for ours, the time waited taken off.
		std::int32_t run_tick( std::int32_t server_tick ) const noexcept;
		// follow's run tick: a hold the run gets to keeps it there.
		std::int32_t held_tick( std::int32_t server_tick );
		// the hold a command for the run's tick waits at; null for none.
		const replay_hold_t* hold_at( std::int32_t tick ) const noexcept;
		// follow's idle view at the hold it waits at (null: none).
		void idle( const replay_hold_t* held, const player_state_t& player );
		// the run's view, or the idle view while waiting and easing back.
		vector_t idle_view( const vector_t& run ) const noexcept;
		// follow's skip ahead at the run's tick (set_skip): true when the
		// player was moved.
		bool skip_ahead( std::int32_t server_tick, std::int32_t tick, const player_state_t& player );

		void insert_hold( replay_hold_t hold );
		void join_loader( );
		void forget( );
		void sync( const demos::demo_usercmd_t& recorded );
		// the player put where its run is (#1108), false when it can't be.
		bool place( const player_state_t& player, const path_t& path, std::int32_t ran, std::int32_t at );
		// its own movement back, when placing turned it off.
		void give_moves_back( );
		void signal( std::int32_t tick, bool on );
		void place_drops( std::int32_t tick );
		void place( partner_drop_t& drop, std::int32_t tick );

		// outcomes.cpp (#1004): follow's outcomes up to the run's tick, each
		// set up outcome_arm ahead and done for the player outcome_late
		// after it unless it happened in our game; and what the run holds,
		// kept in the player's hands.
		void outcomes( std::int32_t tick, std::int32_t server_tick );
		void arm( partner_outcome_t& outcome );
		void deliver( partner_outcome_t& outcome, std::int32_t server_tick );
		void land( partner_outcome_t& outcome, std::int32_t server_tick, const char* how );
		// a portal of the run's its own shot didn't land: placed for it.
		void place_portal( partner_outcome_t& outcome, std::int32_t server_tick );
		// our object for the run's at a place: its index, class and place.
		bool ours( std::int32_t entity, const vector_t& position, std::int32_t& index, server_entity_t& found ) const;
		// our object is near the player's eye: in its hands.
		bool in_hands( const server_entity_t& object ) const noexcept;
		void hold_objects( std::int32_t tick, const player_state_t& player );
		// ours of an object the run catches put on the run's flight on its
		// tick (flight_start); passed over by a jump ahead.
		void fly( std::int32_t tick );
		// presses made together with the other player's (press_pairs).
		void press_together( std::int32_t tick, std::int32_t server_tick );
		void watch_movers( std::int32_t tick, std::int32_t server_tick );
		void watch( watched_t& watched, const char* name, std::int32_t server_tick );
		// holds for the mover named name: it started moving (watch).
		void gate_moved( const char* name, std::int32_t server_tick );
		void reset_outcomes( std::size_t from );

		replay_sources_t m_sources{ };
		const char*      m_name{ "replay" };
		bool             m_move_failed{ };  // said once per set_sources

		std::int32_t                 m_slot{ -1 };
		replay_demo_t                m_demo;
		bool                         m_source_set{ };
		std::int32_t                 m_start_tick{ -1 };    // the server's tick that stands for the run's start
		std::int32_t                 m_last_command{ };     // the run's server tick of its last command
		std::int32_t                 m_last_tick{ -1 };     // the server tick last followed
		std::int32_t                 m_last_sync{ -1 };     // the run's tick of the last command synced for
		std::int32_t                 m_command_tick{ -1 };  // the run's tick of the newest command the player was given
		float                        m_steered_up{ };       // the vertical speed the last steer added
		std::int32_t                 m_view_tick{ -1 };     // the server tick the view last moved on from
		std::int32_t                 m_view_step{ 1 };      // how many ticks it moved on by
		float                        m_view_since{ };       // seconds since
		vector_t                     m_player_at{ };        // where the player was at the last server tick
		bool                         m_ended{ };
		std::uint32_t                m_pull_backs{ };
		std::uint32_t                m_run_pull_backs{ };
		float                        m_pulled_by{ };
		std::uint32_t                m_syncs{ };
		std::uint32_t                m_jumps{ };      // placements over a portal or further than a run goes in a tick
		bool                         m_moves_off{ };  // placing turned the player's own movement off
		std::uint32_t                m_placed{ };
		std::vector< replay_hold_t > m_holds;  // by run tick
		std::vector< press_pair_t >  m_pairs;
		std::int32_t                 m_shift{ };          // the server ticks waited
		std::int32_t                 m_clock_tick{ -1 };  // the run's tick follow last played
		player_state_t               m_watched{ };        // the other player (watch)
		vector_t                     m_idle_run{ };       // the run's view at the hold waited at
		vector_t                     m_idle_now{ };       // the view while waiting
		bool                         m_idling{ };
		std::int32_t                 m_idle_easing{ };  // ticks left easing back to the run's view
		vector_t                     m_clear_at{ };     // waiting, where it stands clear of the other player
		bool                         m_clearing{ };
		bool                         m_aside{ };         // it stepped clear at this hold: it walks, never pulled back
		bool                         m_skip{ };          // Skip ahead to me (set_skip)
		std::int32_t                 m_skipped{ };       // the run's ticks skipped
		std::int32_t                 m_skip_from{ -1 };  // the server tick the other player began to wait at m_skip_hold
		std::int32_t                 m_skip_hold{ -1 };  // the run's tick of the hold they wait at
		std::size_t                  m_next_signal{ };
		std::int32_t                 m_signal_tick{ -1 };  // the run's tick signals were played to
		std::size_t                  m_next_drop{ };
		std::int32_t                 m_drop_tick{ -1 };  // the run's tick drops were placed to
		std::size_t                  m_next_outcome{ };
		std::int32_t                 m_outcome_tick{ -1 };  // the run's tick outcomes were followed to
		std::vector< std::int32_t >  m_relayed;             // the run's entities whose relay is set up since the level started
		std::int32_t                 m_heard_tick{ -1 };    // the server tick and entity (2 x index + down) last heard from the relay
		std::int32_t                 m_heard_key{ -1 };
		std::uint32_t                m_outcomes_landed{ };
		std::uint32_t                m_outcomes_delivered{ };
		std::uint32_t                m_outcomes_missed{ };
		bool                         m_outcomes_reported{ };
		own_portal_t                 m_own_portals[ 2 ]{ };  // where our game last placed the player's own, since the level started
		// a shot waiting for the other player to be through its pair
		// (going_into): the run's tick of its command, the command, and the
		// run's tick it is fired at (-1 still waiting); the run's tick last
		// decided for, as a batch's older commands come again.
		std::int32_t     m_shot_from{ -1 };
		player_command_t m_shot{ };
		std::int32_t     m_shot_fire{ -1 };
		std::int32_t     m_shot_decided{ -1 };
		std::int32_t     shot_until( std::uint32_t buttons, std::int32_t tick ) const noexcept;
		bool             coming( const vector_t& place ) const;
		void             wait_shot( const demos::usercmd_t& recorded, const demos::usercmd_t* before, std::int32_t tick, player_command_t& command );

		// the demo is read here, then taken on the game thread.
		std::thread         m_loader;
		std::atomic< bool > m_loaded{ };
		bool                m_load_ok{ };
		replay_demo_t       m_load;
	};
}
