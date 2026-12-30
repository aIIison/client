#pragma once

#include "bridge/command_watch.h"
#include "component.h"
#include "config.h"
#include "key_remaps.h"
#include "place_keys.h"
#include "settings/held_values.h"
#include "settings/row_places.h"
#include "settings/settings_keys.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// the player's own actions, made on Settings (Keys & mouse): steps that set rows, hold one game action or
// remap keys, run by a bound key. every step goes in through its row's own way (targets_t), so ranges and Run mode
// apply as by hand. only a key press runs one. portable; game thread only.
namespace p2sr::custom_actions {
	// how an action's key acts. a toggle with a +duck step is a crouch toggle.
	enum class mode_t : std::int32_t {
		press,   // the steps once at each press; a game action follows the key
		toggle,  // the steps, then the values from before at the next press
		hold,    // the steps while the key is down, the values from before at release
	};

	inline constexpr std::int32_t mode_count{ 3 };

	// what a step sets.
	enum class step_kind_t : std::int32_t {
		setting,      // a Settings row, by its setting's name
		option,       // a game option (Video, Audio, Keys & mouse), by its variable
		game_action,  // one of the game's actions, by its command ("+duck", "p2sr_restart")
		// a key does a game action instead of its bind: the key's engine name and the command ("MWHEELUP", "+jump").
		key_remap,
	};

	struct step_t {
		step_kind_t m_kind{ };
		std::string m_row;  // the setting, variable or command; for a key remap the key
		// as the row takes it typed: "1", "60", a choice's id; empty for a game action; a key remap's command.
		std::string m_value;
	};

	struct action_t {
		std::uint32_t         m_id{ };  // stable: the binds name it, so a rename keeps them
		std::string           m_name;
		mode_t                m_mode{ mode_t::press };
		settings::place_t     m_place;  // where it works; empty for anywhere
		std::vector< step_t > m_steps;

		// the keys it has in its place only (place_keys.h), by the engine's codes. a key it has everywhere is one of
		// the game's binds.
		std::vector< std::int32_t > m_keys;
		bool                        m_runs_too{ };  // the keys' normal jobs run there as well
	};

	bool operator==( const action_t& left, const action_t& right ) noexcept;

	// the bind: "+p2sr_action <id>". the engine runs "-p2sr_action <id>" when the key comes up, which
	// only a hold, and a press's game action, use.
	inline constexpr const char* press_command{ "+p2sr_action" };
	inline constexpr const char* release_command{ "-p2sr_action" };

	std::string action_bind( std::uint32_t id );

	// one ';' part of a bind: whether it is an action's bind, and whose.
	bool parse_action_bind( const char* part, std::uint32_t& id ) noexcept;

	// the actions as custom_actions.json holds them ({ "version", "actions" }), and back. parse also
	// reads the bare array the old setting held; it skips an entry it can't read and is false only for
	// text that is neither. empty text is no actions.
	std::string actions_text( const std::vector< action_t >& actions );
	bool        parse_actions( const char* text, std::vector< action_t >& actions );

	// the stored word and the label of a mode: "Each press", "Toggle", "While held".
	const char* mode_word( mode_t mode ) noexcept;
	const char* mode_label( mode_t mode ) noexcept;

	// how many game actions an action holds; one at most is allowed.
	std::size_t game_action_count( const action_t& action ) noexcept;

	// whether an action sets this row, or remaps this key, already.
	bool contains_step( const action_t& action, step_kind_t kind, const std::string& row ) noexcept;

	// what a key press did, for the console's line.
	enum class pressed_t : std::uint8_t {
		applied,    // the steps were set
		restored,   // the values from before are back
		released,   // a press's game action let go
		nothing,    // a release a press or toggle doesn't use
		elsewhere,  // the action's condition doesn't hold here
		unknown,    // no such action
	};

	// what makes an action run or end: the player, with a key or by a command without one, or the client by itself (an
	// edit, or its place is over).
	struct trigger_t {
		bool         m_player{ };
		std::int32_t m_key{ sdk::KEY_NONE };
	};

	// a run of an action, or its end, with the action as it is then. borrowed for the call.
	struct run_t {
		struct step_result_t {
			bool        m_refused{ };
			std::string m_now;  // a Settings row's value after it; the game answers an option's command later
		};

		const action_t*              m_action{ };
		pressed_t                    m_result{ };
		trigger_t                    m_trigger;
		std::vector< step_result_t > m_steps;  // one for each of the action's; empty when it isn't its place
	};

