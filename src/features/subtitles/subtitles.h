#pragma once

#include "bridge/captions.h"
#include "events.h"
#include "feature.h"
#include "spoken_line.h"

#include <cstdint>
#include <deque>
#include <string>
#include <vector>

// karaoke subtitles: every voice line with a subtitle shows on the HUD and fills word by word as it is spoken, so a
// cue in the dialogue can be done by eye. the server says when a line starts and the game's ticks say how far it is,
// so it works without sound, and through a pause, another timescale and a savestate load.
namespace p2sr::subtitles {
	class Subtitles : public Feature< Subtitles > {
	public:
		Subtitles( );

		void        install( ) override;
		void        remove( ) override;
		void        set_enabled( bool enabled ) override;
		std::string status( ) const override;
		void        report( Report& report ) const override;

		// a sound with a subtitle starts. true while lines show here, so the game's own subtitles stay away.
		bool on_caption( const caption_t& caption );

	protected:
		// -- where the texts are; the tests have their own --

		// the Portal 2 folder, and the language the game shows its subtitles in. both are known once its engine is
		// there.
		virtual std::string game_root( ) const;
		virtual std::string language( ) const;

		// the shipped times.
		virtual std::string times_file( ) const;

	private:
		struct line_t {
			std::uint32_t m_key;
			std::uint32_t m_number;  // counts the lines, so the HUD knows a new one
			std::int32_t  m_start;   // the game's tick
			float         m_length;  // seconds until it goes
			SpokenLine    m_spoken;

			// not over at that tick, nor still to come.
			bool speaking( std::int32_t tick, float interval ) const noexcept;
		};

		// the lines kept: those on screen, and the last ones that ended, for a savestate load that goes back into one.
		static constexpr std::size_t kept_lines{ 8 };

		void on_map( const map_loaded_event_t& event );
		void on_frame( const frame_event_t& event );
		void read_texts( );
		void start_waiting( std::int32_t tick, float interval );
		void show( std::int32_t tick, float interval );

		// what is read from the game and shipped, and the language it was read in. off, none of it is kept.
		SubtitleTexts m_texts;
		WordTimes     m_times;
		std::string   m_language;

		std::vector< caption_t > m_waiting;  // since the last frame
		std::deque< line_t >     m_lines;    // oldest first
		std::uint32_t            m_count{ };
	};
}
