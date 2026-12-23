#pragma once

#include "key_board.h"
#include "key_map.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// what the key map's document binds (screens/game_options/key_map.rml): its keys, places, the chosen key's jobs and
// the actions, as plain rows, and how each is made from what KeyMap says.
namespace p2sr::game_options {
	// one key of the picture, its box in percent of the picture.
	struct key_view_t {
		std::int32_t m_index;
		std::int32_t m_part;   // board_part_t
		std::int32_t m_shape;  // 0 a key, 1 and 2 the mouse's left and right button

		float m_left;
		float m_top;
		float m_width;
		float m_height;

		bool m_known;    // the game knows it
		bool m_bound;    // it does something
		bool m_lit;      // it differs in the place picked
		bool m_faded;    // it doesn't, while a place is picked
		bool m_warning;  // its tag counts what one press does at once
		bool m_turned;   // flips when its job changes, so that fades in
		bool m_dimmed;   // the search found nothing it does

		std::int32_t m_flash;  // 0, then 1 and 2 in turn: each edit of the key lights it up once

		char m_label[ 16 ];
		char m_job[ 48 ];
		char m_tag[ 8 ];
		char m_colour[ 10 ];
	};

	struct place_tab_t {
		std::int32_t m_index;
		std::int32_t m_count;  // the keys that differ there
		char         m_label[ 24 ];
	};

	// one of the kinds of jobs, in the line under the picture.
	struct kind_view_t {
		char m_label[ 16 ];
		char m_colour[ 10 ];
	};

	// one job of the chosen key. m_base is its number for the controls (map_control).
	struct job_view_t {
		std::int32_t m_base;
		bool         m_open;

		// what it offers.
		bool m_more;
		bool m_remove;
		bool m_go_to;
		bool m_edit;

		std::int32_t m_mode;      // custom_actions::mode_t; -1 when there is nothing to choose
		bool         m_press;     // each press is a choice too
		std::int32_t m_runs_too;  // 0 or 1; -1 without a usual job in its place

		char m_name[ 48 ];
		char m_place[ 64 ];
		char m_detail[ 160 ];
		char m_maps[ 96 ];
		char m_usual[ 48 ];  // the job it takes the place of
	};

	// a colour chip: one robot a job is only for, by its place in condition_names.
	struct chip_t {
		std::int32_t m_index;
		bool         m_on;
		char         m_label[ 24 ];
	};

	// one line of everything a key can do.
	struct action_view_t {
		std::int32_t m_index;  // into the actions; -1 for a heading
		bool         m_heading;
		bool         m_new;      // "New action", after the player's own
		bool         m_lit;      // the chosen key does it
		bool         m_waiting;  // it asks for a key

		char m_label[ 64 ];
		char m_colour[ 10 ];
		char m_key[ 16 ];
		char m_second_key[ 16 ];
		char m_more[ 8 ];  // "+2"
	};

	// the panel's controls, as the document and the keyboard name them: the key's own as they are, a job's added to its
	// base, a map of the search to map_row.
	namespace map_control {
		inline constexpr std::int32_t none{ -1 };
		inline constexpr std::int32_t add{ 1 };
		inline constexpr std::int32_t swap{ 2 };

		inline constexpr std::int32_t job_stride{ 100 };
		inline constexpr std::int32_t open{ 0 };
		inline constexpr std::int32_t remove{ 2 };
		inline constexpr std::int32_t go_to{ 3 };
		inline constexpr std::int32_t edit{ 4 };
		inline constexpr std::int32_t mode{ 10 };   // and the modes after it
		inline constexpr std::int32_t place{ 20 };  // and the colours' places in condition_names after it
		inline constexpr std::int32_t maps{ 28 };
		inline constexpr std::int32_t stays_off{ 30 };
		inline constexpr std::int32_t runs_too{ 31 };

		inline constexpr std::int32_t map_row{ 100000 };
	}

	// the columns the actions stand in.
	inline constexpr std::size_t action_columns{ 3 };

	// a kind's colour and name.
	const char* kind_colour( job_kind_t kind ) noexcept;
	const char* kind_label( job_kind_t kind ) noexcept;

	// "in challenge mode", for a place's tab.
	std::string in_place( map_place_t place );

	// a key's name where there is little room: "M1", "Wheel up", "Space".
	std::string short_key_name( std::int32_t code );

	// a key as it stands on the board, and what it does in a place.
	key_view_t place_key( const board_key_t& key, std::size_t index );
	void       show_face( const KeyMap& map, const board_key_t& key, map_place_t place, key_view_t& view );

	// the actions by kind, a heading over each, in their columns. chosen is the key picked. a search leaves out New
	// action.
	std::vector< action_view_t > action_column( const std::vector< map_action_t >& actions, std::size_t column,
	                                            std::int32_t chosen, bool searching );
}
