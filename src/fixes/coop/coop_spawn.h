#pragma once

#include "client/prediction.h"
#include "console_commands.h"
#include "engine/engine_client.h"
#include "engine/engine_server.h"
#include "events.h"
#include "feature.h"
#include "game_state.h"
#include "portal2_context.h"
#include "server/entities.h"
#include "server/global_vars.h"
#include "server/user_command.h"
#include "typed_hook.h"

#include <cstddef>
#include <cstdint>
#include <string>

namespace p2sr {

	// the coop spawn fix (docs/re/coop_spawn.md): the host paces orange's respawn and drop by the server's ticks, so
	// they take the same ticks every time, and with a high ping first holds the game until orange has its full update.
	// a partner whose client doesn't follow (the stock game, SAR, an older client) changes nothing.

	// how far ahead of the server's clock orange's respawn runs. 2.267 is the fastest time that can still
	// read 2.467 on an mtrigger.
	inline constexpr std::int32_t spawn_lead_ticks{ 6 };

	// for how long after the respawn orange's commands are paced. the drop itself takes 71.
	inline constexpr std::int32_t spawn_pace_ticks{ 90 };

	// how long before the respawn a schedule goes out at the latest, so it reaches orange before the
	// snapshots of the paced commands do.
	inline constexpr std::int32_t spawn_announce_ticks{ 3 };

	// orange's average latency above which the host holds the game for the full update, and the longest a
	// hold lasts.
	inline constexpr float spawn_hold_latency{ 0.2f };
	inline constexpr float spawn_hold_seconds{ 10.0f };

	// the seconds between telling orange that a hold comes, and holding: orange hides its pause image in that time.
	inline constexpr float spawn_hold_notice_seconds{ 0.1f };

	// the host's frames between two looks at whether orange follows.
	inline constexpr std::int32_t spawn_read_frames{ 60 };

	// orange's commands from m_first_command on run one per server tick, the first on server tick
	// m_start_tick.
	struct spawn_schedule_t {
		std::int32_t m_first_command;
		std::int32_t m_start_tick;
	};

	// clang-format off
	// the host's lines to orange, after the coop link's spawn_line_kind (features/coop/coop_link.h):
	//   schedule <first command> <start tick>
	//   stop
	//   hold <1 or 0>
	// clang-format on

	// the schedule's line. false when it doesn't fit.
	bool format_spawn_schedule( const spawn_schedule_t& schedule, char* buffer, std::size_t size ) noexcept;

	// -- the host, without the game --

	// what the host's server does with orange's waiting commands in one PhysicsSimulate: hold them all, run
	// them as the game would, or run only the oldest (the game keeps the newest simTicksThisFrame - 1 for
	// later).
	struct spawn_simulate_t {
		bool         m_hold;
		std::int32_t m_sim_ticks;  // 0: as the game would
	};

	// what to do with the waiting commands. due: how many paced ones should have run by this tick and
	// haven't.
	spawn_simulate_t paced_simulate( std::int32_t due, std::int32_t waiting ) noexcept;

	// the host's side of the fix, for one partner. the hooks feed it the partner's fields and do what it
	// answers.
	class SpawnPacer {
	public:
		// a new partner, a new level or the fix off: holds nothing any more. a partner that follows a
		// schedule has to get a stop (take_stop).
		void reset( ) noexcept;

		// one server tick, before the partner's commands run. a dead partner's m_nNextThinkTick
		// (next_think) is taken out, by setting -1, and kept here. true when that think is due now: run it
		// with the clock at think_tick( ), then call thought( ).
		bool tick( std::int32_t tick, std::uint8_t life_state, std::int32_t& next_think ) noexcept;

		std::int32_t think_tick( ) const noexcept {
			return m_think_tick;
		}

		// the think ran. a partner that is alive now starts the drop on think_tick( ). else a think it set
		// again is taken too.
		void thought( std::uint8_t life_state, std::int32_t& next_think ) noexcept;

		// after tick( ) and thought( ): whether orange should get schedule( ) now. the commands are held
		// once sent( ) says the line went out.
		bool announce( std::int32_t tick, std::uint8_t life_state ) noexcept;
		void sent( bool sent ) noexcept;

		const spawn_schedule_t& schedule( ) const noexcept {
			return m_schedule;
		}

		// the partner's PhysicsSimulate, with this many commands waiting. simulating: the server isn't
		// paused. a pause ends the pacing.
		spawn_simulate_t simulate( std::int32_t tick, std::int32_t waiting, bool simulating ) noexcept;

		// one of the partner's commands is about to run. false drops it. in the drop it runs on the drop's
		// clock (tick_base), and never as if the game were paused.
		bool command( bool simulating, std::int32_t& tick_base, bool& game_paused ) const noexcept;

