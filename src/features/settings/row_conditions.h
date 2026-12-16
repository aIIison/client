#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

// "only in…" (#609): where a Settings row acts. A row keeps one value, the
// same in every game mode (#337); its condition only says where that value
// counts. Where the condition doesn't hold the row acts as off, or at its
// default for a number row, and Run mode still applies after that, so a
// condition never turns on what Run mode keeps off. Portable and UI-free.
namespace p2sr::settings {
	// a condition is a set of bits; none means anywhere. inside a group the
	// bits are alternatives (single player or coop), and every group with a
	// bit must hold (coop and orange).
	using condition_t = std::uint32_t;

	namespace only_in {
		inline constexpr condition_t anywhere{ 0 };

		inline constexpr condition_t single_player{ 1u << 0 };
		inline constexpr condition_t coop{ 1u << 1 };
		inline constexpr condition_t blue{ 1u << 2 };    // the coop host, Atlas
		inline constexpr condition_t orange{ 1u << 3 };  // the coop guest, P-body
		inline constexpr condition_t challenge_mode{ 1u << 4 };
		inline constexpr condition_t fullgame{ 1u << 5 };
		inline constexpr condition_t practice{ 1u << 6 };  // Practice mode, wherever it is played

		inline constexpr condition_t players{ single_player | coop };
		inline constexpr condition_t colours{ blue | orange };
		inline constexpr condition_t modes{ challenge_mode | fullgame | practice };
		inline constexpr condition_t every{ players | colours | modes };
	}

	// one condition bit: its stored word and its label in the menu and tag.
	struct condition_name_t {
		condition_t m_bit;
		const char* m_word;
		const char* m_label;
	};

	// in the menu's order, group by group.
	inline constexpr condition_name_t condition_names[]{
	    { only_in::single_player, "single_player", "Single player" },
	    { only_in::coop, "coop", "Coop" },
	    { only_in::blue, "blue", "Blue" },
	    { only_in::orange, "orange", "Orange" },
	    { only_in::challenge_mode, "cm", "Challenge mode" },
	    { only_in::fullgame, "fullgame", "Full game" },
	    { only_in::practice, "practice", "Practice" },
	};

	// where the player is, as far as the client knows it.
	struct play_t {
		bool m_in_level;        // a map is loaded; at the menu what comes next isn't known
		bool m_coop;            // a coop map, or a coop session
		bool m_blue;            // playing blue: the host, or a splitscreen player
		bool m_orange;          // playing orange: the guest, or a splitscreen player
		bool m_challenge_mode;  // the map is played in challenge mode
		bool m_practice;        // Practice mode is on
	};

	// the condition bits that may hold now: in a level exactly where the
	// player is (no colour in single player); at the menu every player and
	// colour bit, and the mode bits Practice mode allows (practice, or
	// challenge mode and fullgame), since only that is known there.
	condition_t possible_conditions( const play_t& play ) noexcept;

	// whether a condition may change a row that affects gameplay (slow walk,
	// funnel into portals) as the player moves between maps (#1059): in
	// Practice mode, and in challenge mode, whose attempt starts after the
	// map has loaded. The rules allow such automatic changes of functional
	// commands only there; in a fullgame run they never happen on their own.
	// A key press is not a condition, so it always works.
	constexpr bool gameplay_conditions_free( const play_t& play ) noexcept {
		return play.m_practice || play.m_challenge_mode;
	}

	// whether a row with this condition acts, given what may hold: every
	// group the condition names has a bit that may hold.
	bool condition_holds( condition_t condition, condition_t possible ) noexcept;

	// the row's tag: the labels, " or " inside a group and " · " between
	// groups ("Coop · Orange", "Challenge mode or practice"); empty for
	// anywhere.
	void condition_tag( condition_t condition, char* out, std::size_t size ) noexcept;

	// the stored words, '+' between them ("coop+orange"), and back; unknown
	// words are skipped.
	std::string condition_words( condition_t condition );
	condition_t parse_condition( const char* words ) noexcept;

	// the rows' conditions as the config keeps them, one text for all:
	// "<setting>=<words>" entries split by ';'. find_condition is a row's
	// (anywhere when it has none); with_condition is the list with that
	// row's entry replaced, added or, for anywhere, taken out.
	condition_t find_condition( const char* list, const char* setting ) noexcept;
	std::string with_condition( const char* list, const char* setting, condition_t condition );
}
