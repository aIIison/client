#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

// the texts of the game's own subtitles, read from the player's game, and one of them taken apart into its words.
namespace p2sr::subtitles {
	// a subtitle as it is shown.
	struct subtitle_t {
		std::string                m_speaker;  // "GLaDOS"; empty when the text doesn't name one
		std::string                m_colour;   // "#rrggbb", as the text asks for; empty for none
		std::vector< std::string > m_words;
	};

	// takes a subtitle's text apart. its tags, such as "<clr:255,190,118>", and the speaker's name aren't words.
	subtitle_t parse_subtitle( std::string_view text );

	class SubtitleTexts {
	public:
		// adds the texts of a compiled subtitle file (resource/subtitles_<language>.dat), in place of the ones it has
		// under the same key. false when it isn't one.
		bool add( const std::string& file );

		void clear( ) noexcept {
			m_texts.clear( );
		}

		// null when there is none under that key (subtitle_key).
		const std::string* find( std::uint32_t key ) const noexcept;

		std::size_t size( ) const noexcept {
			return m_texts.size( );
		}

	private:
		std::unordered_map< std::uint32_t, std::string > m_texts;  // UTF-8
	};
}
