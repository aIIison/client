#pragma once

#include "key_overview.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// what the key map says: for the place picked over it, what every key does there, which keys differ from everywhere
// else, and everything a key can do. read off the model's binds and the custom actions. portable and UI-free.
namespace p2sr::game_options {
	class GameOptionsModel;

	// the places over the map.
	enum class map_place_t : std::int32_t {
		everywhere,
		single_player,
		coop,
		challenge_mode,
		fullgame,
		practice,
	};

	inline constexpr std::size_t map_place_count{ 6 };

	// "Everywhere", "Challenge mode".
	const char* map_place_label( map_place_t place ) noexcept;

	// the place itself; an empty one for everywhere.
	settings::place_t place_of( map_place_t place );

	// whether a job's place is one of these: "Coop · Orange" is coop's, "Challenge mode" isn't. a job for maps alone is
	// under the players those maps are for.
	bool place_in( const settings::place_t& place, map_place_t tab ) noexcept;

	// a job's place split at a tab: what of it is under the tab, and what is left without that. nothing is left of a
	// place that is only there.
	settings::place_t place_under( const settings::place_t& place, map_place_t tab );
	settings::place_t place_without( const settings::place_t& place, map_place_t tab );

	// what a key does, by kind: a colour each.
	enum class job_kind_t : std::int32_t {
		movement,
		portal_gun,
		runs,
		practice,
		coop,
		game,
		own,  // the player's own actions, and commands no row has
	};

	inline constexpr std::size_t job_kind_count{ 7 };

	// how the map names a job.
	struct job_name_t {
		std::string m_label;  // "Fire blue portal"
		std::string m_short;  // on the key: "Blue portal"; a line end where a long word breaks
		job_kind_t  m_kind{ job_kind_t::own };
	};

	// one key, as the picture shows it.
	struct key_face_t {
		std::string m_job;  // its short name; empty for a key that does nothing
		job_kind_t  m_kind{ };
		std::string m_tag;         // "CM", "+1", "2"
		bool        m_warning{ };  // the tag counts what one press does at once
		bool        m_lit{ };      // it does something else here than everywhere
	};

	// which of everything a key can do shows.
	enum class map_filter_t : std::int32_t {
		all,
		no_key,
		used_twice,
	};

	// one thing a key can do.
	struct map_action_t {
		std::string                 m_command;  // a custom action's bind too
		job_name_t                  m_name;
		const char*                 m_description{ "" };
		std::vector< std::int32_t > m_keys;  // that do it, in the place picked or everywhere
	};

	// an action made for one job of one key: the game's command, a press, and its name. null for the player's own.
	const std::string* single_command( const custom_actions::action_t& action ) noexcept;

	// an action without steps that holds a key back in a place.
	inline constexpr const char* nothing_name{ "Nothing" };
	bool                         does_nothing( const custom_actions::action_t& action ) noexcept;

	class KeyMap {
	public:
		explicit KeyMap( const GameOptionsModel& model ) noexcept : m_model( model ) {
		}

		// a key's entry; null for one that does nothing.
		const bound_key_t* key( std::int32_t code ) const noexcept;

		// a job's name, and a command's.
		job_name_t name_of( const key_job_t& job ) const;
		job_name_t name_of( const std::string& command ) const;

		// the jobs one press runs in a place, by their place in the entry: the one that takes the key first.
		std::vector< std::size_t > running( const bound_key_t& key, map_place_t place ) const;

		key_face_t face( std::int32_t code, map_place_t place ) const;

		// whether one press runs more than one of the game's actions (run/rules.h) in a place, or for Everywhere in any
		// place a run can be in.
		bool several_actions( std::int32_t code, map_place_t place ) const;

		// how many keys differ in a place.
		std::size_t differing( map_place_t place ) const;

		// everything a key can do, the page's own rows first. a query keeps what has it in its name, or is on a key of
		// that name.
		std::vector< map_action_t > actions( map_place_t place, map_filter_t filter, const char* query = "" ) const;

	private:
		const custom_actions::action_t* action_of( const key_job_t& job ) const noexcept;

		std::size_t                 game_actions( const bound_key_t& key, map_place_t place ) const;
		std::vector< std::int32_t > keys_doing( const std::string& command, map_place_t place ) const;

		const GameOptionsModel& m_model;
	};
}
