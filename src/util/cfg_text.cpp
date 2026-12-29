#include "cfg_text.h"

#include <cstring>
#include <utility>

// splitting a cfg file into commands and words, and putting words back together.

namespace p2sr {
	namespace {
		// the characters a word without quotes ends at.
		constexpr const char* word_ends{ " \t\r\n;\"" };

		// the word at index, in quotes or not, with index moved past it.
		std::string read_word( const char* text, std::size_t size, std::size_t& index ) {
			std::string word;

			// without quotes it runs to the next character that ends one.
			if( text[ index ] != '"' ) {
				while( index < size && ( !text[ index ] || !std::strchr( word_ends, text[ index ] ) ) )
					word += text[ index++ ];

				return word;
			}

			// in quotes, to the next quote or the line's end.
			++index;
			while( index < size && text[ index ] != '"' && text[ index ] != '\n' )
				word += text[ index++ ];

			if( index < size && text[ index ] == '"' )
				++index;

			return word;
		}

		// adds the command, when it has any words, and starts a new one.
		void finish_command( std::vector< cfg_command_t >& commands, cfg_command_t& command ) {
			if( !command.m_words.empty( ) )
				commands.push_back( std::move( command ) );

			command = { };
		}
	}

	std::vector< cfg_command_t > split_cfg( const char* text, std::size_t size ) {
		std::vector< cfg_command_t > commands;
		cfg_command_t                current;
		std::size_t                  line  = 1;
		std::size_t                  index = 0;

		while( text && index < size ) {
			const char character = text[ index ];

			// a line's end or a ';' ends the command.
			if( character == '\n' || character == ';' ) {
				finish_command( commands, current );
				line += character == '\n' ? 1 : 0;
				++index;
				continue;
			}

			if( character == ' ' || character == '\t' || character == '\r' ) {
				++index;
				continue;
			}

			// a comment runs to the line's end.
			if( character == '/' && index + 1 < size && text[ index + 1 ] == '/' ) {
				while( index < size && text[ index ] != '\n' )
					++index;

				continue;
			}

			// a word; the first one says where the command starts.
			if( current.m_words.empty( ) )
				current.m_line = line;

			current.m_words.push_back( read_word( text, size, index ) );
		}

		// the last line may have no end.
		finish_command( commands, current );

		return commands;
	}

	std::string cfg_word( const std::string& word ) {
		const bool plain = !word.empty( ) && word.find_first_of( " \t;" ) == std::string::npos;
		return plain ? word : "\"" + word + "\"";
	}

	std::string join_cfg_words( const std::vector< std::string >& words, std::size_t first ) {
		std::string out;

		for( std::size_t index = first; index < words.size( ); ++index )
			out += ( index > first ? " " : "" ) + cfg_word( words[ index ] );

		return out;
	}
}
