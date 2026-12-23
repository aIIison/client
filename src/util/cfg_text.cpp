#include "cfg_text.h"

namespace p2sr {
	std::vector< cfg_command_t > split_cfg( const char* text, std::size_t size ) {
		std::vector< cfg_command_t > commands;
		cfg_command_t                current;
		std::size_t                  line  = 1;
		std::size_t                  index = 0;

		const auto finish = [ & ]( ) {
			if( !current.m_words.empty( ) )
				commands.push_back( std::move( current ) );

			current = { };
		};

		while( text && index < size ) {
			const char value = text[ index ];
			if( value == '\n' ) {
				finish( );
				++line;
				++index;
				continue;
			}

			if( value == ';' ) {
				finish( );
				++index;
				continue;
			}

			if( value == ' ' || value == '\t' || value == '\r' ) {
				++index;
				continue;
			}

			if( value == '/' && index + 1 < size && text[ index + 1 ] == '/' ) {
				while( index < size && text[ index ] != '\n' )
					++index;

				continue;
			}

			if( current.m_words.empty( ) )
				current.m_line = line;

			std::string word;

			if( value == '"' ) {
				++index;
				while( index < size && text[ index ] != '"' && text[ index ] != '\n' )
					word += text[ index++ ];

				if( index < size && text[ index ] == '"' )
					++index;
			}
			else {
				while( index < size && text[ index ] != ' ' && text[ index ] != '\t' && text[ index ] != '\r' &&
				       text[ index ] != '\n' && text[ index ] != ';' && text[ index ] != '"' )
					word += text[ index++ ];
			}

			current.m_words.push_back( std::move( word ) );
		}

		finish( );

		return commands;
	}

	std::string cfg_word( const std::string& word ) {
		return !word.empty( ) && word.find_first_of( " \t;" ) == std::string::npos ? word : "\"" + word + "\"";
	}

	std::string join_cfg_words( const std::vector< std::string >& words, std::size_t first ) {
		std::string out;

		for( std::size_t index = first; index < words.size( ); ++index )
			out += ( index > first ? " " : "" ) + cfg_word( words[ index ] );

		return out;
	}
}
