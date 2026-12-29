#pragma once

#include "bridge/bridge_logic.h"
#include "callback.h"
#include "carried_objects.h"
#include "clock_state.h"
#include "demo_files/demo_gates.h"
#include "demo_files/demo_usercmds.h"
#include "demo_load.h"
#include "demos/demo_values.h"
#include "drawn_view.h"
#include "events.h"
#include "game_state.h"
#include "live_game.h"
#include "outcomes.h"
#include "partner_body.h"
#include "partner_links.h"
#include "partner_relations.h"
#include "played_run.h"
#include "portal_spots.h"
#include "presses.h"
#include "recovery.h"
#include "replay_sources.h"
#include "run_demo.h"
#include "run_path.h"
#include "way_back.h"
#include "way_search.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// one player driven from a demo's recorded inputs (the recorded partner, or the test mode's
// p2sr_test_drive): set_sources, load the demo, take it once done, start with the level, follow every tick.
namespace p2sr::recorded_partner {
	// -- the replay --

	// as p2-practice plays a partner, the player is placed on its run every tick; from there the game runs its
	// command, for its next step, crouch, view, shots and uses. what it drops goes on the run's path and its signals
	// are sent. without the engine's placement it doesn't play at all (fail closed). nothing allocates per frame.
	class Replay {
	public:
		Replay( ) = default;
		~Replay( );
		Replay( const Replay& )            = delete;
		Replay& operator=( const Replay& ) = delete;

		// -- its demo --

		// the engine's side, and the name its console lines start with
		// (a literal). the replay in play is cleared first.
		void set_sources( const replay_sources_t& sources, const char* name );

		// reads the run for player slot (0, 1) on a thread of its own; done says when take has it. the demo in play
		// goes, but a level already started for the slot keeps its start.
		void load( const run_files_t& files, std::int32_t slot );

		// the read is done; take( ) makes it the replay's, false (and nothing
		// to play) when the demo couldn't be read.
		bool done( ) const noexcept {
			return m_load.m_done.load( std::memory_order_acquire );
		}
		bool take( );

		// a demo read elsewhere becomes the replay's, for player slot (tests).
		void use( replay_demo_t& demo, std::int32_t slot );

		// the player it drives, before its demo is there (a level can start first, as the partner's waits for a
		// download); load sets it too. another player's controls go back first.
		void set_slot( std::int32_t slot );

		// -- a level --

		// the level started on the server's level_tick, which stands for the run's start until the challenge mode
		// timer starts: the timeline starts over, and the player's commands come from the demo. false when its
		// controls can't be taken over or it can't be placed in this game. a demo still being read plays once taken.
		bool start( std::int32_t level_tick );

		// our challenge mode timer started on the server's tick: it stands for the run's start from now on, so
		// the run's time is ours.
		// in coop it starts again once both players are in, as the run's did; the last start counts.
		void timer_started( std::int32_t tick );

		// each tick: the run is where its timer counted the ticks ours has, so a tick our timer missed doesn't
		// put the run ahead of it. only for a demo with its timer; ticks -1 changes nothing.
		void timer_ticks( std::int32_t server_tick, std::int32_t ticks ) noexcept;

		// once per server tick (another call on the same tick does nothing): the run's signals and drops up to it, and
		// the player placed where the run was after the last command the player ran, clear of the other player
		// (watch). the first placement the game refuses stops it, saying why once (problem), and says failed.
		follow_t follow( std::int32_t server_tick, const player_state_t& player );

		// once per frame, with the seconds since the last one: the player's view on its client is the run's at
		// the moment the client draws it (drawn_tick), so it turns as smoothly as the player moves.
		// the run's tick it is for, -1 for none.
		double view( std::int32_t server_tick, float frame_time );

		// the player gets its own controls back; the demo stays for the next start.
		void release( );

		// release( ), and the demo and a read in progress go.
		void clear( );

		// -- what our game says --

		// where the player's own portals land, to compare with the run's (its portal outcomes).
		void portal( const portal_placed_event_t& event );

		// an input in our game on the server's tick. the relay's (outcome) say an outcome's entity did it; a
		// press group's logic hearing the runner's part, or its undoing, is its press link's event.
		void heard( const char* target, const char* input, const char* parameter, std::int32_t server_tick );

		// the other player, whom the partner keeps clear of, looks at while
		// it stands, and whose state its links read; set before each follow.
		void set_watched( const player_state_t& other ) noexcept {
			m_watched = other;
		}

		// a replay that stands in for a person (the test drive) doesn't give
		// way with its body (as p2-practice's driven players give way only to people).
		void set_gives_way( bool gives_way ) noexcept {
			m_gives_way = gives_way;
		}

		// the player at the screen is the one driven, and gets the controls back in the run: their view goes with
		// the run's mouse, not with the drawn player a step behind it, so it doesn't turn when they do.
		void set_own_view( bool own ) noexcept {
			m_own_view = own;
		}

		// -- how it is timed --

		// Partner timing: Adaptive (false) plays the track's links against our game's state, with a body; Exact
		// (true) plays it on its own clock, one track tick a server tick, and looks at no link.
		// takes effect at the next level start.
		void set_exact( bool exact ) noexcept {
			m_exact_next = exact;
		}
		bool exact( ) const noexcept {
			return m_exact;
		}

