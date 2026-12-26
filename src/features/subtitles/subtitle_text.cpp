#include "subtitle_text.h"

#include "text.h"

#include <array>
#include <cstdio>
#include <cstring>

namespace p2sr::subtitles {
	namespace {
		// who the game's subtitles name before a line. tools/subtitle_times/game_lines.py has the same ones, as the times
		// it finds are for the words that are left.
		constexpr std::array speakers{ "GLaDOS", "Wheatley",  "Defective Turret", "Core 1",  "Core 2",
			                           "Core 3", "Announcer", "Cave Johnson",     "Caroline" };

		constexpr std::string_view colour_tag{ "clr:" };

		// "255,190,118" as "#ffbe76"; empty when it isn't three numbers.
		std::string colour_of( std::string_view numbers ) {
			std::array< std::uint64_t, 3 > parts{ };

			for( std::uint64_t& part : parts ) {
				const std::size_t comma = numbers.find( ',' );
				if( !parse_digits( numbers.substr( 0, comma ), 255, part ) )
					return { };

				numbers.remove_prefix( comma == std::string_view::npos ? numbers.size( ) : comma + 1 );
			}

			char colour[ 8 ];
			std::snprintf( colour, sizeof( colour ), "#%02x%02x%02x", static_cast< unsigned >( parts[ 0 ] ),
			               static_cast< unsigned >( parts[ 1 ] ), static_cast< unsigned >( parts[ 2 ] ) );
			return colour;
		}

		// the text without its tags, each written line break as a space. the first colour goes into colour.
		std::string without_tags( std::string_view text, std::string& colour ) {
			std::string plain;

			for( std::size_t at = 0; at < text.size( ); ++at ) {
				const std::size_t end = text[ at ] == '<' ? text.find( '>', at ) : std::string_view::npos;
				if( end != std::string_view::npos ) {
					const std::string_view tag = text.substr( at + 1, end - at - 1 );
					if( colour.empty( ) && starts_with( tag, colour_tag ) )
						colour = colour_of( tag.substr( colour_tag.size( ) ) );

					at = end;
				}
				else if( text.substr( at, 2 ) == "\\n" ) {
					plain += ' ';
					++at;
				}
				else
					plain += text[ at ];
			}

			return plain;
		}

		// what a compiled subtitle file starts with, and where it says each text is.
		struct header_t {
			char         m_magic[ 4 ];
			std::int32_t m_version;
			std::int32_t m_block_count;
			std::int32_t m_block_size;
			std::int32_t m_text_count;
			std::int32_t m_first_block;  // in bytes from the file's start
		};

		struct entry_t {
			std::uint32_t m_key;
			std::int32_t  m_block;
			std::uint16_t m_offset;  // in bytes from the block's start
			std::uint16_t m_size;    // in bytes, the zero at its end included
		};

		static_assert( sizeof( header_t ) == 24 && sizeof( entry_t ) == 12, "the file's layout" );

		constexpr char         file_magic[]{ 'V', 'C', 'C', 'D' };
		constexpr std::int32_t file_version{ 1 };

		// UTF-16 up to its zero, as UTF-8.
		std::string from_utf16( std::string_view bytes ) {
			std::string text;
			char16_t    first{ };  // of a pair

			for( std::size_t at = 0; at + sizeof( char16_t ) <= bytes.size( ); at += sizeof( char16_t ) ) {
				char16_t unit{ };
				std::memcpy( &unit, bytes.data( ) + at, sizeof( unit ) );
				if( !unit )
					break;

				if( unit >= 0xd800 && unit < 0xdc00 )
					first = unit;
				else if( unit >= 0xdc00 && unit < 0xe000 )
					append_utf8( text, 0x10000 + ( ( first & 0x3ffu ) << 10 ) + ( unit & 0x3ffu ) );
				else
					append_utf8( text, unit );
			}

			return text;
		}
	}

	subtitle_t parse_subtitle( std::string_view text ) {
		subtitle_t        subtitle;
		const std::string plain = without_tags( text, subtitle.m_colour );
		std::string_view  rest  = trimmed( plain );

		for( const std::string_view speaker : speakers ) {
			if( starts_with( rest, speaker ) && rest.substr( speaker.size( ), 1 ) == ":" ) {
				subtitle.m_speaker = speaker;
				rest.remove_prefix( speaker.size( ) + 1 );
				break;
			}
		}

		for( std::string_view word = next_word( rest ); !word.empty( ); word = next_word( rest ) )
			subtitle.m_words.emplace_back( word );

		return subtitle;
	}

	bool SubtitleTexts::add( const std::string& file ) {
		header_t header{ };
		if( file.size( ) < sizeof( header ) )
			return false;

		std::memcpy( &header, file.data( ), sizeof( header ) );
		if( std::memcmp( header.m_magic, file_magic, sizeof( file_magic ) ) != 0 || header.m_version != file_version ||
		    header.m_text_count < 0 || header.m_block_size < 0 || header.m_first_block < 0 )
			return false;

		const auto count = static_cast< std::size_t >( header.m_text_count );
		if( count > ( file.size( ) - sizeof( header ) ) / sizeof( entry_t ) )
			return false;

		for( std::size_t index = 0; index < count; ++index ) {
			entry_t entry{ };
			std::memcpy( &entry, file.data( ) + sizeof( header ) + index * sizeof( entry ), sizeof( entry ) );

			// a text outside the file is left out.
			const std::int64_t start = std::int64_t{ header.m_first_block } +
			                           std::int64_t{ entry.m_block } * header.m_block_size + entry.m_offset;
			if( entry.m_block < 0 || start + entry.m_size > static_cast< std::int64_t >( file.size( ) ) )
				continue;

			const std::string_view bytes{ file.data( ) + start, entry.m_size };
			m_texts.insert_or_assign( entry.m_key, from_utf16( bytes ) );
		}

		return true;
	}

	const std::string* SubtitleTexts::find( std::uint32_t key ) const noexcept {
		const auto found = m_texts.find( key );
		return found == m_texts.end( ) ? nullptr : &found->second;
	}
}
