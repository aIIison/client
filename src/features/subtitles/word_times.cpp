#include "word_times.h"

#include "files.h"
#include "text.h"

#include <algorithm>
#include <limits>

namespace p2sr::subtitles {
	std::uint32_t subtitle_key( std::string sound ) {
		sound = lowercase( std::move( sound ) );
		return crc32( sound.data( ), sound.size( ) );
	}

	bool WordTimes::read( const std::string& text ) {
		clear( );

		for( std::size_t at = 0; at < text.size( ); ) {
			if( !read_line( trimmed( next_line( text, at ) ) ) ) {
				clear( );
				return false;
			}
		}

		std::sort( m_lines.begin( ), m_lines.end( ),
		           []( const line_t& left, const line_t& right ) { return left.m_key < right.m_key; } );
		return true;
	}

	bool WordTimes::read_line( std::string_view line ) {
		const std::string_view sound = next_word( line );
		if( sound.empty( ) || sound.front( ) == '#' )
			return true;

		line_t      read{ subtitle_key( std::string{ sound } ), m_words.size( ), 0 };
		std::size_t before = 0;

		for( std::string_view word = next_word( line ); !word.empty( ); word = next_word( line ) ) {
			constexpr std::uint64_t most = ( std::numeric_limits< std::uint16_t >::max )( );

			const std::size_t dash = word.find( '-' );
			std::uint64_t     start{ };
			std::uint64_t     end{ };

			if( dash == std::string_view::npos || !parse_digits( word.substr( 0, dash ), most, start ) ||
			    !parse_digits( word.substr( dash + 1 ), most, end ) )
				return false;

			// the words are spoken one after the other.
			if( start < before || end < start )
				return false;

			m_words.push_back( { static_cast< std::uint16_t >( start ), static_cast< std::uint16_t >( end ) } );
			before = static_cast< std::size_t >( end );
			++read.m_count;
		}

		if( read.m_count == 0 )
			return false;

		m_lines.push_back( read );
		return true;
	}

	void WordTimes::clear( ) noexcept {
		m_lines.clear( );
		m_words.clear( );
	}

	line_times_t WordTimes::find( std::uint32_t key ) const noexcept {
		const auto found = std::lower_bound( m_lines.begin( ), m_lines.end( ), key,
		                                     []( const line_t& line, std::uint32_t wanted ) { return line.m_key < wanted; } );

		if( found == m_lines.end( ) || found->m_key != key )
			return { };

		return { m_words.data( ) + found->m_first, found->m_count };
	}
}
