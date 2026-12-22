#pragma once

#include "row_conditions.h"

#include <cstddef>
#include <string>
#include <vector>

// a Settings row's values by place: the row keeps its normal value,
// and an ordered list of exceptions, each a place and the value the row has
// there. A place is "Only in" bits (row_conditions.h: single player, coop,
// a colour, challenge mode, fullgame, practice), a set of maps, or both. An
// exception holds while the player is in its place, and the row is back at
// its normal value once they leave it. Where several hold, one for maps
// wins over one without, then the first in the list: the most specific
// place, then the player's own order. Run mode applies after this, so an
// exception never turns on what Run mode keeps off. Portable and UI-free;
// worked out when the place changes, never per frame.
namespace p2sr::settings {
	struct place_t {
		condition_t                m_where{ only_in::anywhere };
		std::vector< std::string > m_maps;  // map files; any map when empty

		// a place names something: bits, maps or both.
		bool empty( ) const noexcept {
			return m_where == only_in::anywhere && m_maps.empty( );
		}
	};

	struct exception_t {
		place_t m_place;
		double  m_value{ };  // as the row stores it: 0 or 1 for a switch
	};

	// one row's exceptions, by its setting's name.
	struct row_places_t {
		std::string                m_setting;
		std::vector< exception_t > m_exceptions;
	};

	// where the player is: the bits that may hold (possible_conditions) and
	// the map loaded, empty at the menu.
	struct here_t {
		condition_t m_possible{ only_in::every };
		std::string m_map;
	};

	// the most exceptions a row keeps.
	inline constexpr std::size_t max_exceptions{ 8 };

	// whether the player is in a place: a map is loaded, the place's bits
	// may hold there and, when it names maps, it is one of them (ASCII case
	// ignored). An empty place holds nowhere, and none holds at the menu.
	bool place_holds( const place_t& place, const here_t& here ) noexcept;

	// the exception that holds here: maps first, then the list's order; null
	// for none.
	const exception_t* holding( const std::vector< exception_t >& exceptions, const here_t& here ) noexcept;

	// a row's exceptions in a list; null for a row without.
	const row_places_t* find_places( const std::vector< row_places_t >& rows, const char* setting ) noexcept;

	// a place as the settings file writes a row's value there (a Config
	// variant, "name @ <place> = value"): its condition words, then its
	// maps, split by spaces ("coop orange mp_coop_doors"). parse_place reads
	// it back; a word that isn't a condition word is a map.
	std::string place_text( const place_t& place );
	place_t     parse_place( const char* text );

	// the list as one text for every row, as the settings.by_place setting
	// kept it before values by place moved into the file: entries
	// "<setting>=<exception>|<exception>" split by ';', an exception
	// "<bits>@<map>,<map>:<value>" (condition_words for the bits; no '@'
	// without maps). parse skips what it can't read and drops places that
	// name nothing.
	std::string                 places_text( const std::vector< row_places_t >& rows );
	std::vector< row_places_t > parse_places( const char* text );

	// the list with one row's exceptions replaced (none takes the row out).
	std::vector< row_places_t > with_places( const std::vector< row_places_t >& rows, const char* setting,
	                                         const std::vector< exception_t >& exceptions );

	// a place as the editor and a row's menu name it: "Challenge mode",
	// "Coop · Orange · Portal Gun", "Fullgame · 3 maps". short_form, for a
	// row's tag, says "CM" for challenge mode.
	std::string place_label( const place_t& place, bool short_form = false );

	// an official map's name ("Portal Gun") for its file; the file itself
	// for any other map.
	std::string map_label( const std::string& file );
}
