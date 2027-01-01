#pragma once

#include "component.h"
#include "events.h"
#include "game_state.h"
#include "replay.h"
#include "run_start_watch.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// the test mode's p2sr_test_drive: a player driven from a demo by a Replay (replay.h), for the game tests and
// the showcase video. install it, then drive( ) a player: it starts at the next level start of the demo's map
// and stops with stop( ). it exists only under -p2sr_test, never for players.
namespace p2sr::recorded_partner {
	// -- the player against its run --

	// how often a drive prints where its player is against the run, in ticks.
	inline constexpr std::int32_t check_ticks{ 300 };
	// a view further from the run's than this, in degrees, is counted.
	inline constexpr float view_tolerance{ 1.0f };
	// the ticks either side of one where the run's player crouched that a
	// crouch of ours is taken for the same one.
	inline constexpr std::int32_t crouch_ticks{ 3 };
	// a change of the player's height against the run's from one tick to
	// the next further than this, in units, is a teleport, left out of how
	// steady it was.
	inline constexpr float height_step{ 16.0f };
	// how many crouches the run didn't have are printed.
	inline constexpr std::uint32_t crouch_prints{ 8 };
	// the recorded partner may stand in a door for this many ticks in a row.
	inline constexpr std::int32_t door_ticks{ 3 };
	// the frames of a drive kept for its frame log: a minute at 1000 fps.
	inline constexpr std::size_t max_frames{ 60000 };

	// -- a player who misses --

	// a driven player that was let fall lies where it landed this long, in server ticks, before it is on its run again;
	// there, and after a death, it stands this long, as one who waits for the partner does.
	inline constexpr std::int32_t lie_ticks{ 120 };
	inline constexpr std::int32_t stand_ticks{ 300 };

	// one in the partner's way makes room: it stands this far, in units, from where the partner goes in the next
	// make_room_ticks, for as long.
	inline constexpr float        make_room_reach{ 64.0f };
	inline constexpr std::int32_t make_room_ticks{ 60 };

	// the tick of a run a player who came back from a death at a place goes on from: the first one it stood near there,
	// else the one it stood nearest to under that.
	std::int32_t tick_near( const replay_demo_t& demo, const vector_t& place ) noexcept;

	// the last tick up to one at which its run stood out of the way of a partner that goes on from a tick; the run's
	// start when it never did.
	std::int32_t out_of_way( const replay_demo_t& demo, std::int32_t tick, std::int32_t partner ) noexcept;

	// the tick its run respawned at, when that died too where ours died at a tick; -1 when it didn't.
	std::int32_t run_respawn( const replay_demo_t& demo, std::int32_t died_at ) noexcept;

	// -- its drawn motion --

	// how often a drive's drawn motion is compared with the run's: the
	// frames a 60 fps video shows.
	inline constexpr float motion_rate{ 60.0f };
	// a step whose motion is further from the run's than this, in units, is
	// a hitch.
	inline constexpr float hitch_units{ 2.0f };
	// a step of the run's or the drawn eye's this long, in units, crossed a
	// portal: faster than a player moves in one.
	inline constexpr float portal_step{ 100.0f };
	// a frame's view turned less than this, in degrees, stood still; one
	// turning faster than this, in degrees a second, was in a turn.
	inline constexpr float still_turn{ 0.002f };
	inline constexpr float turning_speed{ 30.0f };
	// how far across from where the client draws the player a drawn eye is
	// still its own, in units: another player stands at least its width
	// (32) away.
	inline constexpr float own_view{ 16.0f };

	// one frame of a drive as this client drew it, next to the run where
	// the client drew it.
	struct frame_sample_t {
		float        m_time;     // seconds since the drive started
		std::int32_t m_tick;     // the server's
		std::int32_t m_command;  // the run's tick of the player's newest command
		double       m_drawn;    // the run's tick the frame was drawn at
		vector_t     m_eye;      // drawn
		vector_t     m_view;
		vector_t     m_server;  // the player's origin on the server
		vector_t     m_run;     // the run's origin at m_drawn
		vector_t     m_run_view;
		bool         m_ducked;  // on the server
		bool         m_portal;  // the run crossed a portal there
	};

	// how a drive's drawn eye and view moved against the run's, in steps of 1/motion_rate s (those where the run
	// crossed a portal are left out).
	struct motion_t {
		std::uint32_t m_steps;

		// the difference: its root mean square and the most.
		float m_up;  // up and down, in units
		float m_up_most;
		float m_across;  // in units
		float m_across_most;
		float m_turn;  // in degrees
		float m_turn_most;

		std::uint32_t m_hitches;  // steps more than hitch_units off

		// the times the drawn view stood still in a turn: frames turning less than still_turn between
		// frames turning faster than turning_speed, while the run turned that fast before and after.
		std::uint32_t m_holds;
		float         m_held;  // seconds, all holds together
	};

