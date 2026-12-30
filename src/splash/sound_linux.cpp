#include "sound_linux.h"

#include "library_functions_linux.h"
#include "media_reader_linux.h"
#include "runtime_library_linux.h"
#include "ui_sounds.h"

#include <algorithm>
#include <cstdlib>

namespace p2sr::splash {
	namespace {
		using os::find_function;

		constexpr int           channels{ 2 };
		constexpr std::uint32_t audio_part{ 0x10 };        // SDL_INIT_AUDIO
		constexpr std::uint16_t signed_16_bits{ 0x8010 };  // AUDIO_S16LSB
		constexpr std::uint16_t samples_at_once{ 1024 };
	}

	Sound::~Sound( ) {
		for( const std::uint32_t device : { m_device, m_menu_device } ) {
			if( device )
				m_sdl.m_close( device );
		}

		if( m_sdl.m_quit )
			m_sdl.m_quit( );
	}

	void Sound::open( const Ffmpeg& ffmpeg, const std::string& path, const std::string& steam, float volume,
	                  const menu_sounds_t& menu ) {
		if( volume <= 0.0f && menu.m_volume <= 0.0f )
			return;

		if( !load_sdl( steam ) )
			return;

		m_focus  = read_menu_sound( menu, ui_sound_file( ui_sound_t::hover ) );
		m_accept = read_menu_sound( menu, ui_sound_file( ui_sound_t::click ) );
		if( !m_accept.empty( ) )
			m_menu_device = open_device( menu_samples_per_second );

		if( volume > 0.0f )
			m_samples = read_sound( ffmpeg, path );

		if( m_samples.empty( ) )
			return;

		for( std::int16_t& sample : m_samples )
			sample = static_cast< std::int16_t >( static_cast< float >( sample ) * volume );

		m_device = open_device( samples_per_second );
	}

	// SDL turns it into what the device takes.
	std::uint32_t Sound::open_device( int rate ) const {
		audio_t wanted{ };
		wanted.m_rate     = rate;
		wanted.m_format   = signed_16_bits;
		wanted.m_channels = channels;
		wanted.m_samples  = samples_at_once;

		return m_sdl.m_open( nullptr, 0, &wanted, nullptr, 0 );
	}

	bool Sound::load_sdl( const std::string& steam ) {
		void* const library = runtime_library( steam, os::sdl_library );

		// SDL would take the signals that end a program.
		setenv( "SDL_NO_SIGNAL_HANDLERS", "1", 1 );

		return find_function( library, "SDL_InitSubSystem", m_sdl.m_start ) &&
		       find_function( library, "SDL_OpenAudioDevice", m_sdl.m_open ) &&
		       find_function( library, "SDL_CloseAudioDevice", m_sdl.m_close ) &&
		       find_function( library, "SDL_PauseAudioDevice", m_sdl.m_pause ) &&
		       find_function( library, "SDL_QueueAudio", m_sdl.m_queue ) &&
		       find_function( library, "SDL_GetQueuedAudioSize", m_sdl.m_queued ) &&
		       find_function( library, "SDL_ClearQueuedAudio", m_sdl.m_clear ) &&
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

	void Sound::pause( ) {
		if( m_device )
			m_sdl.m_pause( m_device, 1 );
	}

	// it cuts the one before off.
	void Sound::play( question_sound_t sound ) {
		const std::vector< std::int16_t >& samples = sound == question_sound_t::accept ? m_accept : m_focus;
		if( sound == question_sound_t::none || samples.empty( ) || !m_menu_device )
			return;

		m_sdl.m_clear( m_menu_device );
		m_sdl.m_queue( m_menu_device, samples.data( ), static_cast< std::uint32_t >( samples.size( ) * sizeof( std::int16_t ) ) );
		m_sdl.m_pause( m_menu_device, 0 );
	}

	bool Sound::playing( ) const {
		return m_device && m_sdl.m_queued( m_device ) != 0;
	}
}