		// a takeover plays the other half of its run: as long as that lasts, this one is Exact too. from then on it
		// goes by the timing its level started with, as if it had all along.
		void keep_in_step( bool in_step );

		// what it does now besides the run's own inputs, for the demos (replay_report.cpp).
		struct doings_t {
			const char* m_timing{ "off" };  // "exact" or "adaptive" while it plays
			bool        m_undamaged{ };     // our game can't hurt its robot
			bool        m_recovers{ };      // it may go back in its run
			bool        m_goes_back{ };     // and does

			// the objects it keeps on the run's path: in its hands, let go, and falling by themselves.
			bool m_carried{ };
			bool m_released{ };
			bool m_falling{ };

			bool m_outcomes{ };     // a press, a pickup or a portal our game missed is done for it
			bool m_keeps_clear{ };  // it is put beside the other player, not into them
			bool m_own_view{ };     // its view goes with the run's mouse
		};

		doings_t doings( ) const noexcept;

		// -- going back in its run --

		// it may go back in its run (docs/recorded_partner.md, "Recoveries"): from the next level start on it also reads
		// what the run's buttons rest in. off by default; an Exact run never does. a demo loaded before has no ground to
		// walk back over (m_ways), so it only fades.
		void set_recovers( bool recovers ) noexcept {
			m_recovers = recovers;
		}
		bool may_go_back( ) const noexcept {
			return m_recovers;
		}

		// it does, this level: not in Exact.
		bool recovers( ) const noexcept {
			return m_recovers && m_adapts && !m_exact;
		}

		// on the next server tick it is put where the run was at an earlier tick of it, also after its end, and plays on
		// from there while our game goes on. false when it may not, or the tick isn't one it has played.
		bool go_back( std::int32_t tick );

		// the last tick of the run it plays a second time; -1 when it never went back.
		std::int32_t redo_until( ) const noexcept {
			return m_recovery.m_redo_until;
		}

		// player (0, 1) came back from a death.
		void respawned( std::int32_t slot ) noexcept;

		// the test drive's runner falls: in Exact, or one that may go back, which gets up by itself. it is put on its run
		// again at any tick, also in Exact. false as for go_back.
		bool let_fall( std::int32_t server_tick );
		bool put_back( std::int32_t tick );

		// how it gets back to its run, or none; and how often it did (way_back.h).
		const way_back_t& way_back( ) const noexcept {
			return m_way;
		}
		const way_counts_t& way_counts( ) const noexcept {
			return m_way_counts;
		}

		// the tests' slower player: the track stands at its tick for ticks server ticks, as at a link that is
		// freed after that long blocked. kept in both choices of Partner timing; each level start stands again,
		// but for one that is only for this level (once).
		void hold( std::int32_t tick, std::int32_t ticks, bool once = false );

		// the test drive's runner shoots each portal with the other button (p2sr_test_drive_swap_portals): its
		// recorded attack and attack2 exchanged, and its portals the other of its pair.
		void set_swap_portals( bool swap ) noexcept {
			m_swap_portals = swap;
		}

		// the run's start is that of another demo of the same run, whose clock this
		// one shares (a coop run's two demos have the same server ticks).
		void set_run_start( std::int32_t run_start ) noexcept {
			m_demo.m_run_start = run_start;
		}

		// a savestate is taken, or loaded: the clock and the links' states as they are, or as they were then.
		void save_clock( clock_save_t& save ) const;
		void load_clock( const clock_save_t& save );

		// a savestate of the same level is loaded after release( ): the run goes on from there as start( ) begins it.
		// false as there, or when nothing was saved.
		bool resume( const clock_save_t& save );

		// -- where its track is --

		// the track's position: its tick, with the fraction of a tick played.
		double track( ) const noexcept {
			return m_demo.m_run_start + m_into;
		}

		// that tick, without the fraction.
		std::int32_t whole_tick( ) const noexcept {
			return static_cast< std::int32_t >( std::floor( track( ) ) );
		}

		// the track's tick for our server's: played, or as it plays on.
		std::int32_t run_tick( std::int32_t server_tick ) const noexcept;

		// the run's tick the player's position stands for: that of the newest command it was given, when that is
		// at most max_step behind the server's, else the server's (server_tick on the run's clock).
		std::int32_t player_tick( std::int32_t server_tick ) const noexcept;

		// our server's tick that stands for the run's start: the level's,
		// then our timer's; -1 before the level starts.
		std::int32_t start_tick( ) const noexcept {
			return m_start_tick;
		}

		// the run's server tick of its last command.
		std::int32_t last_command( ) const noexcept {
			return m_last_command;
		}

		// -- why it stands --

		// the server ticks the partner stood (rate 0) since the level's start.
		std::int32_t waited( ) const noexcept {
			return m_waited;
		}

		// one state for each of the demo's links (m_links), for the HUD.
		const std::vector< link_state_t >& link_states( ) const noexcept {
			return m_states;
		}

		// the link the partner stands at now (an index into m_links); -1 while it plays, or stands for a test's hold.
		std::int32_t blocked_link( ) const noexcept {
			return m_blocked_link;
		}