		// that command ran on this server tick. grounded and tick_base are the partner's after it. true
		// when the drop landed (drop_ticks( )).
		bool ran( std::int32_t tick, std::int32_t command_number, bool grounded, std::int32_t tick_base ) noexcept;

		// whether orange has to get a stop. asking takes it.
		bool take_stop( ) noexcept;

		// the think kept from the partner, or 0. a partner the fix lets go of gets it back.
		std::int32_t held_think( ) const noexcept {
			return m_held_think;
		}

		// whether commands are held or paced now.
		bool pacing( ) const noexcept {
			return m_phase != phase_t::none;
		}

		// the server ticks from the last respawn to its landing, 71 for the drop from the tube. 0 before
		// one landed.
		std::int32_t drop_ticks( ) const noexcept {
			return m_drop_ticks;
		}

	private:
		enum class phase_t : std::uint8_t {
			none,
			hold,  // the schedule went out, and every command waits
			run,   // one per tick, from the start tick on
		};

		// ends the pacing, and owes orange a stop.
		void stop( ) noexcept;

		// the respawn think: the tick it is due on (0 without one), and the clock and the server tick it ran on.
		std::int32_t m_held_think{ };
		std::int32_t m_think_tick{ };
		std::int32_t m_respawn_tick{ };

		// the drop: its next command's tick base, 0 outside one, and how long the last one took.
		std::int32_t m_drop_tick_base{ };
		std::int32_t m_drop_ticks{ };

		// the pacing.
		std::int32_t     m_last_command{ };  // the partner's newest command that ran
		phase_t          m_phase{ phase_t::none };
		spawn_schedule_t m_schedule{ };
		std::int32_t     m_paced{ };  // how many paced ones ran
		bool             m_stop{ };   // a stop is still to be sent
	};

	// -- the hold, without the game --

	enum class spawn_hold_step_t : std::uint8_t {
		none,
		notice,   // tell orange that a hold comes
		hold,     // pause the game
		resume,   // unpause it, and tell orange that it's over
		release,  // someone else paused or unpaused: only tell orange that it's over
	};

	// one frame of the host's. waiting: orange doesn't have its full update yet. latency: orange's average,
	// in seconds. holding: the server's pause is this fix's. noticed: the seconds since the notice, or -1.
	// seconds: how long the hold has lasted.
	spawn_hold_step_t spawn_hold_step( bool waiting, float latency, bool paused, bool holding, float noticed,
	                                   float seconds ) noexcept;

	// the game's pause image (cl_showpausedimage), which both players hide for a hold. orange hears of it in a line of
	// the host's, in which the engine refuses to change the setting, so that changes on the next frame.
	class PausedImage {
	public:
		void use( sdk::IVEngineClient* engine, sdk::ConVar* variable ) noexcept;

		// what the next frame( ) does.
		void hide( bool hide ) noexcept {
			m_hide = hide;
		}

		// hides the image, or puts the player's own value back.
		void frame( );

		bool hidden( ) const noexcept {
			return m_hidden;
		}

	private:
		sdk::IVEngineClient* m_engine{ };
		sdk::ConVar*         m_variable{ };

		bool m_hide{ };
		bool m_hidden{ };
		char m_own_value[ 16 ]{ };
	};

	// -- orange's client, without the game --

	// the newest of orange's commands the host has run by the snapshot of server_tick: none of the paced
	// ones before the start tick, then one a tick.
	std::int32_t scheduled_command( const spawn_schedule_t& schedule, std::int32_t server_tick ) noexcept;

	// whether the schedule is over by the snapshot of server_tick.
	bool schedule_over( const spawn_schedule_t& schedule, std::int32_t server_tick ) noexcept;

	// lowers the acknowledged command (command_ack) to the one the host really ran, but never below
	// last_ack, the snapshot before's. false when nothing changes.
	bool correct_acknowledged( const spawn_schedule_t& schedule, std::int32_t server_tick, std::int32_t last_ack,
	                           std::int32_t& ack ) noexcept;

	// -- in the game --

	// how the two clients talk, through the coop link (features/coop/coop_link.h). each of these may fail,
	// which leaves the game stock.
	struct coop_spawn_link_t {
		// the host sends orange one line.
		bool ( *m_send )( void* context, const char* message );

		// tells the partner whether this client follows, "1" or "0".
		bool ( *m_post )( void* context, const char* value );

		// what orange told the host, or "" while unknown.
		const char* ( *m_partner )( void* context );

		void* m_context;
	};