	motion_t compare_motion( const frame_sample_t* frames, std::size_t count ) noexcept;

	// the run's player was crouched within crouch_ticks of a tick.
	bool crouched_near( const std::vector< demos::runner_state_t >& runner, std::int32_t tick ) noexcept;

	// -- the drives --

	struct test_drive_sources_t {
		Events*          m_events;
		replay_sources_t m_replay;  // its context is the drive's too

		// one player as the server has it (0, 1).
		player_state_t ( *m_player )( void* context, std::int32_t slot );

		// the eye and view this client last drew the player's view from
		// (optional); false when it isn't this client's.
		bool ( *m_drawn )( void* context, std::int32_t slot, vector_t& eye, vector_t& angles );

		// the user data folder, whose logs/ a drive's frames are written to
		// when it ends (optional).
		const char* m_user_data;

		// the ticks our challenge mode timer has counted, -1 when it isn't
		// running.
		std::int32_t ( *m_timer_ticks )( void* context );

		// the run of a level is still to start (EngineBridge::run_start_waits). optional.
		bool ( *m_run_start_waits )( void* context );

		// the recorded partner: the player it drives (-1 none), and its run's
		// clock on a map (false while it plays none there).
		std::int32_t ( *m_partner_slot )( void* context );
		bool ( *m_partner_clock )( void* context, const char* map, std::int32_t& run_start, std::int32_t& timer_seen,
		                           std::int32_t& last_command );

		// the game's root an adapting drive's links come from (adapt( )),
		// asked at each load, as the partner's (optional).
		std::string ( *m_game_root )( );

		// the full run's level is over for the partner, and so for the player of its other half. optional.
		bool ( *m_level_over )( void* context );

		// the partner's run tick at which it waits for the player to get out of its way, -1 when it doesn't. optional.
		std::int32_t ( *m_partner_blocked )( void* context );

		// what the partner plays, and the deadly hits kept from a player (UnhurtRobots::deadly_hits), to watch it by.
		// optional.
		const Replay& ( *m_partner )( void* context );
		std::uint32_t ( *m_deadly_hits )( std::int32_t player );
	};

	// each player (0, 1) has a drive of its own, placed on its run as the recorded partner is. the run starts where
	// its timer did, which our timer's start stands for. a demo without its timer takes the run's time when given,
	// else the recorded partner's clock if both are of one run (share_clock), else it starts at its first packet.
	class TestDrive : public SelfAdding< TestDrive, Component > {
	public:
		TestDrive( );
		~TestDrive( ) override;

		void install( ) override;
		void remove( ) override;
		void first_frame( ) override;

		bool install( const test_drive_sources_t& sources );

		// player slot (0, 1) plays the demo at path from the next level start of its map; run_ticks is the run's time,
		// 0 when not known, other the other robot's demo of the run, empty for none. false, saying why, when slot
		// isn't 0 or 1 or there is no such file.
		bool drive( std::int32_t slot, const std::string& path, std::int32_t run_ticks,
		            const std::string& other = { } );

		// player slot plays a run read elsewhere, taken out of demo, as the other half of a full run's partner: from
		// the next level start of its map, or from level_tick when the level has started (-1: not yet).
		bool play_level( std::int32_t slot, replay_demo_t& demo, std::int32_t level_tick );

		// player slot's run waits ticks server ticks at into ticks into the
		// run: a player slower than the run, for the recorded
		// partner to wait for. set before or after drive( ), for its demo.
		bool hold( std::int32_t slot, std::int32_t into, std::int32_t ticks );

		// player slot's run misses once, at into ticks into it, lies where it landed for lie_ticks and stands at back; then
		// it goes on from there, or from again (-1: not), as one who returns to an earlier button. for its demo, on its
		// run's own clock (not adapt( )); one that may go back (recover( )) gets up by itself, and back is -1.
		bool miss( std::int32_t slot, std::int32_t into, std::int32_t back = -1, std::int32_t again = -1 );

		// the driven players' two portal buttons exchanged: each
		// recorded shot fires the other portal of the pair.
		void swap_portals( bool swap );

		// the driven players have a body, as the partner has (partner_body.h): they take the next step of their run
		// only where our game lets them, and stand or fall otherwise, instead of being placed on their run's own clock
		// (Exact playback, the default). for the drives started after it.
		void adapt( bool adapt );

		// the driven players go back in their run as the partner does (recovery.h): after a fall, for what they lost, and
		// for what the partner still needs of them, as a person would. for the drives started after it, with adapt( ).
		void recover( bool recovers );

		// the driven players stand in the partner's way, as a person may: their bodies stop at it, and they make no room for
		// it. for the drives started after it, with adapt( ).
		void stand_in_way( bool in_way );

		// every drive stops, and the players get their own controls back.
		void stop( );

		// a player's drive (tests).
		const Replay& replay( std::int32_t slot ) const noexcept {
			return m_drives[ slot == 1 ? 1 : 0 ].m_replay;
		}

