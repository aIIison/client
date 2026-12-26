#pragma once

#include "bridge/caption.h"
#include "events.h"
#include "spoken_line.h"
#include "subtitle_hud.h"

#include <cstdint>
#include <deque>
#include <string>
#include <vector>

// karaoke subtitles: every voice line with a subtitle shows on the HUD and fills word by word as it is spoken, so a
// cue in the dialogue can be done by eye. the server says when a line starts and the game's ticks say how far it is,
// so it works without sound, and through a pause, another timescale and a savestate load.
namespace p2sr::subtitles {
	struct subtitle_sources_t {
		Events*      m_events;
		SubtitleHud* m_hud;
		std::string  m_times_file;  // the shipped times

		// the Portal 2 folder, whose subtitles are read; and the language the game shows them in
		// (EngineBridge::subtitle_language). both are known once the game's engine is there.
		std::string ( *m_game_root )( );
		void ( *m_language )( void* context, char* out, std::size_t size );
		void* m_context;
	};

	class Subtitles {
	public:
		Subtitles( ) = default;
		~Subtitles( );
		Subtitles( const Subtitles& )            = delete;
		Subtitles& operator=( const Subtitles& ) = delete;

		// false when there is no room for a listener.
		bool install( const subtitle_sources_t& sources );
		void remove( );

		// off, a frame costs one branch and the texts aren't kept.
		void set_enabled( bool enabled );

		// a sound with a subtitle starts. true while lines show here, so the game's own subtitles stay away.
		bool on_caption( const caption_t& caption );

		// what p2sr_status says: what was read, or why there is nothing.
		void status( char* buffer, std::size_t size ) const;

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

		subtitle_sources_t m_sources{ };
		bool               m_enabled{ };

		// what is read from the game and shipped, and the language it was read in.
		SubtitleTexts m_texts;
		WordTimes     m_times;
		std::string   m_language;

		std::vector< caption_t > m_waiting;  // since the last frame
		std::deque< line_t >     m_lines;    // oldest first
		std::uint32_t            m_count{ };
	};
}