	// coop_spawn_fix in the game, on both sides. game thread only.
	class CoopSpawn : public Feature< CoopSpawn > {
	public:
		CoopSpawn( );
		~CoopSpawn( ) override;

		void install( ) override;
		void remove( ) override;

		std::string detail( ) const override;
		void        report( Report& report ) const override;

		void set_link( const coop_spawn_link_t& link ) noexcept {
			m_link = link;
		}

		// the session, what the partner follows, and the hold.
		void on_frame( const frame_event_t& event );

		// nothing carries over.
		void on_level_end( const level_end_event_t& event );

		// orange's client got a line from the host: the words after the link's kind. false when it isn't a
		// valid one.
		bool receive( std::int32_t count, const char* const* arguments );

		// for development (p2sr_coop_spawn_test): a split-screen partner counts as remote and following, so
		// a hidden test game shows the respawn and the drop.
		void set_test( bool test ) noexcept {
			m_test = test;
		}

		bool test( ) const noexcept {
			return m_test;
		}

	private:
		// switched off, it still lets go of the partner.
		bool hears( ) const noexcept override {
			return true;
		}

		// hooks the server's player (PhysicsSimulate, PlayerRunCommand) and the client's prediction
		// (PreEntityPacketReceived). false when something isn't found.
		bool hook( const portal2_modules_t& modules, const Portal2Interfaces& interfaces,
		           ConsoleCommandRegistry& commands );

		// p2sr_coop_spawn_test 0|1.
		static void test_command( const sdk::CCommand& command );

		static void PhysicsSimulate( sdk::CBasePlayer* player );
		static void PlayerRunCommand( sdk::CBasePlayer* player, sdk::CUserCmd* command, void* move_helper );
		static void PreEntityPacketReceived( sdk::IPrediction* prediction, int acknowledged, int world_update,
		                                     int ticks_elapsed );

		static CoopSpawn* m_instance;

		static inline Hook< void( sdk::CBasePlayer* ) >                        m_PhysicsSimulate;
		static inline Hook< void( sdk::CBasePlayer*, sdk::CUserCmd*, void* ) > m_PlayerRunCommand;
		static inline Hook< void( sdk::IPrediction*, int, int, int ) >         m_PreEntityPacketReceived;

		// the partner's player while they follow, else null.
		sdk::CBasePlayer* partner( ) const noexcept;

		// the host's side of one PhysicsSimulate. nothing changes for any other player.
		spawn_simulate_t simulate( sdk::CBasePlayer* player );

		// the parts of it: a new server tick, the respawn think, and the drop's schedule.
		void server_tick( sdk::CBasePlayer* player, std::int32_t tick );
		void respawn( sdk::CBasePlayer* player, std::int32_t tick );
		void send_schedule( );

		// how many commands PhysicsSimulate would find waiting.
		std::int32_t waiting_commands( sdk::CBasePlayer& player ) const noexcept;

		// orange's client: corrects how many commands one snapshot acknowledges.
		void correct( int& acknowledged );

		// lets go of the partner: the held think goes back, and a schedule it follows stops.
		void let_go( );

		// tells the partner whether this client follows, and the host looks whether the partner does.
		void exchange_follows( bool enabled, bool remote );

		// one line to orange's client. false when it can't go out.
		bool send( const char* message ) noexcept;

		// the host's hold: one frame of it, and its end.
		void hold_frame( float frame_time );
		void end_hold( bool unpause );

		// for report( ): why nothing of it can act in this session; null when it can.
		const char* idle_word( ) const noexcept;

		// this client's role in words, for detail( ).
		const char* role_text( ) const noexcept;

		bool m_test{ };

		// the game.
		sdk::CGlobalVars*    m_globals{ };
		sdk::IVEngineServer* m_engine_server{ };

		coop_spawn_link_t m_link{ };

		// the host: the partner.
		coop_role_t  m_role{ coop_role_t::none };
		bool         m_follows{ };
		std::int32_t m_read_frames{ };
		std::int32_t m_last_tick{ -1 };  // the last server tick the pacer saw
		SpawnPacer   m_pacer;

		// the host: the hold. only one per level, and none once the partner was alive.
		bool  m_holding{ };
		bool  m_hold_done{ };
		float m_noticed{ -1.0f };  // the seconds since orange was told, or -1
		float m_hold_seconds{ };

		// both.
		PausedImage m_paused_image;

		// orange's client: the schedule it follows.
		bool             m_following{ };
		spawn_schedule_t m_schedule{ };

		// what happened so far, for detail( ).
		std::uint32_t m_respawns{ };
		std::uint32_t m_schedules{ };
		std::uint32_t m_holds{ };
		std::uint32_t m_corrections{ };
	};

}
