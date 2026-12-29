#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// when each word of the game's English voice lines is spoken. the game doesn't know, so a tool worked it out once
// (tools/subtitle_times) and ui/screens/hud/subtitle_times.txt ships what it found: a line a voice line, its sound and then
// "start-end" for each word, in hundredths of a second from where the line starts.
namespace p2sr::subtitles {
	struct word_time_t {
		std::uint16_t m_start;
		std::uint16_t m_end;
	};

	// a line's words in the order they are spoken; none for a line without times.
	struct line_times_t {
		const word_time_t* m_words{ };
		std::size_t        m_count{ };
	};

	// the number the game knows a subtitle by: a hash of its sound's name, whose case doesn't matter.
	std::uint32_t subtitle_key( std::string sound );

	class WordTimes {
	public:
		// takes the file's text. false when a line of it isn't what it should be; nothing is kept then.
		bool read( const std::string& text );
		void clear( ) noexcept;

		// the times stay where they are until the next read or clear.
		line_times_t find( std::uint32_t key ) const noexcept;

		std::size_t size( ) const noexcept {
			return m_lines.size( );
		}

	private:
		struct line_t {
			std::uint32_t m_key;
			std::size_t   m_first;  // its first word in m_words
			std::size_t   m_count;
		};

		bool read_line( std::string_view line );

		std::vector< line_t >      m_lines;  // by key
		std::vector< word_time_t > m_words;
	};
}