		// why its body can't take its next step now (partner_body.h) or was released, none while it can, and the
		// server ticks it has stood for that alone (not at a link).
		body_reason_t stand( ) const noexcept {
			return m_stand;
		}
		std::int32_t stood( ) const noexcept {
			return m_stood;
		}

		// the tie it stands at (an index into the demo's m_ties); -1 for a need of its body, or none.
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

		// -- what it plays, and how that went --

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

		const replay_demo_t& demo( ) const noexcept {
			return m_demo;
		}

		// placements that were teleports (jump_reach) and dropped objects
		// put on the run's path since the replay was taken.
		std::uint32_t jumps( ) const noexcept {
			return m_jumps;
		}
		std::uint32_t placed_drops( ) const noexcept {
			return m_placed;
		}

		// the run's outcomes since the level started: those that happened in our game on their own, those done
		// for the player, and those that couldn't be done.
		std::uint32_t outcomes_landed( ) const noexcept {
			return m_counts.m_landed;
		}
		std::uint32_t outcomes_delivered( ) const noexcept {
			return m_counts.m_delivered;
		}
		std::uint32_t outcomes_missed( ) const noexcept {
			return m_counts.m_missed;
		}

		// the counts' line, once for each play of the run that got to an
		// outcome: at its end, a restart or when the demo goes.
		void report_outcomes( );

	private:
		// -- the demo (replay_load.cpp) --

		// on the loader's thread: a run's demos read into m_load.
		void load_on_thread( const run_files_t& files, std::int32_t slot );
		void join_loader( );

		// -- each tick (replay.cpp) --

		// the demo in play and what following it counted go.
		void forget( );

		// no command was given yet, and no shot waits.
		void forget_commands( );

		// a level's start: the track, its stand and the views; then the run's
		// objects, presses and outcomes, all still to come.
		void reset_clock( );
		void reset_objects( );

		// false when it can't be placed in this game, or its controls are refused.
		bool take_controls( );

		// our game answers a hull trace: the partner can have a body.
		bool traces( ) const;

		// nothing hurts the player. a spawn sets it afresh.
		void stop_damage( );

		// the velocity it goes on with from its place there, and how far beside its path it is.
		void set_motion( path_t& path, std::int32_t at, bool standing ) const;
		void own_velocity( path_t& path, std::int32_t at ) const;

		// the player put where its run is, false when it can't be.
		bool place( const player_state_t& player, const path_t& path, std::int32_t ran, std::int32_t at );

		// the game refused a placement: it stops, saying why once.
		follow_t fail( );

		// how far the game's ticks had it from its run, for the run's end line (the test runs' measure).
		void measure_off( const player_state_t& player, const path_t& path, std::int32_t at );
		void report_off( );

		void signal( std::int32_t tick );

		// the run's tick the view on the screen is from (view), the player being at now.
		double       view_tick( std::int32_t now ) const;
		std::int32_t next_trip( std::int32_t from, std::int32_t to ) const;

		// follow's idle view while it stands at a track tick (standing), and the run's view, or the idle one
		// while waiting and easing back.
		void     idle( bool standing, std::int32_t tick, const player_state_t& player );
		vector_t idle_view( const vector_t& run ) const noexcept;

		// the engine's question for a command: the run's, or a still one while no whole track tick passes.
		bool command_for( std::int32_t tick, player_command_t& command );
		bool stands_on( std::int32_t track_tick, std::int32_t tick ) const noexcept;
		bool still_command( std::int32_t track_tick, player_command_t& command );

		// -- going back (recovery.cpp) --

		// it goes back to where it was asked to, and what the run did from there on is still to come: its track, its
		// outcomes and objects, and what it reads of our game. for_player: they do it again too.
		void start_again( std::int32_t server_tick, bool for_player = false );
		void move_track( std::int32_t tick, std::int32_t server_tick );
		void reopen_outcomes( std::int32_t tick );
		void reopen_objects( std::int32_t tick );
		void ask_again( std::int32_t tick );
		void ask_ties_again( std::int32_t tick, bool for_player );
		void count_outcome( const partner_outcome_t& outcome, std::int32_t by ) noexcept;

		// it plays this tick of the run a second time.
		bool redoing( std::int32_t tick ) const noexcept {
			return tick <= m_recovery.m_redo_until;
		}

		// -- getting up after a fall (own_fall.cpp) --

		// false when the game refuses to hold it where it fell.
		bool recover( std::int32_t server_tick, const player_state_t& player );
		bool lies_still( std::int32_t server_tick, const player_state_t& player ) noexcept;
		bool waits_for_runner( std::int32_t server_tick );
		bool own_part_gone( );
		bool set_off( std::int32_t server_tick, const vector_t& at );
		void leave_object( );
		void take_up_object( std::int32_t tick, const vector_t& place, const vector_t& view );
		void take_up_after_load( );
		void end_tries( std::int32_t tick ) noexcept;
		bool rest_over( std::int32_t server_tick );
		bool portal_came( );

		// the run's tick it was released at.
		std::int32_t fell_at( ) const noexcept {
			return m_recovery.m_fall.m_tick >= 0 ? m_recovery.m_fall.m_tick : whole_tick( );
		}
		body_reason_t still_missing( );

