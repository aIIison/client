#include "subtitle_hud.h"

#include "text.h"

#include <cstddef>
#include <iterator>

namespace p2sr::subtitles {
	namespace {
		// for a subtitle that names no colour of its own.
		constexpr const char* plain_colour{ "#FFFFFF" };

		// what the HUD editor shows while nobody speaks: a line of ours, half said.
		constexpr word_time_t sample_times[]{ { 0, 20 }, { 20, 40 }, { 40, 80 }, { 80, 120 }, { 120, 150 }, { 150, 180 } };
		constexpr float       sample_time{ 0.6f };

		subtitle_t sample_subtitle( ) {
			return { "", "#6DBEFF", { "Each", "word", "fills", "as", "it's", "said." } };
		}
	}

	SubtitleHud::SubtitleHud( ) : HudElement{ "subtitles", "Karaoke subtitles" } {
		// low in the middle, where a film has them, clear of the elements in the corners.
		place( hud::anchor_t::bottom, 0.0f, -0.16f );
		practice_only( );

		const ui_field_t line_fields[]{
		    { "colour", ui_value_t::text, offsetof( line_row_t, m_colour ), sizeof( line_row_t::m_colour ) },
		    { "text", ui_value_t::text, offsetof( line_row_t, m_text ), sizeof( line_row_t::m_text ) },
		    { "timed", ui_value_t::toggle, offsetof( line_row_t, m_timed ), 0 },
		    { "word", ui_value_t::integer, offsetof( line_row_t, m_word ), 0 },
		    { "percent", ui_value_t::integer, offsetof( line_row_t, m_percent ), 0 },
		    { "turned", ui_value_t::toggle, offsetof( line_row_t, m_turned ), 0 },
		};
		rows( "lines", line_fields, m_lines, m_line_count );

		const ui_field_t word_fields[]{
		    { "text", ui_value_t::text, offsetof( word_row_t, m_text ), sizeof( word_row_t::m_text ) },
		    { "line", ui_value_t::integer, offsetof( word_row_t, m_line ), 0 },
		    { "place", ui_value_t::integer, offsetof( word_row_t, m_place ), 0 },
		};
		rows( "words", word_fields, m_words, m_word_count );
	}

	void SubtitleHud::show( const line_view_t* lines, std::size_t count ) {
		const bool was_speaking = m_speaking;
		m_speaking              = count > 0;

		if( !m_speaking )
			return;

		if( was_speaking && same_pages( lines, count ) )
			move_words( lines );
		else
			write_pages( lines, count );
	}

	void SubtitleHud::update( const hud::hud_frame_t& frame ) {
		if( !frame.m_editing || !fresh( ) || m_speaking )
			return;

		// the editor's.
		const SpokenLine line{ sample_subtitle( ), { sample_times, std::size( sample_times ) } };
		line_view_t      view{ };
		view.m_line = &line;
		view.m_at   = line.at( sample_time );
		write_pages( &view, 1 );
	}

	bool SubtitleHud::same_pages( const line_view_t* lines, std::size_t count ) const noexcept {
		if( count != m_line_count )
			return false;

		for( std::size_t index = 0; index < count; ++index ) {
			const shown_t& shown = m_shown[ index ];
			if( shown.m_number != lines[ index ].m_number || shown.m_page != lines[ index ].m_at.m_page )
				return false;
		}

		return true;
	}

	void SubtitleHud::write_pages( const line_view_t* lines, std::size_t count ) {
		m_line_count = count;
		m_word_count = 0;

		for( std::size_t index = 0; index < count; ++index )
			write_line( index, lines[ index ] );
	}

	void SubtitleHud::move_words( const line_view_t* lines ) {
		for( std::size_t index = 0; index < m_line_count; ++index ) {
			m_lines[ index ].m_word    = lines[ index ].m_at.m_word;
			m_lines[ index ].m_percent = lines[ index ].m_at.m_percent;
		}
	}

	void SubtitleHud::write_line( std::size_t index, const line_view_t& view ) {
		const subtitle_t& subtitle = view.m_line->subtitle( );
		line_row_t&       row      = m_lines[ index ];
		shown_t&          shown    = m_shown[ index ];

		// a line that only moved to another row, as the one above it ended, doesn't fade in again.
		if( shown.m_number != view.m_number || shown.m_page != view.m_at.m_page )
			row.m_turned = !row.m_turned;

		shown = { view.m_number, view.m_at.m_page };

		copy_text( row.m_colour, subtitle.m_colour.empty( ) ? plain_colour : subtitle.m_colour.c_str( ) );
		row.m_timed   = view.m_line->timed( );
		row.m_word    = view.m_at.m_word;
		row.m_percent = view.m_at.m_percent;

		if( row.m_timed ) {
			for( std::size_t place = 0; place < view.m_at.m_count; ++place ) {
				word_row_t& word = m_words[ m_word_count++ ];
				copy_text( word.m_text, subtitle.m_words[ view.m_at.m_first + place ] );
				word.m_line  = static_cast< std::int32_t >( index );
				word.m_place = static_cast< std::int32_t >( place );
			}

			return;
		}

		// without times: the whole text, as much of it as fits.
		std::string text;
		for( const std::string& word : subtitle.m_words )
			text += ( text.empty( ) ? "" : " " ) + word;

		copy_text( row.m_text, text );
	}

	std::string SubtitleHud::shown_text( ) const {
		std::string text;

		for( std::size_t index = 0; m_speaking && index < m_line_count; ++index ) {
			const line_row_t& line = m_lines[ index ];
			text += index > 0 ? " | " : "";

			if( !line.m_timed ) {
				text += line.m_text;
				continue;
			}

			for( std::size_t word = 0; word < m_word_count; ++word ) {
				if( m_words[ word ].m_line == static_cast< std::int32_t >( index ) && m_words[ word ].m_place <= line.m_word )
					text += std::string{ m_words[ word ].m_text } + " ";
			}

			text += std::to_string( line.m_percent ) + "%";
		}

		return text;
	}
}
