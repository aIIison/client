#pragma once

#include "subtitle_text.h"
#include "word_times.h"

#include <cstddef>
#include <cstdint>
#include <vector>

// a subtitle that is being spoken: which of its words, and how far into it, at a time since the line's start.
namespace p2sr::subtitles {
	// the longest text shown at once, in characters and in words. most lines fit whole; a longer one goes on in pages,
	// each ending where a sentence does if one ends late enough in it.
	inline constexpr std::size_t max_page_characters{ 200 };
	inline constexpr std::size_t max_page_words{ 48 };

	struct position_t {
		std::size_t  m_page;     // which of the pages
		std::size_t  m_first;    // that page's first word and how many it has
		std::size_t  m_count;
		std::int32_t m_word;     // of the page: the word being spoken, or the last one that was. those before it are said
		std::int32_t m_percent;  // how much of that word is said
	};

	class SpokenLine {
	public:
		// a line without times, or whose text has another number of words than its times, is only shown whole.
		SpokenLine( subtitle_t subtitle, line_times_t times );

		const subtitle_t& subtitle( ) const noexcept {
			return m_subtitle;
		}

		bool timed( ) const noexcept {
			return m_times.m_count > 0;
		}

		// how long the last word is over, in seconds from the line's start; 0 without times.
		float end( ) const noexcept;

		// for a timed line only. the next page comes as soon as the last word of the one before is said.
		position_t at( float seconds ) const noexcept;

	private:
		void split_pages( );

		subtitle_t                 m_subtitle;
		line_times_t               m_times;
		std::vector< std::size_t > m_pages;  // each page's first word
	};
}