		std::int32_t try_target( );  // the run's tick a try goes back to
		std::int32_t find_target( std::int32_t goal, std::int32_t wanted );
		std::int32_t find_target( std::int32_t goal, std::int32_t wanted, std::int32_t first );
		std::int32_t floor_before( std::int32_t wanted, std::int32_t first, const body_world_t& world ) const;
		std::int32_t own_pair_made( std::int32_t from, std::int32_t goal );
		std::int32_t kept_pair_made( std::int32_t from );
		bool         own_portal_gone( const demos::gate_t& gate );
		bool         misses_object( std::int32_t tick ) const;

		// -- the player's next try (player_uses.cpp) --

		// what the runner did with its things, each server tick, and whether a use of the demo's (m_uses) can be made now.
		void watch_uses( std::int32_t server_tick );
		void watch_next_use( std::int32_t server_tick );
		void doubt_uses( std::int32_t server_tick );
		bool use_there( std::size_t index );
		bool pair_there( const touch_t& touch );
		bool still_kept( const touch_t& touch ) const noexcept;
		bool on_its_things( );

		// the use they need another try with, and where in its run it goes back to for that; -1 for none.
		bool         can_leave( ) const noexcept;
		std::int32_t gone_use( std::int32_t first, std::int32_t made_by );
		std::int32_t missed_use( std::int32_t use );
		std::int32_t needed_use( std::int32_t server_tick );
		std::int32_t made_by( const touch_t& touch );
		std::int32_t player_target( std::int32_t first );
		std::int32_t ahead_target( );

		// it sets off for them, turns back when they make it after all, and goes on where it was. false when the game
		// refuses a placement. it does so after its run's end too.
		bool     go_for_player( std::int32_t server_tick, const vector_t& at );
		bool     made_it( );
		bool     turn_back( std::int32_t server_tick );
		void     go_on( std::int32_t server_tick );
		bool     stands_for_nobody( );
		bool     catch_up( std::int32_t server_tick, const vector_t& at );
		void     leave_out( std::int32_t tick, std::int32_t server_tick );
		bool     still_theirs( );
		bool     lost( const partner_outcome_t& outcome );
		follow_t after_end( std::int32_t server_tick, const vector_t& at );

		// -- an object of its that is lost, and what the runner had last (lost_object.cpp) --

		void         watch_hands( );
		bool         given_lost( const touch_t& touch ) const;
		bool         runner_had( std::int32_t index ) const noexcept;
		bool         theirs( std::int32_t entity ) const;
		bool         in_no_hands( std::int32_t index ) const;
		std::int32_t free_near( const vector_t& place, float reach ) const;

		void         lose( const partner_held_t& held, std::int32_t tick );
		bool         had_object( const partner_held_t& held ) const noexcept;
		void         forget_gone( );
		void         forget_object( std::int32_t entity );
		bool         awaited( const partner_fall_t& fall ) const noexcept;
		bool         takes_again( const partner_held_t& held ) const noexcept;
		void         know_next( const partner_fall_t& fall ) noexcept;
		bool         awaits_object( std::int32_t tick );
		bool         gone_for_good( const partner_held_t& held ) const;
		bool         lies_there( const partner_held_t& held ) const;
		std::int32_t brought( const partner_held_t& held ) const;
		bool         known_as( std::int32_t index, std::int32_t entity ) const noexcept;
		std::int32_t laid_near( const partner_held_t& held, const vector_t& place ) const;
		std::int32_t next_object( const partner_held_t& held ) const;
		bool         lost_work( std::int32_t server_tick, redo_t& redo );

		// -- its own work that is gone (undone_work.cpp) --

		std::int32_t  undone_carry( const partner_outcome_t& outcome ) const;
		bool          stands_alone( ) const noexcept;
		bool          stood_alone( std::int32_t server_tick ) noexcept;
		stood_for_t   stands_for( );
		bool          may_redo( const partner_outcome_t& outcome, const stood_for_t& what );
		body_reason_t still_undone( );
		bool          ran_out_before( redo_t& redo ) const;
		bool          undone_work( std::int32_t server_tick, redo_t& redo );
		bool          go_for_work( std::int32_t server_tick, const vector_t& at );

		// -- the way there (way_back.cpp) --

		bool begin_way( std::int32_t server_tick, const vector_t& at );

		// a tick of it: false when the game refuses a placement. then each phase's own part.
		bool          come_back( std::int32_t server_tick, const player_state_t& player );
		std::int32_t  target_now( );
		bool          arrive( std::int32_t server_tick );
		bool          look_round( std::int32_t server_tick );
		void          make_room( std::int32_t server_tick );
		void          be_there( std::int32_t server_tick );
		void          end_rest( std::int32_t server_tick );
		bool          change_place( std::int32_t server_tick );
		void          play_on( std::int32_t server_tick );
		bool          stay( );
		void          show( bool shown );
		void          leave_way( );
		void          start_phase( way_phase_t phase, std::int32_t server_tick ) noexcept;
		std::uint32_t way_buttons( ) const noexcept;

		// -- and on foot (way_walk.cpp) --

