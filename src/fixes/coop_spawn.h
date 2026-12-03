#pragma once

#include "abi.h"
#include "console_commands.h"
#include "game_state.h"
#include "hook.h"
#include "interfaces/server.h"
#include "portal2_context.h"

#include <atomic>
#include <cstddef>
#include <cstdint>

namespace p2sr {

	// the coop spawn fix (#624, docs/re/coop_spawn.md), after SourceAutoRecord's
	// PR #393. when this game hosts online coop and the partner's client
	// follows the host's schedule, the partner (orange) respawns and drops
	// on the same ticks every attempt:
	// 1. orange's respawn think, which the game runs inside orange's own
	//    commands on orange's clock (0 to 8 ticks ahead of the server), is
	//    held and run by the host on the server's tick plus spawn_lead_ticks.
	// 2. from just before the respawn, the host holds orange's commands and
	//    runs exactly one per server tick, earliest first, so the 71-tick
	//    drop takes 71 server ticks. orange's client gets the schedule about
	//    0.1 s ahead and corrects its prediction against the commands that
	//    really ran.
	// 3. above spawn_hold_latency of ping, orange's full update after its
	//    demo starts can land in the drop, so the host holds the game still
	//    until it is acknowledged. the hold shows no pause image, board or
	//    menu on either side.
	// a partner whose client doesn't follow schedules (stock, SAR, an older
	// client, or one where the fix isn't installed) gets the stock game: the
	// host changes nothing.

	// the ticks before the server's own clock orange's respawn runs on:
	// 2.267 is the fastest time that can still read 2.467 on an mtrigger.
	inline constexpr std::int32_t spawn_lead_ticks{ 6 };
	// how long from the respawn orange's commands are paced; the drop is 71.
	inline constexpr std::int32_t spawn_pace_ticks{ 90 };
	// the least time ahead of the respawn a schedule goes out, so it reaches
	// orange's client before the paced commands' snapshots do.
	inline constexpr std::int32_t spawn_announce_ticks{ 3 };
	// orange's average latency above which the host holds the game for its
	// full update, and the longest a hold lasts.
	inline constexpr float spawn_hold_latency{ 0.2f };
	inline constexpr float spawn_hold_seconds{ 10.0f };
	// the host's frames between telling orange's client a hold is coming
	// and holding.
	inline constexpr std::int32_t spawn_hold_notice_frames{ 4 };
	// the host's frames between reads of whether orange's client follows.
	inline constexpr std::int32_t spawn_read_frames{ 60 };

	// m_lifeState values (the public SDK's shareddefs.h).
	inline constexpr std::uint8_t life_alive{ 0 };
	inline constexpr std::uint8_t life_respawnable{ 3 };

	// orange's commands from m_first_command on run one per server tick,
	// the first on server tick m_start_tick.
	struct spawn_schedule_t {
		std::int32_t m_first_command;
		std::int32_t m_start_tick;
	};

	// the host's lines to orange's client, after the coop link's
	// spawn_line_kind (features/coop/coop_link.h):
	//   schedule <first command> <start tick>
	//   stop
	//   hold <1 or 0>
	// a line as the host sends it; false when it doesn't fit.
	bool format_spawn_schedule( const spawn_schedule_t& schedule, char* buffer, std::size_t size ) noexcept;

	// ---- the host: pure, for the tests ------------------------------------------

	// what the host's server does with orange's waiting commands in one
	// PhysicsSimulate: hold them all, run them as the game would, or run
	// only the oldest (the game then keeps simTicksThisFrame - 1 of them).
	struct spawn_simulate_t {
		bool         m_hold;
		std::int32_t m_sim_ticks;  // 0: as the game would
	};

	// how many of waiting the schedule lets run now: due is how many paced
	// commands should have run by this tick and haven't.
	spawn_simulate_t paced_simulate( std::int32_t due, std::int32_t waiting ) noexcept;

