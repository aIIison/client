#include "spoken_line.h"

#include <algorithm>
#include <utility>

namespace p2sr::subtitles {
	namespace {
		constexpr float times_per_second{ 100.0f };

		// a sentence's end, its closing quote included.
		bool ends_sentence( const std::string& word ) noexcept {
			const std::size_t last = word.find_last_not_of( "\"'" );
			return last != std::string::npos && ( word[ last ] == '.' || word[ last ] == '!' || word[ last ] == '?' );
		}

		// how much of a word is said, in percent.
		std::int32_t said( const word_time_t& word, float time ) noexcept {
			if( time >= word.m_end )
				return 100;

			const float share = ( time - word.m_start ) / static_cast< float >( word.m_end - word.m_start );
			return static_cast< std::int32_t >( std::max( share, 0.0f ) * 100.0f );
		}
	}

	SpokenLine::SpokenLine( subtitle_t subtitle, line_times_t times ) : m_subtitle{ std::move( subtitle ) } {
		if( times.m_count != m_subtitle.m_words.size( ) )
			return;

		m_times = times;
		split_pages( );
	}

	void SpokenLine::split_pages( ) {
		const std::vector< std::string >& words = m_subtitle.m_words;

		for( std::size_t first = 0; first < words.size( ); ) {
			m_pages.push_back( first );

			// as many words as fit, and the last sentence that ends past the page's middle.
			std::size_t characters = 0;
			std::size_t sentence   = 0;
			std::size_t next       = first;

			while( next < words.size( ) && next - first < max_page_words ) {
				characters += words[ next ].size( ) + 1;
				if( characters > max_page_characters && next > first )
					break;

				if( ends_sentence( words[ next ] ) && characters > max_page_characters / 2 )
					sentence = next + 1;

				++next;
			}

			first = next < words.size( ) && sentence ? sentence : next;
		}
	}

	float SpokenLine::end( ) const noexcept {
		return timed( ) ? m_times.m_words[ m_times.m_count - 1 ].m_end / times_per_second : 0.0f;
	}

	position_t SpokenLine::at( float seconds ) const noexcept {
		const float              time  = seconds * times_per_second;
		const word_time_t* const begin = m_times.m_words;
		const word_time_t* const last  = begin + m_times.m_count;

		// the last word that has started; the first one before that.
		const word_time_t* const next =
		    std::upper_bound( begin, last, time, []( float at, const word_time_t& word ) { return at < word.m_start; } );
		std::size_t  word    = next == begin ? 0 : static_cast< std::size_t >( next - begin ) - 1;
		std::int32_t percent = said( begin[ word ], time );

		// a page whose words are all said makes room for the next one.
		const bool page_ends = std::binary_search( m_pages.begin( ), m_pages.end( ), word + 1 );
		if( page_ends && percent == 100 ) {
			++word;
			percent = 0;
		}

		const auto        after = std::upper_bound( m_pages.begin( ), m_pages.end( ), word );
		const std::size_t first = *( after - 1 );
		const std::size_t end   = after == m_pages.end( ) ? m_times.m_count : *after;

		position_t position{ };
		position.m_page    = static_cast< std::size_t >( after - m_pages.begin( ) ) - 1;
		position.m_first   = first;
		position.m_count   = end - first;
		position.m_word    = static_cast< std::int32_t >( word - first );
		position.m_percent = percent;
		return position;
	}
}