		void         look_for_way( std::int32_t server_tick );
		void         look_on( std::int32_t server_tick );
		void         walk( std::int32_t server_tick );
		void         walk_back( std::int32_t server_tick );
		void         end_walk( std::int32_t server_tick );
		void         fade_away( std::int32_t server_tick );
		void         give_up_walk( std::int32_t server_tick, const char* why );
		void         turn_on_foot( bool there );
		body_world_t foot_world( );
		bool         dissolves( std::int32_t entity );
		bool         runner_in_front( const vector_t& to ) const;

		// what was done of the run by a savestate.
		void save_done( clock_save_t& save ) const;
		void load_done( const clock_save_t& save );

		// -- what is so already (already_so.cpp) --

		// the run's command without the shots and uses whose outcome is so already; that outcome lands with them.
		demos::usercmd_t   without_done( const demos::usercmd_t& recorded, std::int32_t tick, std::int32_t server_tick );
		std::uint32_t      done_buttons( std::int32_t tick, std::int32_t server_tick );
		void               decide_buttons( std::int32_t tick, std::int32_t server_tick );
		bool               skips( std::uint32_t button, std::int32_t tick, std::int32_t server_tick );
		partner_outcome_t* act_of( std::uint32_t button, std::int32_t tick );

		// an outcome of the second time isn't done for the player: it is so, or can't be forced.
		bool leaves( partner_outcome_t& outcome, std::int32_t server_tick );
		void land_done( partner_outcome_t& outcome, std::int32_t server_tick );

		bool already_so( const partner_outcome_t& outcome );
		bool live_own_portal( std::int32_t portal, server_entity_t& found );
		bool in_its_hands( const partner_outcome_t& outcome ) const;

		// player (0, 1) holds ours of the run's object of an entity, also when that is still looked for anew.
		bool holds_ours( std::int32_t slot, std::int32_t entity ) const;
		void remember_objects( );

		// a whole carry of the run: its object is where that, or a later one it did too, took it.
		bool pickup_done( const partner_outcome_t& outcome ) const;
		bool carry_done( const partner_held_t& held ) const;
		bool rests_after( const partner_held_t& held, const partner_held_t& last ) const;
		void finish_carry( partner_held_t& held );

		// the run's buttons in our game, and whether one is down; false when that can't be read.
		void                 look_up_buttons( );
		const button_rest_t* rest_of( std::int32_t entity ) const noexcept;
		bool                 button_down( std::int32_t entity, bool& down ) const;

		// a button the game pressed for the player (PressIn), until something lets go of it.
		void set_forced( std::int32_t entity, bool forced ) noexcept;

		// -- its shots and uses (shots.cpp) --

		// how long a shot waits for the other player, and a new shot's wait: started, or ended.
		std::int32_t shot_until( std::uint32_t buttons, std::int32_t tick ) const noexcept;
		void         wait_shot( const demos::usercmd_t& recorded, const demos::usercmd_t* before, std::int32_t tick,
		                        player_command_t& command );
		void         decide_shot( const demos::usercmd_t& recorded, const demos::usercmd_t* before, std::int32_t tick,
		                          const player_command_t& command );

		// the run's portals the shots made on its tick are for (due_tick).
		void shot_made( std::uint32_t buttons, std::int32_t tick ) noexcept;

		// a shot that spares a portal it still goes through: its portal goes beside that, where one can stand.
		void         spare_portals( std::int32_t tick, player_command_t& command );
		void         move_beside( partner_outcome_t& outcome, std::int32_t tick );
		std::int32_t first_trip( std::int32_t tick, const vector_t& place );
		bool         can_stand( const partner_outcome_t& outcome, const demos::gate_t& gate, const vector_t& at ) const;
		bool         on_surface( const vector_t& place, const vector_t& angles ) const;
		bool         surface_behind( const vector_t& at, const vector_t& out ) const;

		// what the run's client used at a tick, and the portal it used it through, as ours in the command: the
		// server uses what the client says it found. none of ours: the server looks for itself.
		void         use_ours( const demos::usercmd_t& recorded, std::int32_t tick, player_command_t& command );
		bool         find_used( std::int32_t used, std::int32_t tick, std::int32_t& index );
		std::int32_t used_through( std::int32_t recorded, std::int32_t tick );

		// -- the objects (carried_objects.cpp) --

		// player (0, 1) holds our entity.
		bool holds( std::int32_t slot, std::int32_t index ) const;

		// our object for the run's at a place: its index, class and place.
		bool ours( std::int32_t entity, const vector_t& position, std::int32_t& index, server_entity_t& found ) const;

		// one of our objects that can be carried is near where the run's was at a catch's wait.
		bool coming( const vector_t& place, float reach ) const;

		// ours of what it holds, kept in the player's hands.
		void hold_objects( std::int32_t tick, const path_t& player );
		void hold_object( partner_held_t& held, std::int32_t tick, const path_t& player, bool jumped );
		bool find_held( partner_held_t& held, const vector_t& expected, const vector_t& last_seen, std::int32_t tick );

		// ours of an object the run catches put on the run's flight on its
		// tick (flight_start); passed over by a jump ahead.
		void         fly( std::int32_t tick );
		void         put_on_flight( partner_held_t& held, const demos::demo_moment_t& start, const vector_t& velocity );
		std::int32_t nearest_named( const char* name, const vector_t& place, float& away ) const;