	// the host's side of the fix for one partner, without the game: the
	// hooks feed it the partner's fields and run what it answers.
	class SpawnPacer {
	public:
		// a new partner, a new level or the fix off: nothing is held. a
		// schedule orange's client follows gets a stop (take_stop).
		void reset( ) noexcept;

		// one simulated server tick, before the partner's commands run.
		// next_think is the partner's m_nNextThinkTick: while it is dead,
		// its think is taken out (-1) and held here. true: the held think is
		// due now; run it with the clock at think_tick( ), then call
		// thought( ).
		bool tick( std::int32_t tick, std::uint8_t life_state, std::int32_t& next_think ) noexcept;

		std::int32_t think_tick( ) const noexcept {
			return m_think_tick;
		}

		// the held think ran: alive, the drop starts on think_tick( ); else
		// a think it set again is held.
		void thought( std::uint8_t life_state, std::int32_t& next_think ) noexcept;

		// after tick( ) and thought( ): true when orange's client should get
		// schedule( ) now. it starts holding commands once sent( ) says the
		// line went out.
		bool announce( std::int32_t tick, std::uint8_t life_state ) noexcept;
		void sent( bool sent ) noexcept;

		const spawn_schedule_t& schedule( ) const noexcept {
			return m_schedule;
		}

		// the partner's PhysicsSimulate with waiting commands. simulating:
		// the server ticks (not paused); a paced drop stops otherwise.
		spawn_simulate_t simulate( std::int32_t tick, std::int32_t waiting, bool simulating ) noexcept;

		// one of the partner's commands is about to run. false: drop it. a
		// drop's command runs on the drop's clock: tick_base set and
		// game_paused cleared.
		bool command( bool simulating, std::int32_t& tick_base, bool& game_paused ) const noexcept;

		// it ran on server tick tick, with this command number; grounded and
		// its tick base after it. true: the drop landed (drop_ticks( )).
		bool ran( std::int32_t tick, std::int32_t command_number, bool grounded, std::int32_t tick_base ) noexcept;

		// a stop orange's client must get; taken once.
		bool take_stop( ) noexcept;

		// the think held from the partner; 0 without one. a partner the fix
		// lets go of gets it back.
		std::int32_t held_think( ) const noexcept {
			return m_held_think;
		}

		// commands are being held or paced now.
		bool pacing( ) const noexcept {
			return m_phase != phase_t::none;
		}

		// the server ticks from the last respawn to its landing (71 for the
		// tube drop); 0 before one landed.
		std::int32_t drop_ticks( ) const noexcept {
			return m_drop_ticks;
		}

	private:
		enum class phase_t : std::uint8_t {
			none,
			hold,  // the schedule went out; every command waits
			run,   // one per tick from the start tick
		};

		void stop( ) noexcept;

		std::int32_t     m_held_think{ };      // the tick the held think is due on; 0 without one
		std::int32_t     m_think_tick{ };      // the clock the due think runs on
		std::int32_t     m_respawn_tick{ };    // the server tick the last respawn ran on
		std::int32_t     m_drop_tick_base{ };  // the drop's next command's tick base; 0 outside a drop
		std::int32_t     m_drop_ticks{ };
		std::int32_t     m_last_command{ };  // the newest command of the partner's that ran
		phase_t          m_phase{ phase_t::none };
		spawn_schedule_t m_schedule{ };
		std::int32_t     m_paced{ };  // paced commands run so far
		bool             m_stop{ };   // a stop to send
	};

	// ---- the full update hold (fix 3): pure, for the tests ----------------------

	enum class spawn_hold_step_t : std::uint8_t {
		none,
		notice,   // tell orange's client a hold comes
		hold,     // pause the game
		resume,   // unpause, and tell orange's client it's over
		release,  // someone else paused or unpaused: tell orange's client it's over
	};