	// a run in words, for a demo: what the action is, without its name, and what became of each step (action_runs.cpp).
	std::string run_text( const run_t& run );

	// an action that a key or a command could run where the player is.
	struct ready_action_t {
		std::uint32_t m_id{ };
		std::string   m_text;  // what it is, what its own keys do here, and each of its steps that matters for a run
	};

	// those of the actions with such a step, for a demo (action_runs.cpp).
	std::vector< ready_action_t > ready_actions( const std::vector< action_t >& actions, const settings::here_t& here );

	// for one that was ready before.
	inline constexpr const char* not_ready_text{ "can't run here any more" };

	// where a step's row goes: the same calls its own controls make.
	struct targets_t {
		void* m_context;

		// the row's value now, as write takes it back; false for a row
		// that isn't there.
		bool ( *m_read )( void* context, const step_t& step, std::string& value );

		// sets the row as the player would; false when it refused (a locked
		// or practice_only row in Run mode, a value it can't take).
		bool ( *m_write )( void* context, const step_t& step, const char* value );

		// what write just set, as the game or the setting has it.
		bool ( *m_sent )( void* context, const step_t& step, std::string& text );

		// keeps the player's own values while a toggle or a hold is on. null: they don't come back.
		settings::HeldValues* m_held;

		// a game action's press ("+duck") or release ("-duck"); a key
		// remap's "+jump 112" and "-jump 112" too.
		bool ( *m_command )( void* context, const char* command );

		// whether key_event wants the keys: while a remap is on or an
		// action has a key of its own. null: nothing to tell.
		void ( *m_filter )( void* context, bool active );

		// where the player is, for the action's place. null: anywhere.
		const settings::here_t& ( *m_here )( void* context );

		// whether the game takes keys now, not a menu or a demo. null: it does.
		bool ( *m_playing )( void* context );

		// told of each run and each end. null: nobody listens.
		void ( *m_ran )( void* context, const run_t& run );

		// told of each action that could run from now on, or not any more. null: nobody listens.
		void ( *m_ready )( void* context, const ready_action_t& action );
	};

	class CustomActions : public SelfAdding< CustomActions, Component > {
	public:
		// every action, in <user data>/custom_actions.json. a hidden text setting held them before; install
		// moves its list to the file once.
		static constexpr const char*  file_name{ "custom_actions.json" };
		static constexpr std::int64_t file_version{ 2 };  // 2: maps, keys and runs_too
		static constexpr const char*  list_setting{ "custom_actions.list" };
		static constexpr std::size_t  max_actions{ 64 };
		static constexpr std::size_t  max_steps{ 12 };
		static constexpr std::size_t  max_name{ 47 };  // bytes

		// why a step can't be added.
		static constexpr const char* one_game_action{
		    "One game action per custom action: the rules allow one action command per key press." };
		static constexpr const char* full_steps{ "An action has 12 steps at most." };
		static constexpr const char* same_row{ "That row is a step of this action already." };
		static constexpr const char* same_key{ "That key is remapped by this action already." };
		static constexpr const char* no_such_key{ "That key can't be remapped." };

		CustomActions( );
		~CustomActions( ) override;

		void install( ) override;
		void first_frame( ) override;

		// reads the actions from folder's file, or moves the old setting's list there; false when the
		// config refused that setting. without a folder the list lives in memory only. a file from a newer
		// client is read but never written.
		bool install( Config& config, const std::string& folder = { } );
		void remove( ) override;

		void report( Report& report ) const override;

		void set_targets( const targets_t& targets ) noexcept;

		// a key event, by its engine code: true when the game must not see it, as a remap or an action with the key
		// took it. what an action's own key ran is added to ran.
		bool key_event( std::int32_t code, bool pressed, std::vector< std::uint32_t >& ran );

		// the player is somewhere else: a toggle turned on by its own key ends where that key does its normal job.
		void place_changed( );

		// the actions that could run now, as a demo has them.
		const std::vector< ready_action_t >& ready( ) const noexcept {
			return m_ready;
		}

		const std::vector< action_t >& actions( ) const noexcept {
			return m_actions;
		}

		// null for an unknown id.
		const action_t* find( std::uint32_t id ) const noexcept;

		// counts the edits, so the page and Keys & mouse see a new list.
		std::uint32_t serial( ) const noexcept {
			return m_serial;
		}