		// what it let go of, on the run's path.
		void place_drops( std::int32_t tick );
		void open_drops( std::int32_t tick );
		void place( partner_drop_t& drop, std::int32_t tick );
		void find_drop( partner_drop_t& drop, const vector_t& place );
		void drop_failed( );

		// -- what falls (falls.cpp) --

		// what falls in our game goes on the way the run's did, ran server ticks further.
		void fall( std::int32_t server_tick, std::int32_t ran );

		// where a fall has ours now, false once the game has it again: at the
		// way's end, in a player's hands or in the runner's way.
		bool falling( const partner_fall_t& fall, path_t& path ) const;

		// our cubes and balls in the map, looked for now and then.
		void look_for_falling( std::int32_t server_tick );

		// one of them, found in our game, falls and isn't on a way of the run's
		// yet: down is how far it fell in a tick.
		bool starts_falling( seen_object_t& seen, std::int32_t server_tick, std::int32_t ran, server_entity_t& found,
		                     float& down );

		// put on the run's way it is on, if there is one.
		void take_way( const seen_object_t& seen, const server_entity_t& found, float down, std::int32_t server_tick,
		               std::int32_t ran );

		// -- the outcomes (outcomes.cpp) --

		// follow's outcomes up to the run's tick: each set up outcome_arm ahead, and done for the player once it
		// is due unless it happened in our game.
		void outcomes( std::int32_t tick, std::int32_t server_tick );
		void arm( partner_outcome_t& outcome );
		void deliver( partner_outcome_t& outcome, std::int32_t server_tick );

		// ours the outcome is to be done to, false when there is nothing more to do: it already is, or can't be.
		bool find_delivery( partner_outcome_t& outcome, std::int32_t server_tick, std::int32_t& index,
		                    server_entity_t& found );

		bool may_take( const partner_outcome_t& outcome, std::int32_t index, const vector_t& at ) const;

		// where ours is picked up: put where the run took it first when it is still on its way.
		vector_t bring_pickup( const partner_outcome_t& outcome, std::int32_t index, const vector_t& at );

		// it happened in our game; it can't even be done for the player; or a jump ahead passed over it.
		void land( partner_outcome_t& outcome, std::int32_t server_tick, const char* how );
		void miss( partner_outcome_t& outcome, const char* why );
		void miss_pickup( partner_outcome_t& outcome );
		void pass_over( partner_outcome_t& outcome, std::int32_t tick );

		// a portal of the run's its own shot didn't land: placed for it. its death takes its portals down.
		void place_portal( partner_outcome_t& outcome, std::int32_t server_tick );
		void report_placed( const partner_outcome_t& outcome, const own_portal_t& ours, std::int32_t linked,
		                    std::int32_t server_tick ) const;
		void close_portals( std::int32_t tick, std::int32_t server_tick );

		// an unnamed button's class in our game and the run's place of it: a
		// map's entity has the same index in every game of it.
		bool our_button( const partner_outcome_t& outcome, server_entity_t& found ) const;

		// an input heard: a press group link's event, or an outcome's entity that did it.
		void hear_links( const char* target, const char* input, const char* parameter, std::int32_t server_tick );
		void hear_outcome( std::int32_t entity, bool down, std::int32_t server_tick );

		void rewind_outcomes( std::int32_t tick, std::int32_t server_tick );
		void reset_outcomes( std::size_t from, std::int32_t tick = -1, std::int32_t server_tick = -1 );

		// -- presses made together (presses.cpp) --

		void press_together( std::int32_t tick, std::int32_t server_tick );
		void press_again( press_pair_t& pair, bool late, std::int32_t tick, std::int32_t server_tick );

		// ours of the mover named name, found once (its rest where first seen); moving: away from its rest.
		void watch( watched_t& watched, const char* name, std::int32_t server_tick );
		void find_watched( watched_t& watched, const char* name );

		// -- the clock (partner_clock.cpp) --

		// the clock's step to the server's tick, in "The partner's clock" order: watch, free, skip loitering,
		// rate, play.
		void advance( std::int32_t server_tick, const player_state_t& player );

		// what the runner does about its links and ties, also while it is on its way back; then where the track was on
		// this tick, and they.
		void watch_runner( std::int32_t server_tick );
		void keep_tick( std::int32_t server_tick );

		// a takeover's end: what both robots did by then is done.
		void settle_the_past( );

		// 1, 2: watch the links near the track, and free those whose check is old enough.
		void watch_links( std::int32_t server_tick );

		// 3: the recording's loitering before the next link, once that is free, skipped only to take back
		// lateness: never past the recording's time (into on time before this tick plays).
		void skip_loitering( );

		// 5: play. a body takes one step after the other, each only if our game
		// lets it now (next_step); in the air it is released where it can't.
		void play_steps( std::int32_t server_tick, std::int32_t ran, const player_state_t& player,
		                 body_world_t& world );

		// whether the step from a position into the run can be taken now (step_from), and a release carried
		// out: why it stands, or none.
		body_reason_t try_step( double into, const step_start_t& start, std::int32_t server_tick, bool grounded,
		                        body_world_t& world );
		body_step_t   step_from( double into, std::int32_t server_tick, body_world_t& world );

		// since when a door is as the run's was: watched from the run's own change on, over the ran ticks to come.
		void watch_doors( std::int32_t ran );

