#pragma once

#include "events.h"
#include "game_state.h"
#include "replay.h"

#include <cstdint>
#include <string>

// the test mode's p2sr_test_drive (#915): a player driven from a demo's
// recorded inputs by a Replay (replay.h), as the recorded partner drives its
// robot, for the showcase video and the game tests. In Solo Co-op blue can
// replay one runner's demo of a board run while the recorded partner plays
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
	// how far apart the last commands of two demos of one coop run are at
	// most, in ticks: a second.
	inline constexpr std::int32_t same_run_ticks{ 60 };
	// how often a drive prints where its player is against the run, in ticks.
	inline constexpr std::int32_t check_ticks{ 300 };
	// a view further from the run's than this, in degrees, is counted.
	inline constexpr float view_tolerance{ 1.0f };
	// the ticks either side of one where the run's player crouched that a
	// crouch of ours is taken for the same one.
	inline constexpr std::int32_t crouch_ticks{ 3 };
	// how many crouches the run didn't have are printed.
	inline constexpr std::uint32_t crouch_prints{ 8 };

	// the run's player was crouched within crouch_ticks of a tick.
	bool crouched_near( const std::vector< demos::runner_state_t >& runner, std::int32_t tick ) noexcept;

	// two demos' last commands (on their server clocks) are of one run.
	bool same_run( std::int32_t last_command, std::int32_t other_last_command ) noexcept;

	struct test_drive_sources_t {
		Events*          m_events;
		replay_sources_t m_replay;  // its context is the drive's too
		// one player as the server has it (0, 1).
		player_state_t ( *m_player )( void* context, std::int32_t slot );
		// a player's view on this client; false when it isn't this client's.
		bool ( *m_view )( void* context, std::int32_t slot, vector_t& angles );
		// the ticks our challenge mode timer has counted, -1 when it isn't
		// running.
		std::int32_t ( *m_timer_ticks )( void* context );
		// the recorded partner: the player it drives (-1 none), and its run's
		// clock on a map (false while it plays none there).
		std::int32_t ( *m_partner_slot )( void* context );
		bool ( *m_partner_clock )( void* context, const char* map, std::int32_t& run_start, std::int32_t& last_command );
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
		// start of its map; run_ticks is the run's time, 0 when not known.
		// false, saying why, when slot isn't 0 or 1 or there is no such file.
		bool drive( std::int32_t slot, const std::string& path, std::int32_t run_ticks );

		// every drive stops, and the players get their own controls back.
		void stop( );

		// a player's drive (tests).
		const Replay& replay( std::int32_t slot ) const noexcept {
			return m_drives[ slot == 1 ? 1 : 0 ].m_replay;
		}

	private:
		// how the player's view and crouch compared with the run's, each
		// frame of a drive.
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
			bool          m_reported;        // the summary was printed
		};

		struct drive_t {
			Replay       m_replay;
			std::int32_t m_run_ticks{ };
			bool         m_shared{ };      // the partner's clock is taken
			std::int32_t m_checked{ -1 };  // the last check_ticks step printed
			comparison_t m_compared{ };
			std::int32_t m_last_compared{ -1 };  // the server tick last compared
		};

		static void on_level_start( void* context, const level_start_event_t& event );
		static void on_timer_start( void* context, const cm_timer_start_event_t& event );
		static void on_frame( void* context, const frame_event_t& event );
		static void on_portal( void* context, const portal_placed_event_t& event );

		void        take( drive_t& drive );
		void        begin( drive_t& drive, const level_start_event_t& event );
		void        share_clock( drive_t& drive, const char* map );
		void        check( drive_t& drive, std::int32_t server_tick, const player_state_t& player );
		void        compare( drive_t& drive, std::int32_t server_tick, const player_state_t& player );
		static void report( drive_t& drive );

		test_drive_sources_t m_sources{ };
		bool                 m_installed{ };
		drive_t              m_drives[ 2 ];
	};
}
