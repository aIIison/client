#pragma once

#include "bridge/bridge_logic.h"
#include "bridge/command_watch.h"
#include "bridge/coop_guest.h"
#include "bridge/coop_logic.h"
#include "bridge/mounted_content.h"
#include "bridge/savestate_service.h"
#include "game_state.h"
#include "robot.h"
#include "tier1/convar.h"
#include "world/map_entities.h"
#include "world/world_view.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace p2sr {
	class AssetMounts;
	class ConsoleLog;
	class DemoPlayer;
	class EngineBridge;

	namespace mods {
		class ModConsole;
	}

	namespace sdk {
		class ICvar;
	}
}

// the game, for programs without one: fake_game.cpp has every function of EngineBridge that talks to it, in place of the
// real ones.
namespace p2sr::tests {
	class FakeRecorder;

	// where the game's camera is, and how big its picture.
	struct fake_view_t {
		view_matrix_t m_matrix;
		float         m_width;
		float         m_height;
	};

	// a command or a variable, as the game lists them all.
	struct console_entry_t {
		const char* m_name;
		const char* m_help;
		int         m_flags;
	};

	// what the material system says of its window.
	struct fake_video_mode_t {
		std::int32_t m_width;
		std::int32_t m_height;
		bool         m_windowed;
		bool         m_borderless;
	};

	// the game as a test wants it: set what it answers, and read what it was asked. a bridge that has none says that no
	// game is there. one field for each answer, added when a test needs it, in the block of its area.
	class FakeGame {
	public:
		~FakeGame( );
		FakeGame( EngineBridge& bridge, game_state_t& state );
		FakeGame( const FakeGame& )            = delete;
		FakeGame& operator=( const FakeGame& ) = delete;

		// the one behind this bridge, so that two clients have two games; null for none.
		static FakeGame* of( const EngineBridge& bridge ) noexcept;

		// in that map, or at the menu, from the next frame on. nothing else of the state stays.
		void enter( const char* map );
		void leave( );

		// the console sets it, and the client hears of it as from the engine.
		void set_variable( const char* name, const char* value );

		// the console runs the lines it took: one with a variable's name and a value sets it, bind and unbind change a key.
		void run_commands( );

		// one line of them.
		void run_line( const std::string& line );

		// the variable in the engine's own form; null for none of that name.
		const sdk::ConVar* variable( const char* name );

		// -- the state --

		game_state_t& m_state;  // the client's own snapshot

		// -- the console --

		sdk::ICvar*                m_cvar{ };  // the engine's, null while it isn't there
		bool                       m_takes_commands{ true };
		std::vector< std::string > m_commands;         // the lines it took, in order
		command_asker_t            m_asker;            // what asked for the last one
		bool                       m_runs_at_once{ };  // it runs each as it takes it, and keeps it in m_commands
		mods::ModConsole*          m_mod_console{ };   // takes the mods' commands and cvars; null: nothing does

		// its variables, each with its text.
		std::map< std::string, std::string > m_variables;

		// what a variable starts with, where that isn't the text it has.
		std::map< std::string, std::string > m_defaults;

		// who hears of a variable that was set.
		void ( *m_variable_listener )( void* context, const sdk::ConVar* variable ){ };
		void* m_variable_context{ };

		// what the keys are bound to, by their engine codes, and what its aliases stand for.
		std::map< std::int32_t, std::string >             m_keys;
		std::map< std::string, std::string, std::less<> > m_aliases;

		// every command and variable, for the list of them.
		std::vector< console_entry_t > m_entries;

		// the whole lines that it completes to, for the commands that have a completion of their own.
		std::vector< std::string > m_argument_lines;

		ConsoleLog* m_log{ };  // its output, null while nothing catches it

		std::optional< fake_video_mode_t > m_video_mode;

		// -- demos and files --

		AssetMounts* m_asset_mounts{ };  // the modpacks' VPKs, null where it has no place for them

		// -- savestates --