		// off its track: what it stood on went, also while a link holds it
		// there, or never came. stood: it had stopped before this tick.
		void watch_floor( std::int32_t server_tick, std::int32_t ran, bool stood, const body_world_t& world );

		// released in the air it takes the same jump up again, not past the next stop: where that leaves it once
		// its way is free (a bump against the runner), or where it lands as in the run (a bridge a tick late).
		// that cost it some ticks, not the jump.
		void take_up_jump( std::int32_t server_tick, const player_state_t& player, double stop,
		                   const body_world_t& world );

		// the first link the partner may not pass, at or ahead of the track: its block tick into the run and the
		// link (its index; no_link for a test's hold, which is held_at, or a button that ran out). none: false.
		bool next_stop( double& into, std::size_t& link, std::size_t& held ) const noexcept;

		// ran ticks stood at a link, or at a test's hold.
		void        count_wait( std::int32_t server_tick, std::int32_t ran, std::size_t link, std::size_t held );
		const char* link_name( const link_t& link ) const noexcept;

		// the track, before a strike on what the run held, won't play the
		// tick before the strike as our laser thinks (phase_lead).
		bool off_phase( double track );

		// the track's tick, with its fraction, at a server tick: as played, or as it plays on at the rate it has.
		double track_at( std::int32_t server_tick ) const noexcept;

		void       set_aside( const vector_t& off, bool moves );
		aside_at_t aside_at( std::int32_t tick ) const noexcept;
		void       clear_aside( );

		// the log's line about its way beside its path, just looked for.
		void report_way( std::int32_t tick, std::int32_t server_tick, double milliseconds ) const;

		// the body stands for a reason (none: it goes on), from a server tick on.
		void set_stand( body_reason_t reason, std::int32_t server_tick );

		// released: from now on the game moves it, with the view it had.
		void let_go( body_reason_t reason, std::int32_t server_tick );
		void hold_view( );

		// -- our game as the track needs it (live_state.cpp) --

		// our entities the links read, looked up at the level's start and after a savestate load (a mover's rest
		// kept from the level's start); a link that can't be read is never waited for.
		void look_up_once( );
		void look_up( bool keep_rest );

		// the same for the body: the doors and moving parts on the path, their
		// recorded changes and the projectors (m_change_live, m_gate_live).
		void look_up_body( bool keep_rest );

		// why a link can't be read in this game, null when it can; finds its entity.
		const char* why_unreadable( const link_t& link, watched_t& ours, bool keep_rest );

		// ours of the run's entity of a name: at the run's index, else by name.
		void find_ours( watched_t& ours, std::int32_t recorded, const char* name, bool keep_rest );

		// the game tells the runner's touch of what a keep keeps.
		bool readable( const tie_t& tie );

		// a link's live check against our game: its production is there now (a state), or the runner used it (a use).
		bool passes( std::size_t index );

		// a gel link's source ran, or its gel is there already.
		bool gel_there( const link_t& link, const watched_t& sprayer );

		// one of a player's (0, 1) live portals (1, 2), looked up once a level; -1 for none.
		std::int32_t live_portal( std::int32_t slot, std::int32_t portal, std::int32_t server_tick );

		// a player's (0, 1) two live portals.
		live_pair_t live_pair( std::int32_t slot );

		// player slot's two live portals serve an entry and an exit gate, either way round; without an exit (no name),
		// the entry alone.
		bool portals_serve( std::int32_t slot, const demos::gate_t& entry, const demos::gate_t& exit );

		// some player's two live portals serve them.
		bool pair_serves( const demos::gate_t& entry, const demos::gate_t& exit );

		// where the portals up now stand, but its own one of the run's number.
		std::vector< vector_t > other_portals( std::int32_t portal );

		// how far they stand beside the two on the same surfaces, the nearer way round; and the pair's that
		// serves two gates, the nearer player's. false when none does.
		bool portals_shift( std::int32_t slot, const demos::gate_t& entry, const demos::gate_t& exit, vector_t& in,
		                    vector_t& out );
		bool pair_shift( const demos::gate_t& entry, const demos::gate_t& exit, vector_t& in, vector_t& out );

		// one of a pair of live portals is within reach of a place.
		bool portal_near( const vector_t& place, float reach );

		// the ties (partner_relations.h), each server tick: what our runner does about each whose turn it is.
		void watch_ties( std::int32_t server_tick );
		bool runner_still( ) const noexcept;  // they haven't moved since the last follow

		// the runner touches the partner's thing now, as the run's did (Rule 5's table): went through its pair
		// since the last tick (ran server ticks), is on, in or against it, or has taken it.
		// was: they did last tick, so a hop on it doesn't end the touch.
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
		std::int32_t known_object( std::int32_t entity ) const noexcept;

		// the partner lets go of what the runner takes out of its hands in the run (a keep), and they haven't yet.
		bool hands_over( const partner_drop_t& drop ) const noexcept;

		// the other player is there and our game lets the two block each other.
		bool robots_collide( ) const;

		// the light bridges of our game.
		body_entities_t bridges( );

		// a door's part has the recorded change's value; a moving part has moved.
		bool gate_open( const demos::gate_change_t& state, std::int32_t age );

		// the portals a stretch came out of are served, its projector is on.
		bool carrier_serves( const demos::carrier_use_t& use, std::int32_t tick );

