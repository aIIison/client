#pragma once

#include "callback.h"
#include "events.h"
#include "feature_table.h"
#include "game_state.h"

#include <cstdint>

// Solo Co-op's Switch robot key (#401): p2sr_switch_robot, which the Switch
// robot bind on the Controls page runs, hands the keyboard and mouse to the
// other robot of a splitscreen coop game, as srconfigs' swapsplit does: the
// held movement and fire buttons are let go first, so nothing sticks, then
// in_forceuser picks the robot (docs/re/coop.md, "in_forceuser"). The game
// allows in_forceuser only with sv_cheats on, which the rules allow for Solo
// Co-op alone (the maintainer's answer on #401): in run mode the key works
// only while the Solo Co-op category is chosen, and anywhere in practice
// mode. The key turns sv_cheats on when it is off and turns it off again
// once a map loads that isn't splitscreen coop. Nothing runs per frame.
namespace p2sr::coop {
	inline constexpr const char* switch_command{ "p2sr_switch_robot" };

	// why the key can't switch now, or null when it can.
	const char* switch_refusal( bool splitscreen, run_mode_t mode, bool solo_category ) noexcept;

	struct robot_switch_sources_t {
		Events*          m_events;
		run_command_fn_t m_run;  // a console command
		void*            m_context;
		// both players of a coop map on this client.
		bool ( *m_splitscreen )( void* context );
		// the fullgame category chosen is a Solo Co-op one.
		bool ( *m_solo_category )( void* context );
		run_mode_t ( *m_mode )( void* context );
		// sv_cheats is on; false when it can't be read.
		bool ( *m_cheats )( void* context );
		// let go of every held '+' button.
		void ( *m_release )( void* context );
		print_fn_t m_print;  // null prints nothing
		void*      m_print_context;
	};

	class RobotSwitch {
	public:
		RobotSwitch( ) = default;
		~RobotSwitch( );
		RobotSwitch( const RobotSwitch& )            = delete;
		RobotSwitch& operator=( const RobotSwitch& ) = delete;

		bool install( const robot_switch_sources_t& sources );
		void remove( );

		// the key: the other robot gets the controls. false, with one line
		// saying why, when it can't.
		bool request( );

		// the robot the controls go to: 0 the first (blue), 1 the second.
		std::int32_t user( ) const noexcept {
			return m_user;
		}

		// sv_cheats is on because the key turned it on.
		bool cheats_on( ) const noexcept {
			return m_cheats_on;
		}

	private:
		static void on_map_loaded( void* context, const map_loaded_event_t& event );

		void say( const char* why );

		robot_switch_sources_t m_sources{ };
		bool                   m_installed{ };
		std::int32_t           m_user{ };
		bool                   m_cheats_on{ };
	};
}
