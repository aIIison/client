#include "sound_linux.h"

#include "library_functions_linux.h"
#include "media_reader_linux.h"

#include <dlfcn.h>

#include <algorithm>
#include <cstdlib>

namespace p2sr::splash {
	namespace {
		using os::find_function;

		constexpr int           channels{ 2 };
		constexpr std::uint32_t audio_part{ 0x10 };        // SDL_INIT_AUDIO
		constexpr std::uint16_t signed_16_bits{ 0x8010 };  // AUDIO_S16LSB
		constexpr std::uint16_t samples_at_once{ 1024 };

		// where Steam's own runtime has it, below Steam's folder, for a system without one.
		constexpr const char* steam_libraries{ "/steamapps/common/SteamLinuxRuntime/steam-runtime/usr/lib/i386-linux-gnu/" };
	}

	Sound::~Sound( ) {
		if( m_device )
			m_sdl.m_close( m_device );

		if( m_sdl.m_quit )
			m_sdl.m_quit( );
	}

	void Sound::open( const Ffmpeg& ffmpeg, const std::string& path, const std::string& steam, float volume ) {
		if( volume <= 0.0f )
			return;

		m_samples = read_sound( ffmpeg, path );
		if( m_samples.empty( ) || !load_sdl( steam ) )
			return;

		for( std::int16_t& sample : m_samples )
			sample = static_cast< std::int16_t >( static_cast< float >( sample ) * volume );

		audio_t wanted{ };
		wanted.m_rate     = samples_per_second;
		wanted.m_format   = signed_16_bits;
		wanted.m_channels = channels;
		wanted.m_samples  = samples_at_once;

		// SDL turns it into what the device takes.
		m_device = m_sdl.m_open( nullptr, 0, &wanted, nullptr, 0 );
	}

	bool Sound::load_sdl( const std::string& steam ) {
		void* library = dlopen( os::sdl_library, RTLD_NOW );
		if( !library )
			library = dlopen( ( steam + steam_libraries + os::sdl_library ).c_str( ), RTLD_NOW );

		// SDL would take the signals that end a program.
		setenv( "SDL_NO_SIGNAL_HANDLERS", "1", 1 );

		return find_function( library, "SDL_InitSubSystem", m_sdl.m_start ) &&
		       find_function( library, "SDL_OpenAudioDevice", m_sdl.m_open ) &&
		       find_function( library, "SDL_CloseAudioDevice", m_sdl.m_close ) &&
		       find_function( library, "SDL_PauseAudioDevice", m_sdl.m_pause ) &&
		       find_function( library, "SDL_QueueAudio", m_sdl.m_queue ) &&
		       find_function( library, "SDL_GetQueuedAudioSize", m_sdl.m_queued ) &&
		       find_function( library, "SDL_Quit", m_sdl.m_quit ) && m_sdl.m_start( audio_part ) == 0;
	}

	void Sound::add( const step_t& first ) {
		add_piece( sound_of( first ) );

		if( first.m_part == part_t::hit )
			add_piece( last_sound( static_cast< std::int32_t >( m_samples.size( ) / channels ) ) );
	}

	void Sound::add_piece( const piece_t& piece ) {
		const auto first = static_cast< std::size_t >( piece.m_start ) * channels;
		if( !m_device || piece.m_length <= 0 || first >= m_samples.size( ) )
			return;

		const auto        wanted = static_cast< std::size_t >( piece.m_length ) * channels;
		const std::size_t count  = std::min( wanted, m_samples.size( ) - first );
		m_sdl.m_queue( m_device, &m_samples[ first ], static_cast< std::uint32_t >( count * sizeof( std::int16_t ) ) );
	}

	void Sound::start( ) {
		if( m_device )
			m_sdl.m_pause( m_device, 0 );
	}

	bool Sound::playing( ) const {
		return m_device && m_sdl.m_queued( m_device ) != 0;
	}
}
