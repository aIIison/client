#pragma once

#include "hud/hud.h"
#include "spoken_line.h"
#include "ui.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>

// the subtitles on the HUD: each line in its speaker's colour, whose words fill as they are said. a HUD element like
// the others, so the practice layout places it; the registry holds it hidden while nobody speaks.
namespace p2sr::subtitles {
	// more than this many talking at once is noise.
	inline constexpr std::size_t max_lines{ 3 };

	// a line to show. m_at counts only when it has times.
	struct line_view_t {
		std::uint32_t     m_number;  // another line has another number
		const SpokenLine* m_line;
		position_t        m_at;
	};

	class SubtitleHud {
	public:
		static constexpr const char* element_id{ "subtitles" };
		static constexpr const char* document{ "screens/hud/subtitles.rml" };

		SubtitleHud( ) = default;
		~SubtitleHud( );
		SubtitleHud( const SubtitleHud& )            = delete;
		SubtitleHud& operator=( const SubtitleHud& ) = delete;

		bool install( Ui& ui, hud::HudRegistry& registry );
		void remove( );

		// whether the layout shows the element, once there is a line.
		bool wanted( ) const noexcept;

		// every frame while somebody speaks, and once with none after that. it allocates nothing but for a new line's
		// text, and the UI hears of it only when a word moved on.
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

		bool same_pages( const line_view_t* lines, std::size_t count ) const noexcept;
		void write_pages( const line_view_t* lines, std::size_t count );
		void write_line( std::size_t index, const line_view_t& view );

		// on the pages that show, only the word that is being said moves.
		void move_words( const line_view_t* lines );
		void show_sample( bool on );

		Ui*               m_ui{ };
		hud::HudRegistry* m_registry{ };
		ui_model_t        m_model{ invalid_model };

		bool m_live{ };    // somebody speaks
		bool m_sample{ };  // an example shows while nobody does (the HUD editor)

		std::array< shown_t, max_lines >                     m_shown{ };
		std::array< line_row_t, max_lines >                  m_lines{ };
		std::array< word_row_t, max_lines * max_page_words > m_words{ };
		std::size_t                                          m_line_count{ };
		std::size_t                                          m_word_count{ };
	};
}
