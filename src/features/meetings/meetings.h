#pragma once

#include "demos/map_io.h"

#include <cstdint>
#include <string>
#include <vector>

// the meeting points of a coop map (docs/recorded-partner-plan.md, "Meeting
// points"; docs/re/coop_meetings.md): the places and presses where the game
// goes on only once both robots are there. read from the map's entity lump
// (demos::read_map_io) by tools/meetings_import and shipped as
// meetings/base/<map>.meetings.json; entries a person decided are kept in
// the same file as "hand". the file is read once a map, never per frame.
namespace p2sr::meetings {
	inline constexpr const char*  extension{ ".meetings.json" };
	inline constexpr std::int32_t version{ 1 };

	enum class kind_t : std::uint8_t {
		start,         // the level's start: met when the level starts
		airlock,       // an airlock or a team door
		hub_door,      // a course's door in the hub
		exit,          // the level's exit
		sequence_end,  // the end of a scripted sequence that holds both
		both_press,    // two presses, one by each robot, within a window
	};

	const char* kind_name( kind_t kind ) noexcept;

	// which robot a box counts for: the game's teams, 3 blue (ATLAS) and 2
	// orange (P-body); any for a box either robot fills.
	enum class robot_t : std::uint8_t {
		any,
		blue,
		orange,
	};

	const char* robot_name( robot_t robot ) noexcept;

	struct box_t {
		robot_t  m_robot{ robot_t::any };
		vector_t m_mins{ };
		vector_t m_maxs{ };
	};

	// one half of a both-press: a button or lever.
	struct press_t {
		std::string m_entity;
		vector_t    m_position{ };
	};

	struct meeting_t {
		std::string m_name;
		kind_t      m_kind{ kind_t::airlock };
		bool        m_hand{ };  // a person added it or chose its kind
		std::string m_logic;    // the entity that waits for both (a logic_coop_manager, a math_counter)
		// where the robots meet; a both-press has none, its presses say where.
		std::vector< box_t >   m_boxes;
		std::vector< press_t > m_presses;  // a both-press's halves
		// a both-press: how long one half lasts, so the other must come within
		// it (seconds); 0 when both must be held at once; -1 when the buttons
		// reset themselves and the map's own timers decide.
		float m_window{ };
		// met: m_target gets m_input, m_delay seconds after both were there
		// (the entity_input event, by name). empty for the start.
		std::string m_target;
		std::string m_input;
		float       m_delay{ };
		std::string m_note;  // a hand entry's why
	};

	// a both-robots logic of the map that isn't a meeting point, with why.
	struct other_t {
		std::string m_logic;
		std::string m_why;
		bool        m_hand{ };  // a person decided it
	};

	struct meetings_t {
		std::string              m_map;
		std::vector< meeting_t > m_meetings;
		// both-robots logic that isn't a meeting point, and logic the reader
		// couldn't classify (each needs a hand entry or a hand verdict).
		std::vector< other_t > m_not_meetings;
		std::vector< other_t > m_unclassified;
	};

	// what the entity lump of map shows, with the hand entries and verdicts
	// of hand (the shipped file of the same map; may be null) applied: a
	// hand meeting naming a logic of the map takes its box, presses, window
	// and met input from the map and its name, kind and note from the hand
	// entry; one the map doesn't give stays as it is; a hand verdict puts
	// the logic in not_meetings.
	void derive_meetings( const demos::map_io_t& io, const std::string& map, const meetings_t* hand, meetings_t& out );

	// a .meetings.json's text; false, with why, for anything else.
	bool read_meetings( const char* text, std::size_t size, meetings_t& out, std::string& error );

	std::string write_meetings( const meetings_t& meetings );

	// <folder>/<map>.meetings.json, read; false, with why, when it's missing
	// or damaged.
	bool read_meetings( const std::string& folder, const std::string& map, meetings_t& out, std::string& error );
}
