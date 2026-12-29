#pragma once

#include "hud/hud_element.h"
#include "spoken_line.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>

// the subtitles on the HUD: each line in its speaker's colour, whose words fill as they are said.
namespace p2sr::subtitles {
	// more than this many talking at once is noise.
	inline constexpr std::size_t max_lines{ 3 };

	// a line to show. m_at counts only when it has times.
	struct line_view_t {
		std::uint32_t     m_number;  // another line has another number
		const SpokenLine* m_line;
		position_t        m_at;
	};

	class SubtitleHud : public hud::HudElement< SubtitleHud > {
	public:
		SubtitleHud( );

		// every frame while somebody speaks, and once with none after that. it allocates nothing but for a new line's
		// text.
		void show( const line_view_t* lines, std::size_t count );

		// what is on screen, for the tests: each line up to the word being said and how much of that one is, such as
		// "one two 50%", or its whole text without times; " | " between two lines.
		std::string shown_text( ) const;

	private:
		// a word on screen, and the line it is in.
		struct word_row_t {
			char         m_text[ 64 ];
			std::int32_t m_line;
			std::int32_t m_place;
		};

		struct line_row_t {
			char         m_colour[ 8 ];
			char         m_text[ 1024 ];  // of a line without times, whose words don't fill
			bool         m_timed;
			std::int32_t m_word;
			std::int32_t m_percent;
			bool         m_turned;  // flips with every new page, which fades it in
		};

		// what a row of lines showed last.
		struct shown_t {
			std::uint32_t m_number;
			std::size_t   m_page;
		};

		// the last line stays as it is while the element fades out.
		bool held( const hud::hud_frame_t& ) const override {
			return !m_speaking;
		}

		void update( const hud::hud_frame_t& frame ) override;

		bool same_pages( const line_view_t* lines, std::size_t count ) const noexcept;
		void write_pages( const line_view_t* lines, std::size_t count );
		void write_line( std::size_t index, const line_view_t& view );

		// on the pages that show, only the word that is being said moves.
		void move_words( const line_view_t* lines );

		bool m_speaking{ };  // somebody does

		std::array< shown_t, max_lines >                     m_shown{ };
		std::array< line_row_t, max_lines >                  m_lines{ };
		std::array< word_row_t, max_lines * max_page_words > m_words{ };
		std::size_t                                          m_line_count{ };
		std::size_t                                          m_word_count{ };
	};
}