	private:
		test_drive_sources_t client_sources( ) const;

		// how the player's drawn view (each frame) and crouch (each tick)
		// compared with the run's.
		struct comparison_t {
			// the view.
			std::uint32_t m_views;       // frames whose view was compared
			std::uint32_t m_views_off;   // further than view_tolerance
			float         m_view_most;   // the furthest, in degrees
			double        m_view_total;  // for the mean

			// the crouch.
			std::uint32_t m_crouches;        // ticks the player was crouched
			std::uint32_t m_extra;           // crouched where the run's player wasn't
			std::uint32_t m_missed;          // not crouched where the run's player was
			bool          m_extra_before;    // the tick before was such a crouch
			std::uint32_t m_extra_crouches;  // their starts

			// the height.
			std::uint32_t m_heights;       // ticks whose height against the run was compared
			double        m_height_total;  // its change since the tick before, squared
			float         m_height_most;
			float         m_height_before;
			bool          m_height_known;  // m_height_before is the tick before's

			bool m_reported;  // the summary was printed
		};

		// miss( ): where into the run, and back to where and where then, -1 none; and how it goes.
		struct miss_t {
			std::int32_t m_into{ -1 };
			std::int32_t m_back{ -1 };
			std::int32_t m_again{ -1 };
			std::int32_t m_landed{ -1 };  // the server tick it landed on
			bool         m_falls{ };
			bool         m_stands{ };  // where it went back to, before it goes back to m_again
			bool         m_dead{ };
		};

		struct drive_t {
			Replay       m_replay;
			std::int32_t m_run_ticks{ };
			bool         m_shared{ };  // the partner's clock is taken

			// play_level( ): no timer tells when its run starts.
			bool          m_full_run{ };
			RunStartWatch m_start;

			// hold( ): where into the run, -1 none.
			std::int32_t m_hold_into{ -1 };
			std::int32_t m_hold_ticks{ };
			miss_t       m_miss;

			// it made room for the partner: not again before this server tick.
			std::int32_t m_room_until{ -1 };

			// the player on the server, now and the tick before.
			std::int32_t m_server_tick{ -1 };  // the server tick of m_server_now
			vector_t     m_server_now{ };
			vector_t     m_server_before{ };

			// how it compared.
			std::int32_t m_checked{ -1 };        // the last check_ticks step printed
			std::int32_t m_last_compared{ -1 };  // the server tick last compared
			comparison_t m_compared{ };

			// its frames.
			float                         m_time{ };        // seconds since it started
			double                        m_drawn{ -1.0 };  // the run's tick the view was last set for
			std::vector< frame_sample_t > m_frames;
		};

		// the recorded partner at the server tick last looked at.
		struct partner_watch_t {
			std::int32_t  m_tick{ -1 };
			std::int32_t  m_crouched{ };          // ticks in a row crouched in the air where its run stood
			std::int32_t  m_in_door{ };           // ticks in a row in a door
			std::int64_t  m_held[ 2 ]{ -1, -1 };  // what each player holds, by our index; -1 nothing
			std::uint32_t m_hits{ };              // the deadly hits kept from it so far
			bool          m_hit{ };               // one of them came since the look before
		};

		// the events.
		void on_map_loaded( const map_loaded_event_t& event );
		void on_level_start( const level_start_event_t& event );
		void on_timer_start( const cm_timer_start_event_t& event );
		void on_frame( const frame_event_t& event );
		void on_portal( const portal_placed_event_t& event );
		void on_input( const entity_input_event_t& event );

		// a drive.
		void take( drive_t& drive );
		void tell_run( drive_t& drive );
		void apply_hold( drive_t& drive );
		void begin( drive_t& drive, const level_start_event_t& event );
		bool follows_level( drive_t& drive, std::int32_t server_tick );
		void share_clock( drive_t& drive, const char* map );
		bool lives( drive_t& drive, const player_state_t& player );
		void fall( drive_t& drive, std::int32_t server_tick, const player_state_t& player );
		void stand_again( drive_t& drive, std::int32_t tick );
		void make_room( drive_t& drive, std::int32_t server_tick );
		void use_sources( );
		void play( drive_t& drive, const game_state_t& state, float frame_time );

		// how it is measured (drive_report.cpp).
		void check( drive_t& drive, std::int32_t server_tick, const player_state_t& player );
		void compare( drive_t& drive, std::int32_t server_tick, const player_state_t& player );
		void sample( drive_t& drive, std::int32_t server_tick, const player_state_t& player );
		void print_comparison( drive_t& drive );
		void write_frames( drive_t& drive );
		void watch_partner( const game_state_t& state );

		test_drive_sources_t m_sources{ };
		bool                 m_installed{ };
		bool                 m_adapt{ };
		bool                 m_in_way{ };
		drive_t              m_drives[ 2 ];
		partner_watch_t      m_watch;
	};
}
