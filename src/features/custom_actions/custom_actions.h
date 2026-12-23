#pragma once

#include "config.h"
#include "key_remaps.h"
#include "settings/row_conditions.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// custom actions: the player's own actions, made on the Custom
// actions page in Settings out of the client's base actions and bound on the
// Controls page like any other key. An action has a name and steps: a step
// sets a Settings row or a game option to a value, or holds one game action
// (+duck). How the key acts is the action's own:
//   press   the steps once at each press; a game action follows the key
//   toggle  the steps, then the values from before at the next press
//   hold    the steps while the key is down, the values from before at release
// so a toggle with a +duck step is a crouch toggle. Every step goes in
// through its row's own way (targets_t, step_rows.h), so its range, Run
// mode, practice_only and the row's own condition apply exactly as if the
// player set it by hand; the action's condition decides whether a press does
// anything. A "Key does..." step makes a key run a game action
// instead of its own bind while the action is on, a remap in the key hook
// (key_remaps.h) that never touches the binds; it presses nothing itself, so
// it isn't the action's one game action, and in an Each press action it lasts
// as long as the key is down, as that action's game action does. Actions run only on a key press, never at a load or on
// their own.
// Portable and UI-free; all calls on the game thread, never per frame.
namespace p2sr::custom_actions {
	// how an action's key acts.
	enum class mode_t : std::int32_t {
		press,
		toggle,
		hold,
	};

	inline constexpr std::int32_t mode_count{ 3 };

	// what a step sets.
	enum class step_kind_t : std::int32_t {
		setting,      // a Settings row, by its setting's name
		option,       // a game option (Video, Audio, Controls), by its variable
		game_action,  // one of the game's + actions, by its command ("+duck")
		// a key does a game action instead of its bind: the key's engine name and the command ("MWHEELUP", "+jump")
		key_remap,
	};

	struct step_t {
		step_kind_t m_kind{ };
		std::string m_row;  // the setting, variable or command; for a key remap the key
		// as the row takes it typed: "1", "60", a choice's id; empty for a game action; a key remap's command
		std::string m_value;
	};

	struct action_t {
		std::uint32_t         m_id{ };  // stable: the binds name it, so a rename keeps them
		std::string           m_name;
		mode_t                m_mode{ mode_t::press };
		settings::condition_t m_condition{ settings::only_in::anywhere };
		std::vector< step_t > m_steps;
	};

	// the bind: "+p2sr_action <id>". The engine runs "-p2sr_action <id>" when
	// the key comes up, which only a hold, and a press's game action, use.
	inline constexpr const char* press_command{ "+p2sr_action" };
	inline constexpr const char* release_command{ "-p2sr_action" };

	std::string action_bind( std::uint32_t id );

	// one ';' part of a bind: whether it is an action's bind, and whose.
	bool parse_action_bind( const char* part, std::uint32_t& id ) noexcept;

	// the actions as custom_actions.json holds them ({ "version", "actions" }),
	// and back. parse also reads the bare array custom_actions.list held; it
	// skips an entry it can't read and is false only for text that is neither;
	// empty text is no actions.
	std::string actions_text( const std::vector< action_t >& actions );
	bool        parse_actions( const char* text, std::vector< action_t >& actions );

	// the stored word and the label of a mode: "Each press", "Toggle", "While held".
	const char* mode_word( mode_t mode ) noexcept;
	const char* mode_label( mode_t mode ) noexcept;

	// how many game actions an action holds; one at most is allowed.
	std::size_t game_action_count( const action_t& action ) noexcept;

	// where a step's row goes: the same calls its own controls make.
	struct targets_t {
		void* m_context;

		// the row's value now, as write takes it back; false for a row
		// that isn't there.
		bool ( *m_read )( void* context, const step_t& step, std::string& value );

		// sets the row as the player would; false when it refused (a locked
		// or practice_only row in Run mode, a value it can't take).
		bool ( *m_write )( void* context, const step_t& step, const char* value );

		// a game action's press ("+duck") or release ("-duck"); a key
		// remap's "+jump 112" and "-jump 112" too.
		bool ( *m_command )( void* context, const char* command );

		// the first key remap came on or the last went off: the key
		// hook takes keys only while one is on. null: nothing to tell.
		void ( *m_remapping )( void* context, bool active );

		// where the player is (settings::possible_conditions), for the
		// action's condition. null: anywhere.
		settings::condition_t ( *m_possible )( void* context );
	};

	// what a key press did, for the console's line.
	enum class pressed_t : std::uint8_t {
		applied,    // the steps were set
		restored,   // the values from before are back
		released,   // a press's game action let go
		nothing,    // a release a press or toggle doesn't use
		elsewhere,  // the action's condition doesn't hold here
		unknown,    // no such action
	};

