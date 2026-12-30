#pragma once

#include "ffmpeg_linux.h"
#include "film.h"
#include "menu_sound.h"
#include "question.h"

#include <cstdint>
#include <string>
#include <vector>

// the film's sound, on the player's default device, through the SDL2 that the game uses. without one the film plays
// silently.
namespace p2sr::splash {
	class Sound {
	public:
		~Sound( );
		Sound( )                         = default;
		Sound( const Sound& )            = delete;
		Sound& operator=( const Sound& ) = delete;

		// volume: 0 to 1. steam: its folder, or empty.
		void open( const Ffmpeg& ffmpeg, const std::string& path, const std::string& steam, float volume,
		           const menu_sounds_t& menu );

		// queues the sound of the stretch that starts with first, right behind the one before it.
		void add( const step_t& first );
		void start( );

		// holds it where it is, until the next start( ).
		void pause( );

		// one of the menu's, over the film's.
		void play( question_sound_t sound );

		// whether anything queued is still to be heard.
		bool playing( ) const;

	private:
		// SDL_AudioSpec.
		struct audio_t {
			int           m_rate;
			std::uint16_t m_format;
			std::uint8_t  m_channels;
			std::uint8_t  m_silence;
			std::uint16_t m_samples;
			std::uint16_t m_padding;
			std::uint32_t m_size;
			void*         m_callback;
			void*         m_context;
		};

		struct sdl_t {
			int ( *m_start )( std::uint32_t parts );
			void ( *m_quit )( );
			std::uint32_t ( *m_open )( const char* device, int recording, const audio_t* wanted, audio_t* got, int changes );
			void ( *m_close )( std::uint32_t device );
			void ( *m_pause )( std::uint32_t device, int paused );
			int ( *m_queue )( std::uint32_t device, const void* data, std::uint32_t size );
			std::uint32_t ( *m_queued )( std::uint32_t device );
			void ( *m_clear )( std::uint32_t device );
		};

		bool          load_sdl( const std::string& steam );
		std::uint32_t open_device( int rate ) const;
		void          add_piece( const piece_t& piece );

		sdl_t                       m_sdl{ };
		std::vector< std::int16_t > m_samples;
		std::uint32_t               m_device{ };  // 0 without a sound

		// the menu's.
		std::vector< std::int16_t > m_focus;
		std::vector< std::int16_t > m_accept;
		std::uint32_t               m_menu_device{ };
	};
}
