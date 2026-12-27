#pragma once

#include "film.h"
#include "windows_headers.h"

#include <xaudio2.h>

#include <cstdint>
#include <future>
#include <string>
#include <vector>

// the film's sound, on the player's default device. without one the film plays silently.
namespace p2sr::splash {
	class Sound {
	public:
		~Sound( );
		Sound( )                         = default;
		Sound( const Sound& )            = delete;
		Sound& operator=( const Sound& ) = delete;

		// starts reading it, on a thread of its own. volume: 0 to 1.
		void open( const std::wstring& path, float volume );

		// waits until it is read. before the first add( ).
		void finish_opening( );

		// queues the sound of the stretch that starts with first, right behind the one before it.
		void add( const step_t& first );
		void start( );

		// whether anything queued is still to be heard.
		bool playing( ) const;

	private:
		void read( const std::wstring& path, float volume );
		void add_piece( const piece_t& piece );

		std::future< void >         m_reading;
		std::vector< std::int16_t > m_samples;  // the queued pieces stay in here
		com_ptr< IXAudio2 >         m_engine;
		IXAudio2MasteringVoice*     m_output{ };
		IXAudio2SourceVoice*        m_voice{ };
	};
}
