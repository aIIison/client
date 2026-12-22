#pragma once

#include "events.h"
#include "game_state.h"
#include "replay.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// the test mode's p2sr_test_drive (#915): a player driven from a demo by a
// Replay (replay.h), placed on its run as the recorded partner is, for the
// showcase video and the game tests. In Solo Co-op blue can replay one
// runner's demo of a board run while the recorded partner plays
// the other's, so it looks like the run; in single player the player runs a
// demo while the ghost races another. Each player (0, 1) has a drive of its
// own; it starts at the next level start of the demo's map and stops with
// p2sr_test_drive off. The run starts where its timer did, which our timer's
// start stands for (#916). A demo without its timer takes the run's time when
// given; else a demo of the run the recorded partner plays on the map (their
// last commands close together) shares the partner's clock, as both demos of
// a coop run have the same server ticks; else the run starts at the demo's
// first packet. For the game tests it checks the player against the run: its
// place every check_ticks, and each frame its view and its crouch. It exists
// only under -p2sr_test, never for players.
namespace p2sr::recorded_partner {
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
	// the frames of a drive kept for its frame log: a minute at 1000 fps.
	inline constexpr std::size_t max_frames{ 60000 };

	// how often a drive's drawn motion is compared with the run's: the
	// frames a 60 fps video shows (#919).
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
	// the client drew it (#919).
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

	// how a drive's drawn eye and view moved against the run's, in steps of
	// 1/motion_rate s: the root mean square and the most of the difference
	// up and down and across (units), and turning (degrees); steps where the
	// run crossed a portal are left out. and frame to frame, the times the
	// drawn view stood still in a turn (#922): frames turning less than
	// still_turn between frames turning faster than turning_speed, while
	// the run turned that fast before and after.
	struct motion_t {
		std::uint32_t m_steps;
		float         m_up;
		float         m_up_most;
		float         m_across;
		float         m_across_most;
		float         m_turn;
		float         m_turn_most;
		std::uint32_t m_hitches;  // steps more than hitch_units off
		std::uint32_t m_holds;
		float         m_held;  // seconds, all holds together
	};
	motion_t compare_motion( const frame_sample_t* frames, std::size_t count ) noexcept;

	// the run's player was crouched within crouch_ticks of a tick.
	bool crouched_near( const std::vector< demos::runner_state_t >& runner, std::int32_t tick ) noexcept;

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
		bool ( *m_partner_clock )( void* context, const char* map, std::int32_t& run_start, std::int32_t& timer_seen, std::int32_t& last_command );
		// the game's root an adapting drive's links come from (adapt( ), #1499),
		// asked at each load, as the partner's (optional).
		std::string ( *m_game_root )( );
	};

	class TestDrive {
	public:
		TestDrive( ) = default;
		~TestDrive( );
		TestDrive( const TestDrive& )            = delete;
		TestDrive& operator=( const TestDrive& ) = delete;

		bool install( const test_drive_sources_t& sources );
		void remove( );

		// player slot (0, 1) plays the demo at path from the next level
		// start of its map; run_ticks is the run's time, 0 when not known, other
		// the other robot's demo of the run, empty for none.
		// false, saying why, when slot isn't 0 or 1 or there is no such file.
		bool drive( std::int32_t slot, const std::string& path, std::int32_t run_ticks, const std::string& other = { } );

		// player slot's run waits ticks server ticks at into ticks into the
		// run (#963): a player slower than the run, for the recorded
		// partner to wait for. set before or after drive( ), for its demo.
		bool hold( std::int32_t slot, std::int32_t into, std::int32_t ticks );

		// the driven players' two portal buttons exchanged (#1497): each
		// recorded shot fires the other portal of the pair.
		void swap_portals( bool swap );

		// the driven players have a body, as the partner has (partner_body.h,
		// #1565): they take the next step of their run only where our game lets
		// them, and stand or fall otherwise, instead of being placed on their
		// run's own clock (Exact playback, the default). for the drives started
		// after it.
		void adapt( bool adapt );

		// every drive stops, and the players get their own controls back.
		void stop( );

		// a player's drive (tests).
		const Replay& replay( std::int32_t slot ) const noexcept {
			return m_drives[ slot == 1 ? 1 : 0 ].m_replay;
		}

	private:
		// how the player's drawn view (each frame) and crouch (each tick)
		// compared with the run's.
		struct comparison_t {
			std::uint32_t m_views;           // frames whose view was compared
			std::uint32_t m_views_off;       // further than view_tolerance
			float         m_view_most;       // the furthest, in degrees
			double        m_view_total;      // for the mean
			std::uint32_t m_crouches;        // frames the player was crouched
			std::uint32_t m_extra;           // crouched where the run's player wasn't
			std::uint32_t m_missed;          // not crouched where the run's player was
			bool          m_extra_before;    // the frame before was such a crouch
			std::uint32_t m_extra_crouches;  // their starts
			std::uint32_t m_heights;         // ticks whose height against the run was compared
			double        m_height_total;    // its change since the tick before, squared
			float         m_height_most;
			float         m_height_before;
			bool          m_height_known;  // m_height_before is the tick before's
			bool          m_reported;      // the summary was printed
		};

		struct drive_t {
			Replay                        m_replay;
			std::vector< frame_sample_t > m_frames;
			float                         m_time{ };
			double                        m_drawn{ -1.0 };      // the run's tick the view was last set for
			std::int32_t                  m_server_tick{ -1 };  // the server tick of m_server_now
			vector_t                      m_server_now{ };      // the player on the server, and the tick before
			vector_t                      m_server_before{ };
			std::int32_t                  m_run_ticks{ };
			bool                          m_shared{ };      // the partner's clock is taken
			std::int32_t                  m_checked{ -1 };  // the last check_ticks step printed
			comparison_t                  m_compared{ };
			std::int32_t                  m_last_compared{ -1 };  // the server tick last compared
			std::int32_t                  m_hold_into{ -1 };      // hold( ): where into the run, -1 none
			std::int32_t                  m_hold_ticks{ };
		};

		void apply_hold( drive_t& drive );

		static void on_level_start( void* context, const level_start_event_t& event );
		static void on_timer_start( void* context, const cm_timer_start_event_t& event );
		static void on_frame( void* context, const frame_event_t& event );
		static void on_portal( void* context, const portal_placed_event_t& event );
		static void on_input( void* context, const entity_input_event_t& event );

		void take( drive_t& drive );
		void begin( drive_t& drive, const level_start_event_t& event );
		void share_clock( drive_t& drive, const char* map );
		void check( drive_t& drive, std::int32_t server_tick, const player_state_t& player );
		void compare( drive_t& drive, std::int32_t server_tick, const player_state_t& player );
		void sample( drive_t& drive, std::int32_t server_tick, const player_state_t& player );
		void report( drive_t& drive );

		test_drive_sources_t m_sources{ };
		bool                 m_installed{ };
		bool                 m_adapt{ };
		drive_t              m_drives[ 2 ];
	};
}