		// the savestate asked for last. one at a time: the test takes it away as it tells how that went.
		struct savestate_request_t {
			savestate_op_t      m_op;
			std::size_t         m_slot;
			savestate_done_fn_t m_done;
			void*               m_context;
		};

		bool                                 m_has_savestates{ };
		std::optional< savestate_request_t > m_savestate;

		std::vector< std::string > m_played;  // the demos it was asked to play, in order

		const char*   m_demo_problem{ };  // it plays no demo, and why
		DemoPlayer*   m_demo_player{ };   // the engine's, null while it has none (fake_demo_player.h)
		std::uint32_t m_demo_ends{ };     // the demos that played to their stop frame
		FakeRecorder* m_recorder{ };      // what records, null while nothing can (fake_recorder.h)

		std::optional< mounted_content_t > m_mounted;  // where it looks for its files, none while it doesn't say

		// -- the server and its entities --

		// the floor buttons by their entity's number, with who is on them, and the taps they got.
		std::map< std::int32_t, floor_button_t >               m_buttons;
		std::int32_t                                           m_button_reads{ };
		std::vector< std::pair< std::int32_t, std::int32_t > > m_taps;  // the button, and the player

		bool m_marks_unsaved{ };  // what a level's start finishes stays out of the player's progress

		bool                            m_server_plugins{ };  // one is loaded
		std::optional< map_entities_t > m_map_entities;       // none: no map runs on the server
		bool                            m_from_save{ true };  // the level goes on from a save; also when nobody knows
		std::set< std::string >         m_classes;            // what the level has an entity of
		std::uint32_t                   m_idle_ticks{ };      // the times it ran and simulated nothing, as in a pause
		player_state_t                  m_players[ 2 ]{ };    // m_known for one that is there; what moves it, moves it here
		const void*                     m_drivers[ 2 ]{ };    // who sends its commands, null for the player's own keys
		bool                            m_run_waits{ };       // the level's run is still to start

		// the values of entities, by the entity's number and the value's name.
		std::map< std::pair< std::int32_t, std::string >, std::int64_t > m_fields;

		const char* m_level_began{ "unknown" };  // how the level that runs did

		// what the player got for a chapter's run, in order, unless there is no player to take it.
		struct chapter_setup_t {
			bool m_betsrighter;
			bool m_fly;
		};

		std::vector< chapter_setup_t > m_chapter_setups;
		bool                           m_takes_chapter_setups{ true };

		// -- views --

		std::optional< fake_view_t > m_view;
		std::optional< vector_t >    m_eye_offset;    // the eyes over the feet, none without a player
		std::int32_t                 m_eye_reads{ };  // and how often that was asked for

		// by split-screen slot: whether its HUD draws the crosshair, and its view on the screen, with the centre from the
		// screen's.
		bool         m_crosshair_drawn[ 2 ]{ true, true };
		bool         m_view_shown[ 2 ]{ };
		std::int32_t m_view_centre[ 2 ][ 2 ]{ };

		// -- coop --

		robot_t               m_robot{ };  // the one the player controls
		coop_partner_t        m_partner{ };
		mutable std::uint32_t m_partner_asks{ };
		std::int32_t          m_partner_protocol{ };
		std::int32_t          m_controlled{ };  // the split-screen player the keys are for

		// the portal gun in each split-screen slot, and how often it was asked for.
		portal_gun_t m_portal_gun[ 2 ]{ };
		std::int32_t m_gun_reads[ 2 ]{ };

		// the connection to the partner, whether the game warns of it, and how often each was asked for.
		coop_connection_t m_connection{ };
		bool              m_connection_warning{ };
		std::int32_t      m_connection_reads{ };
		std::int32_t      m_warning_reads{ };

		// the lines for a partner with the client, in order: a host's sync lines, a guest's asks.
		std::vector< std::string > m_coop_lines;

	private:
		const EngineBridge&                  m_bridge;
		std::map< std::string, sdk::ConVar > m_engine_variables;  // what variable( ) gave, as the engine never moves one
	};
}