	// one host frame of the hold. waiting: orange's client hasn't
	// acknowledged a full update; latency its average in seconds; paused:
	// the server is paused; holding: this fix paused it; noticed: frames
	// since the notice went out, -1 for none; seconds: how long this hold
	// lasts so far.
	spawn_hold_step_t spawn_hold_step( bool waiting, float latency, bool paused, bool holding, std::int32_t noticed, float seconds ) noexcept;

	// ---- orange's client: pure, for the tests -----------------------------------

	// the newest of orange's commands the host has run by a snapshot of
	// server tick server_tick under schedule: none of the paced ones before
	// its start tick, then one a tick.
	std::int32_t scheduled_command( const spawn_schedule_t& schedule, std::int32_t server_tick ) noexcept;

	// the schedule is over by a snapshot of server_tick.
	bool schedule_over( const spawn_schedule_t& schedule, std::int32_t server_tick ) noexcept;

	// the client's acknowledged command (command_ack) lowered to the one
	// the host really ran, never below last_ack (the previous snapshot's).
	// false: nothing changes.
	bool correct_acknowledged( const spawn_schedule_t& schedule, std::int32_t server_tick, std::int32_t last_ack, std::int32_t& ack ) noexcept;

	// ---- the hooks ---------------------------------------------------------------

	// how the fix talks to orange's client: the coop link's spawn lines and
	// setting (features/coop/coop_link.h). each may fail, which keeps the
	// game stock.
	struct coop_spawn_link_t {
		bool ( *m_send )( void* context, const char* message );  // host: one spawn line to orange's client
		bool ( *m_post )( void* context, const char* value );    // this client's spawn setting
		const char* ( *m_partner )( void* context );             // host: orange's spawn setting; "" when unknown
		void* m_context;
	};

	class CoopSpawn {
	public:
		CoopSpawn( ) = default;
		~CoopSpawn( );
		CoopSpawn( const CoopSpawn& )            = delete;
		CoopSpawn& operator=( const CoopSpawn& ) = delete;

		// hooks the server's player class (PhysicsSimulate, PlayerRunCommand)
		// and the client's prediction (PreEntityPacketReceived); false,
		// changing nothing, when a signature or slot isn't on this OS.
		bool install( const portal2_modules_t& modules, const Portal2Interfaces& interfaces, ConsoleCommandRegistry& commands );
		void remove( );

		bool installed( ) const noexcept {
			return m_simulate.installed( );
		}

		void set_enabled( bool enabled ) noexcept {
			m_enabled.store( enabled, std::memory_order_relaxed );
		}

		void set_link( const coop_spawn_link_t& link ) noexcept {
			m_link = link;
		}

		// once a frame, from the fixes: the session, the setting, the hold;
		// frame_time is the seconds since the last.
		void frame( const game_state_t& state, float frame_time );

		// the level ends: nothing carries over.
		void level_end( );

		// orange's client: one host line, the words after the link's kind.
		// false when it isn't one.
		bool receive( std::int32_t count, const char* const* arguments );

		static bool line_listener( void* context, std::int32_t count, const char* const* arguments ) {
			return static_cast< CoopSpawn* >( context )->receive( count, arguments );
		}

		// what it did so far, for p2sr_feature.
		void describe( char* out, std::size_t size ) const;

		// development: treat a split-screen partner as remote and following,
		// so a hidden split-screen run shows fixes 1 and 2
		// (p2sr_coop_spawn_test).
		void set_test( bool test ) noexcept {
			m_test = test;
		}

		bool test( ) const noexcept {
			return m_test;
		}

	private:
		using simulate_fn_t = void( P2SR_THISCALL* )( void* player );
		using command_fn_t  = void( P2SR_THISCALL* )( void* player, void* command, void* move_helper );
		using packet_fn_t   = void( P2SR_THISCALL* )( void* prediction, int acknowledged, int world_update, int ticks_elapsed );

