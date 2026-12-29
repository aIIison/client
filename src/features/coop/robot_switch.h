#pragma once

#include "callback.h"
#include "component.h"
#include "events.h"
#include "feature_table.h"
#include "game_state.h"

#include <cstdint>

// Solo Co-op's Switch robot key: p2sr_switch_robot hands the keyboard and mouse to the other robot
// of a splitscreen coop game (docs/re/coop.md, "in_forceuser"). it needs sv_cheats, which the rules
// allow for Solo Co-op alone, so the key turns that on and off.
namespace p2sr::coop {
	inline constexpr const char* switch_command{ "p2sr_switch_robot" };

	// why the key can't switch now, or null when it can.
	const char* switch_refusal( bool splitscreen, bool loading, run_mode_t mode, bool solo_category ) noexcept;

	// what it uses of the game.
	struct robot_switch_sources_t {
		Events*          m_events;
		run_command_fn_t m_run;  // a console command
		void*            m_context;

		// both players of a coop map on this client.
		bool ( *m_splitscreen )( void* context );

		// the level loads, or its start is being kept: a switch would be kept with it.
		bool ( *m_loading )( void* context );

		// a takeover's run has the robots.
		bool ( *m_run_plays )( void* context );

		// the fullgame category chosen is a Solo Co-op one.
		bool ( *m_solo_category )( void* context );

		run_mode_t ( *m_mode )( void* context );

		// the robot that has the controls: 0 the first (blue), 1 the second.
		std::int32_t ( *m_controlled )( void* context );

		// the robot the player starts a level with: the second beside a recorded partner that is the first.
		std::int32_t ( *m_own )( void* context );

		// sv_cheats is on; false when it can't be read.
		bool ( *m_cheats )( void* context );

		// let go of every held '+' button.
		void ( *m_release )( void* context );

		print_fn_t m_print;  // null prints nothing
		void*      m_print_context;
	};

	class RobotSwitch : public SelfAdding< RobotSwitch, Component > {
	public:
		RobotSwitch( );
		~RobotSwitch( ) override;

		void install( ) override;
		void remove( ) override;
		void report( Report& report ) const override;
		void first_frame( ) override;

		bool install( const robot_switch_sources_t& sources );

		// the key: the other robot gets the controls. false, with one line saying why, when it can't.
		bool request( );

		// the level is about to start again, with the controls on the player's own robot: the other one lets go of what
		// it holds, or it would walk off by itself once it gets the controls back.
		void level_restarts( );

		// the Full game screen's category is a Solo Co-op one.
		bool solo_category_chosen( ) const;

		// sv_cheats is on because the key turned it on.
		bool cheats_on( ) const noexcept {
			return m_cheats_on;
		}

	private:
		// robot_switch_client.cpp: what it asks of the client.
		robot_switch_sources_t client_sources( ) const;
		bool                   in_splitscreen_level( ) const;
		bool                   level_loads( ) const;
		bool                   game_cheats_on( ) const;
		void                   release_held_buttons( );

		void on_map_loaded( const map_loaded_event_t& event );

		void say( const char* why );

		robot_switch_sources_t m_sources{ };
		bool                   m_installed{ };

		// sv_cheats is this key's doing.
		bool m_cheats_on{ };
	};
}