	class CustomActions {
	public:
		// every action, in <user data>/custom_actions.json. The hidden text
		// setting held them before; install moves its list to the file once.
		static constexpr const char*  file_name{ "custom_actions.json" };
		static constexpr std::int64_t file_version{ 1 };
		static constexpr const char*  list_setting{ "custom_actions.list" };
		static constexpr std::size_t  max_actions{ 32 };
		static constexpr std::size_t  max_steps{ 12 };
		static constexpr std::size_t  max_name{ 47 };  // bytes

		// why a step can't be added.
		static constexpr const char* one_game_action{
		    "One game action per custom action: the rules allow one action command per key press." };
		static constexpr const char* full_steps{ "An action has 12 steps at most." };
		static constexpr const char* same_row{ "That row is a step of this action already." };
		static constexpr const char* same_key{ "That key is remapped by this action already." };
		static constexpr const char* no_such_key{ "That key can't be remapped." };

		CustomActions( ) = default;
		~CustomActions( );
		CustomActions( const CustomActions& )            = delete;
		CustomActions& operator=( const CustomActions& ) = delete;

		// reads the actions from folder's file, or moves the old setting's
		// list there when the file is missing; false when the config refused
		// the old setting. Without a folder the list lives in memory only.
		// A file from a newer client is read but never written.
		bool install( Config& config, const std::string& folder = { } );
		void remove( );

		void set_targets( const targets_t& targets ) noexcept;

		// the key hook's way in: true for a key a remap took.
		KeyRemaps& remaps( ) noexcept {
			return m_remaps;
		}

		const std::vector< action_t >& actions( ) const noexcept {
			return m_actions;
		}

		// null for an unknown id.
		const action_t* find( std::uint32_t id ) const noexcept;

		// counts the edits, so the page and Controls see a new list.
		std::uint32_t serial( ) const noexcept {
			return m_serial;
		}

		// edits; each writes the file. An edit to an action that is on
		// (a toggle or hold) puts its values back first. add and duplicate
		// give the new action's id, 0 when the list is full; an empty name
		// is refused, a long one cut.
		std::uint32_t add( const char* name );
		std::uint32_t duplicate( std::uint32_t id );
		bool          rename( std::uint32_t id, const char* name );
		bool          erase( std::uint32_t id );
		bool          set_mode( std::uint32_t id, mode_t mode );
		bool          set_condition( std::uint32_t id, settings::condition_t condition );

		// a new step at the end; false with why (one of the texts above) for
		// a second game action, a full list or a row it has.
		bool add_step( std::uint32_t id, const step_t& step, const char** why = nullptr );
		bool set_step_value( std::uint32_t id, std::size_t index, const char* value );
		bool remove_step( std::uint32_t id, std::size_t index );

		// a "Key does..." step on another key, by its engine code (Your keys
		// on Controls); false for another kind of step, a key that
		// can't be remapped or one the action remaps already.
		bool set_remap_key( std::uint32_t id, std::size_t index, std::int32_t code );

		// a name for a new action: base, or base with the first free number.
		std::string free_name( const char* base ) const;

		// the action's key going down (pressed) or up.
		pressed_t press( std::uint32_t id, bool pressed );

		// whether an action's toggle or hold is on, or a press's game action held.
		bool active( std::uint32_t id ) const noexcept;

	private:
		// what the remaps need of the game (targets_t).
		void run_command( const char* command ) const;
		void tell_remapping( bool active ) const;
		bool name_taken( const std::string& name ) const;

		// a step's row as it was before the action set it.
		struct saved_t {
			step_t m_step;  // the row, with its value from before
		};

		struct active_t {
			std::uint32_t          m_id;
			std::vector< saved_t > m_saved;
			std::string            m_game_action;  // "+duck" while it is held; empty for none
			bool                   m_remapped{ };  // its key remaps are on
		};

		action_t* action_of( std::uint32_t id ) noexcept;
		active_t* find_active( std::uint32_t id ) noexcept;
		bool      holds( const action_t& action ) const;
		active_t  apply( const action_t& action, bool keep );
		void      restore( std::uint32_t id );  // and forgets it
		bool      changed( );                   // writes the file; always true

		std::string             m_path;  // the file; empty: in memory only
		targets_t               m_targets{ };
		KeyRemaps               m_remaps;
		std::vector< action_t > m_actions;
		std::vector< active_t > m_active;
		std::uint32_t           m_serial{ };
		bool                    m_newer{ };  // the file is from a newer client: never written
	};
}
