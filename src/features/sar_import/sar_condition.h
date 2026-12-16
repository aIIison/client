#pragma once

#include "settings/row_conditions.h"

#include <cstdint>
#include <map>
#include <string>
#include <vector>

// the conditions of SAR's cond and conds, read for the SAR setup import
// (#1243): words (orange, coop, cm, menu, same_map, workshop), tests
// (map=, prev_map=, game=, steamid=, ?svar=, #cvar=, %text=, var: and
// cvar: spellings), !, &, | and brackets. A test's value may name an svar
// (?name) or a cvar (#name) too. Only the meaning is SAR's (its docs and
// the configs runners use); the reading is our own. Portable and UI-free.
namespace p2sr::sar_import {
	// one node of a condition.
	struct condition_node_t {
		enum class kind_t : std::uint8_t {
			word,  // orange, coop, cm, menu, same_map, workshop: m_name
			test,  // m_name ("map", "game", "?category", "#sv_cheats", "%1") = m_value
			no,    // !m_children[ 0 ]
			all,   // every child
			any,   // one child at least
		};

		kind_t                          m_kind{ kind_t::word };
		std::string                     m_name;
		std::string                     m_value;
		std::vector< condition_node_t > m_children;
	};

	// false for text SAR wouldn't read either.
	bool parse_condition( const std::string& text, condition_node_t& out );

	// what a condition's test knows: the svars and cvars as the import
	// follows them, and where the player is. at a config's exec the game
	// is at the menu, so every place word is false but menu.
	struct condition_world_t {
		const std::map< std::string, std::string >* m_svars{ };
		const std::map< std::string, std::string >* m_cvars{ };
		bool                                        m_menu{ true };
	};

	// the value a test compares with: ?svar and #cvar read, else the text.
	std::string condition_value( const std::string& value, const condition_world_t& world );

	// whether a condition holds where world says the player is; an unknown
	// cvar or svar is empty, as SAR reads one.
	bool condition_holds( const condition_node_t& condition, const condition_world_t& world );

	// where a condition holds, when it only says where the player is, for
	// sar_on_load rules: the maps it names (any of them), the place bits
	// (row_conditions.h) that must hold too, and a srconfigs category it
	// names. false when it says more than that: a test on an svar the import
	// can't follow, same_map, two places that can't be one condition.
	struct scope_t {
		std::vector< std::string > m_maps;  // empty: any map
		settings::condition_t      m_where{ settings::only_in::anywhere };
		std::string                m_category;  // "sp_cm"; empty for none
	};

	bool condition_scope( const condition_node_t& condition, const condition_world_t& world, scope_t& scope );

	// the place bits a srconfigs category names (sp_cm: challenge mode in
	// single player); false for one with no such place (il, workshop).
	bool category_where( const std::string& category, settings::condition_t& where ) noexcept;
}