		// edits; each writes the file. one to a toggle or hold that is on puts its values back first. add
		// and duplicate give the new action's id, 0 when the list is full; an empty name is refused, a long
		// one cut.
		std::uint32_t add( const char* name );
		std::uint32_t duplicate( std::uint32_t id );
		bool          rename( std::uint32_t id, const char* name );
		bool          erase( std::uint32_t id );
		bool          set_mode( std::uint32_t id, mode_t mode );
		bool          set_condition( std::uint32_t id, settings::condition_t condition );
		bool          set_maps( std::uint32_t id, const std::vector< std::string >& maps );

		// a key it has in its place only, and whether the keys' normal jobs run there too.
		bool add_key( std::uint32_t id, std::int32_t code );
		bool remove_key( std::uint32_t id, std::int32_t code );
		bool set_runs_too( std::uint32_t id, bool runs_too );

		// an action as it was, for Undo: over the one with its id, or back in the list at index.
		bool put( std::size_t index, const action_t& action );

		// a new step at the end; false with why (one of the texts above) for
		// a second game action, a full list or a row it has.
		bool add_step( std::uint32_t id, const step_t& step, const char** why = nullptr );
		bool set_step_value( std::uint32_t id, std::size_t index, const char* value );
		bool remove_step( std::uint32_t id, std::size_t index );

		// a "Key does..." step on another key, by its engine code; false for another kind of step, a key
		// that can't be remapped or one the action remaps already.
		bool set_remap_key( std::uint32_t id, std::size_t index, std::int32_t code );

		// a name for a new action: base, or base with the first free number.
		std::string free_name( const char* base ) const;

		// the action's key going down (pressed) or up. key is that key's code, or none for one that isn't known: the
		// game needs it to see a press and release within one frame, as the wheel's are.
		pressed_t press( std::uint32_t id, bool pressed, std::int32_t key = sdk::KEY_NONE );

		// the action whose steps, or their way back, go to the targets right now; 0 for none.
		std::uint32_t running( ) const noexcept {
			return m_running;
		}

		// whether an action's toggle or hold is on, or a press's game action held.
		bool active( std::uint32_t id ) const noexcept;

		// -- its steps in the client, which the imports and the held values use too (custom_actions_client.cpp) --

		bool read_step( const step_t& step, std::string& value );
		bool write_step( const step_t& step, const char* value );
		bool run_step_command( const char* command );

	private:
		bool sent_text( const step_t& step, std::string& text );
		void action_ran( const run_t& run );
		void action_ready( const ready_action_t& action );

		// what a step asks the console for comes from its action, for the demo that records it.
		command_asker_t step_source( ) const noexcept;

		// an action that is on, with what ends it.
		struct active_t {
			std::uint32_t m_id{ };
			std::string   m_game_action;  // "+duck 17" while it is held; empty for none
			bool          m_remapped{ };  // its key remaps are on
			bool          m_own_key{ };   // turned on by a key of its own
			std::uint32_t m_refused{ };   // a bit for each step that its row or the game refused
		};

		// looks for the actions that could run now, and tells what changed: action_runs.cpp.
		void find_ready( );

		// an action's command, and whether key_event wants the keys now.
		void run_command( std::uint32_t id, const char* command );
		void follow_filter( bool remapping );
		void set_filter( bool active );

		// a key of the actions' own: place_keys.cpp.
		bool press_key( std::int32_t code, std::vector< std::uint32_t >& ran );
		bool release_key( std::int32_t code, std::vector< std::uint32_t >& ran );

		bool name_taken( const std::string& name ) const;

		action_t* action_of( std::uint32_t id ) noexcept;
		active_t* find_active( std::uint32_t id ) noexcept;
		bool      holds( const action_t& action ) const;
		active_t  apply( const action_t& action, bool keep, std::int32_t key );
		bool      set_value( const step_t& step, std::uint32_t id, bool keep );
		void      restore( std::uint32_t id, const trigger_t& trigger = { } );  // and forgets it

		// tells the listener. refused has the refused steps' bits.
		void tell( const action_t& action, pressed_t result, const trigger_t& trigger, std::uint32_t refused );

		bool changed( );  // after every change: writes the file; always true
		void write( );

		std::string             m_path;  // the file; empty: in memory only
		targets_t               m_targets{ };
		KeyRemaps               m_remaps;
		std::vector< action_t > m_actions;
		std::vector< active_t > m_active;

		std::vector< ready_action_t > m_ready;

		// the actions' own keys that are down, and whether key_event gets the keys.
		std::vector< held_key_t > m_held_keys;
		bool                      m_filtering{ };

		std::uint32_t m_running{ };

		std::uint32_t m_serial{ };
		bool          m_read_only{ };  // the file is from a newer client or couldn't be read: never written
		bool          m_unsaved{ };    // the last change couldn't be written
	};
}
