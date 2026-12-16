#pragma once

#include <cstddef>
#include <string>
#include <vector>

// the game console's way of reading a cfg file: blanks separate words,
// quotes group them, // starts a comment and ; or a line's end ends a
// command outside quotes. a quote runs to the next quote or the line's end.
// SAR's trigger sets (triggers_sar.cpp) and the SAR setup import
// (sar_import/) read cfg text through it.
namespace p2sr {
	// one command: its words and the line it started on (from 1).
	struct cfg_command_t {
		std::size_t                m_line{ };
		std::vector< std::string > m_words;
	};

	std::vector< cfg_command_t > split_cfg( const char* text, std::size_t size );

	inline std::vector< cfg_command_t > split_cfg( const std::string& text ) {
		return split_cfg( text.data( ), text.size( ) );
	}

	// a word as a command line takes it back: quoted when it is empty or
	// holds a blank or a ';'.
	std::string cfg_word( const std::string& word );

	// words from first on, each through cfg_word, one space between them.
	std::string join_cfg_words( const std::vector< std::string >& words, std::size_t first = 0 );

	// the words from first on as an alias's body: one word as it is ("a; b"
	// runs two commands, as the game's alias does), several joined as above.
	inline std::string cfg_body( const std::vector< std::string >& words, std::size_t first ) {
		if( first >= words.size( ) )
			return { };

		return words.size( ) == first + 1 ? words[ first ] : join_cfg_words( words, first );
	}
}