		// the engine's sweeps, as the body's rules and its way on foot call them.
		bool sweep( const vector_t& from, const vector_t& to, const vector_t& mins, const vector_t& maxs,
		            const std::int32_t* only, std::size_t count, std::int32_t skip, sweep_t& out );
		bool sweep_past( const vector_t& from, const vector_t& to, const vector_t& mins, const vector_t& maxs,
		                 const std::int32_t* past, std::size_t count, sweep_t& out );

		// our game as the body's rules read it, now.
		body_world_t body_world( );

		// -- the engine's side --

		replay_sources_t m_sources{ };
		const char*      m_name{ "replay" };
		live_game_t      m_game;  // which of its entities are the run's

		// said once per set_sources: what it drops can't be moved, a placement was refused, there is no trace, no fade.
		bool m_move_failed{ };
		bool m_failed{ };
		bool m_no_trace{ };
		bool m_no_fade{ };

		// -- the player and its demo --

		std::int32_t  m_slot{ -1 };
		replay_demo_t m_demo;
		bool          m_source_set{ };
		std::uint8_t  m_damage{ };        // its m_takedamage as the game had it; 0 not changed
		std::int32_t  m_last_command{ };  // the run's server tick of its last command
		bool          m_ended{ };

		// the server's tick that stands for the run's start, the one last followed, and where the player was then.
		std::int32_t m_start_tick{ -1 };
		std::int32_t m_last_tick{ -1 };
		vector_t     m_player_at{ };

		played_run_t m_played;  // its lists and commands, how far they are
		drawn_view_t m_view;

		// placements further than jump_reach; the last one was, not yet seen by hold_objects.
		std::uint32_t m_jumps{ };
		bool          m_jumped{ };

		// the last placement was on its run's place, and how far the game's tick had it from its run's next (report_off).
		bool      m_placed_known{ };
		off_run_t m_off;

		// -- the clock --

		// the track's ticks into the run at server tick m_track_tick (-1: not followed since the start), its rate
		// there and the first link it may not pass (into the run).
		double       m_into{ };
		std::int32_t m_track_tick{ -1 };
		double       m_rate{ 1.0 };
		double       m_stop{ };

		// the track at the last track_history server ticks, for command_for.
		double       m_ring[ track_history ]{ };
		std::int32_t m_ring_ticks[ track_history ]{ };

		// how far beside its path it is, now and by track tick.
		aside_state_t m_aside;
		aside_at_t    m_asides[ track_history ]{ };

		// the links: a state for each of m_demo.m_links, and the one it stands at.
		std::vector< link_state_t > m_states;
		std::int32_t                m_blocked_link{ -1 };
		std::vector< test_hold_t >  m_holds;  // the tests' holds

		// the ties: a state for each of m_demo.m_ties, and the one it stands at (stand_tie).
		std::vector< tie_state_t > m_tie_states;
		std::int32_t               m_stand_tie{ -1 };

		std::int32_t m_waited{ };      // server ticks stood since the level's start
		bool         m_exact{ };       // Exact, this level
		bool         m_exact_next{ };  // from the next level start
		bool         m_adapts{ };      // Adaptive was chosen for this level
		bool         m_in_step{ };     // but it is Exact for now (keep_in_step)

		// -- going back --

		bool                         m_recovers{ };
		recovery_t                   m_recovery;
		way_back_t                   m_way;
		way_counts_t                 m_way_counts;
		way_search_t                 m_search;   // its way on foot
		std::vector< button_rest_t > m_buttons;  // one for each button of the outcomes

		// -- the body (partner_body.h) --

		// why it doesn't take the next step and for how long, and why it is off its track (none on it).
		body_reason_t m_stand{ body_reason_t::none };
		std::int32_t  m_stood{ };
		body_reason_t m_fell{ body_reason_t::none };

		double       m_asked{ -1.0 };  // m_into when its next step was asked for and its command given; -1 it wasn't
		bool         m_floored{ };     // what it stands on has been there since it came onto it
		std::int32_t m_floorless{ };   // server ticks in a row it has stood on nothing

		// -- the other player --

		player_state_t m_watched{ };
		bool           m_gives_way{ true };  // placed clear of them
		bool           m_own_view{ };        // its player is the one at the screen (set_own_view)
		vector_t       m_runner_before{ };   // where they were at the last follow
		bool           m_runner_before_known{ };
		std::int32_t   m_runner_still{ };  // for how many ticks they haven't moved

		// -- what it did of the run's --

		std::uint32_t               m_placed{ };  // the drops put on the run's path
		std::vector< press_pair_t > m_pairs;

		// the outcomes: the run's entities whose relay is set up since the level started, and the server tick and
		// entity (2 x index + down) last heard from it.
		std::vector< std::int32_t > m_relayed;
		std::int32_t                m_heard_tick{ -1 };
		std::int32_t                m_heard_key{ -1 };
		outcome_counts_t            m_counts;

		// -- its portals and shots --

		own_portal_t m_own_portals[ 2 ]{ };  // where our game last placed the player's own, since the level started
		bool         m_swap_portals{ };

		waiting_shot_t m_shot;

		// -- the demo being read, taken on the game thread --

		demo_load_t m_load;
	};
}