		static void P2SR_THISCALL_HOOK PhysicsSimulate( void* player P2SR_EDX );
		static void P2SR_THISCALL_HOOK PlayerRunCommand( void* player P2SR_EDX, void* command, void* move_helper );
		static void P2SR_THISCALL_HOOK PreEntityPacketReceived( void* prediction P2SR_EDX, int acknowledged, int world_update, int ticks_elapsed );

		static CoopSpawn*                   m_instance;
		static std::atomic< simulate_fn_t > m_original_simulate;
		static std::atomic< command_fn_t >  m_original_command;
		static std::atomic< packet_fn_t >   m_original_packet;

		// the partner's player while the fix acts on it; null otherwise.
		void* partner( ) const noexcept;

		// the server is paused (IVEngineServer::IsPaused).
		bool server_paused( ) const noexcept;

		// the host's side of one PhysicsSimulate of the partner.
		spawn_simulate_t simulate( void* player );
		void             respawn( void* player, std::int32_t tick );

		// the waiting commands PhysicsSimulate would collect.
		std::int32_t waiting_commands( const void* player ) const noexcept;

		// orange's client: one snapshot's acknowledged commands.
		void correct( int& acknowledged );

		// the fix lets go of the partner: its held think goes back, a
		// followed schedule stops.
		void let_go( );

		bool send( const char* message ) noexcept;
		void set_paused_image( bool hidden );
		void hold_frame( float frame_time );
		void end_hold( bool unpause );

		VmtHook          m_simulate;
		VmtHook          m_command;
		VmtHook          m_packet;
		std::atomic_bool m_enabled{ };
		bool             m_test{ };

		// the game, from install.
		sdk::server_globals_t* m_globals{ };
		void*                  m_engine_server{ };
		sdk::IVEngineClient*   m_engine_client{ };
		con_var_t*             m_paused_image{ };  // cl_showpausedimage
		void* ( *m_client_state )( ){ };           // the engine's GetBaseLocalClient
		std::size_t    m_base_entity_slot{ };
		std::size_t    m_think_slot{ };
		std::size_t    m_net_info_slot{ };
		std::size_t    m_is_paused_slot{ };
		std::size_t    m_pause_slot{ };
		std::size_t    m_latency_slot{ };
		std::size_t    m_handler_slot{ };
		std::ptrdiff_t m_force_wait{ };
		std::ptrdiff_t m_life_state{ };
		std::ptrdiff_t m_flags{ };
		std::ptrdiff_t m_next_think{ };
		std::ptrdiff_t m_tick_base{ };
		std::ptrdiff_t m_game_paused{ };
		std::ptrdiff_t m_contexts{ };
		std::ptrdiff_t m_context_size{ };
		std::ptrdiff_t m_context_commands{ };
		std::ptrdiff_t m_context_count{ };
		std::ptrdiff_t m_context_dropped{ };
		std::ptrdiff_t m_command_ack{ };
		std::ptrdiff_t m_last_command_ack{ };
		std::ptrdiff_t m_server_tick{ };

		coop_spawn_link_t m_link{ };

		// the host: whether the partner follows, read now and then; the
		// pacer; and the hold.
		coop_role_t  m_role{ coop_role_t::none };
		bool         m_follows{ };
		std::int32_t m_read_frames{ };
		std::int32_t m_last_tick{ -1 };  // the server tick the pacer last ticked on
		SpawnPacer   m_pacer;
		bool         m_holding{ };
		bool         m_hold_done{ };  // a hold ran or the partner was alive this level: no more
		std::int32_t m_noticed{ -1 };
		float        m_hold_seconds{ };  // how long the hold lasts so far
		bool         m_image_hidden{ };
		char         m_image_value[ 16 ]{ };

		// orange's client: the schedule it follows.
		bool             m_following{ };
		spawn_schedule_t m_schedule{ };

		// what happened, for describe( ) and the game tests.
		std::uint32_t m_respawns{ };
		std::uint32_t m_schedules{ };
		std::uint32_t m_holds{ };
		std::uint32_t m_corrections{ };
	};

}
