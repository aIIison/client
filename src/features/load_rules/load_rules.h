#pragma once

#include "config.h"
#include "custom_actions/custom_actions.h"
#include "settings/row_conditions.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// load rules (#1245): "when loading these maps or this kind of game, set
// this setting to this value", made on the Load rules page in Settings and
// carried over from a SAR setup's per-map sar_on_load rules (#1243). A rule
// targets a set of maps (any map when empty), a place ("Only in" bits,
// row_conditions.h: single player, coop, challenge mode, fullgame,
// practice) and a fullgame category, and sets one Settings row or game
// option. At each map load the rules are read in order and a later one
// wins; a row a rule set at an earlier load that no rule sets now is put
// back as it was before the first rule set it. Every value goes in through
// the row's own way (custom_actions::write_step), so its range and Run mode
// apply as if the player set it, and the run rules decide which rows a rule
// may change at a load at all (row_rule_t). What is to be put back is kept in
// a hidden setting, so a crash or a quit on a rule's map still puts it back
// at the next start. Portable and UI-free; all work at loads and edits on
// the game thread, nothing per frame.
namespace p2sr::load_rules {
	using custom_actions::step_t;

	// what the run rules let a load change on its own.
	enum class row_rule_t : std::uint8_t {
		free,           // anywhere: the look, sounds and options a player may change any time
		practice_only,  // a practice_only feature's row: only in Practice mode
		gameplay,       // a row that affects gameplay (#1059): only in Practice mode and challenge mode
	};

	struct rule_t {
		std::uint32_t              m_id{ };  // stable: the SAR import's Undo names it
		std::vector< std::string > m_maps;   // map files; any map when empty
		settings::condition_t      m_where{ settings::only_in::anywhere };
		std::string                m_category;  // a fullgame category's id ("sp"); any when empty
		step_t                     m_step;      // a setting or option, its row and the value, as the row takes it typed
	};

	// a load, as the client knows it once the map has loaded.
	struct load_t {
		std::string           m_map;
		settings::condition_t m_possible{ settings::only_in::every };  // settings::possible_conditions
		std::string           m_category;                              // the fullgame category picked
		bool                  m_practice{ };                           // Practice mode is on
		bool                  m_gameplay_free{ };                      // settings::gameplay_conditions_free
	};

	// whether a rule targets this load: one of its maps (ASCII case
	// ignored), its place, and its category in a fullgame.
	bool targets( const rule_t& rule, const load_t& load ) noexcept;

	// whether the run rules let a load change a row of this kind.
	bool allowed( row_rule_t row, const load_t& load ) noexcept;

	// the values the rules set at a load: one step a row, the last rule's
	// that targets it and may change it, in the order the rows first come.
	// row_rule null: every row is free.
	using row_rule_fn_t = row_rule_t ( * )( void* context, const step_t& step );
	std::vector< step_t > load_values( const std::vector< rule_t >& rules, const load_t& load, row_rule_fn_t row_rule, void* context );

	// the rules as the config keeps them (a JSON array), and back. parse
	// skips an entry it can't read and is false only for text that is no
	// JSON array; empty text is no rules.
	std::string rules_text( const std::vector< rule_t >& rules );
	bool        parse_rules( const char* text, std::vector< rule_t >& rules );

	// steps as the put-back list keeps them, and back.
	std::string steps_text( const std::vector< step_t >& steps );
	bool        parse_steps( const char* text, std::vector< step_t >& steps );

	// where a rule's row goes: the calls its own control makes.
	struct targets_t {
		void* m_context{ };

		// the row's value now, as write takes it back; false for a row
		// that isn't there (custom_actions::read_step).
		bool ( *m_read )( void* context, const step_t& step, std::string& value ){ };

		// sets the row as the player would; false when it refused
		// (custom_actions::write_step).
		bool ( *m_write )( void* context, const step_t& step, const char* value ){ };

		// stores a Settings row's value as it is, for putting back a row
		// that is locked now (a practice_only one after Practice mode
		// ended); null: such a row keeps the rule's value.
		bool ( *m_store )( void* context, const step_t& step, const char* value ){ };

		// how the run rules treat a row; null: every row is free.
		row_rule_fn_t m_row_rule{ };
	};

	class LoadRules {
	public:
		// every rule, and the values to put back, in hidden text settings.
		static constexpr const char* list_setting{ "load_rules.list" };
		static constexpr const char* restore_setting{ "load_rules.restore" };
		static constexpr std::size_t max_rules{ 64 };
		static constexpr std::size_t max_maps{ 128 };

		LoadRules( ) = default;
		~LoadRules( );
		LoadRules( const LoadRules& )            = delete;
		LoadRules& operator=( const LoadRules& ) = delete;

		// adds the hidden settings and reads the saved rules and what a
		// rule still held when the game last ended, which restore_all (once
		// the game's start configs ran) or the next load puts back. false
		// when the config refused a setting.
		bool install( Config& config );
		void remove( );

		void set_targets( const targets_t& targets ) noexcept {
			m_targets = targets;
		}

		const std::vector< rule_t >& rules( ) const noexcept {
			return m_rules;
		}

		// null for an unknown id.
		const rule_t* find( std::uint32_t id ) const noexcept;

		// counts the edits, so the page sees a new list.
		std::uint32_t serial( ) const noexcept {
			return m_serial;
		}

		// edits; each saves the config and, in a level, applies the rules
		// again for the map loaded. add gives the new rule's id at the end of
		// the list, 0 when it is full or the step has no row.
		std::uint32_t add( const rule_t& rule );
		bool          erase( std::uint32_t id );
		bool          move( std::uint32_t id, std::int32_t places );
		bool          set_maps( std::uint32_t id, const std::vector< std::string >& maps );
		bool          set_where( std::uint32_t id, settings::condition_t where );
		bool          set_category( std::uint32_t id, const char* category );
		bool          set_step( std::uint32_t id, const step_t& step );
		bool          set_value( std::uint32_t id, const char* value );

		// a map loaded: the rules for it go in, and the rows no rule sets
		// now go back. The number of rows set.
		std::size_t load( const load_t& load );

		// the same load again with Practice mode changed (and its place
		// bits), when a map is loaded; nothing at the menu.
		std::size_t reload( const load_t& load );

		// the map unloaded: an edit at the menu waits for the next load.
		void unload( ) noexcept {
			m_loaded = false;
		}

		// puts back every row a rule set: at start for what the last
		// session left, and when the client shuts down.
		void restore_all( );

		// the rows a rule holds now, with the values they go back to.
		const std::vector< step_t >& held( ) const noexcept {
			return m_held;
		}

	private:
		static void on_change( void* context, setting_id_t setting );

		rule_t* rule_of( std::uint32_t id ) noexcept;
		bool    changed( );           // saves, applies again in a level; always true
		void    save_held( );         // the put-back list to its setting
		void    put_back( const step_t& step );

		Config*               m_config{ };
		setting_id_t          m_list{ invalid_setting };
		setting_id_t          m_restore{ invalid_setting };
		targets_t             m_targets{ };
		std::vector< rule_t > m_rules;
		std::vector< step_t > m_held;  // each row a rule set, with its value from before
		load_t                m_load;  // the last load, while a map is loaded
		bool                  m_loaded{ };
		std::uint32_t         m_serial{ };
		bool                  m_writing{ };  // the list setting is being written; the listener stays out
	};
}
