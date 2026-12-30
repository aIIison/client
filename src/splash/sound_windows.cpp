#include "sound_windows.h"

#include "media_reader_windows.h"
#include "ui_sounds.h"

namespace p2sr::splash {
	namespace {
		constexpr WORD channels = 2;

		// 16 bits, left and right.
		WAVEFORMATEX format_of( int rate ) {
			WAVEFORMATEX format{ };
			format.wFormatTag      = WAVE_FORMAT_PCM;
			format.nChannels       = channels;
			format.nSamplesPerSec  = static_cast< DWORD >( rate );
			format.wBitsPerSample  = 16;
			format.nBlockAlign     = channels * sizeof( std::int16_t );
			format.nAvgBytesPerSec = format.nSamplesPerSec * format.nBlockAlign;

			return format;
		}
	}

	Sound::~Sound( ) {
		finish_opening( );

		if( m_menu_voice )
			m_menu_voice->DestroyVoice( );

		if( m_voice )
			m_voice->DestroyVoice( );

		if( m_output )
			m_output->DestroyVoice( );
	}

	void Sound::open( const std::wstring& path, float volume, const menu_sounds_t& menu ) {
		if( volume > 0.0f || menu.m_volume > 0.0f )
			m_reading = std::async( std::launch::async, &Sound::read, this, path, volume, menu );
	}

	void Sound::finish_opening( ) {
		if( m_reading.valid( ) )
			m_reading.get( );
	}

	void Sound::read( const std::wstring& path, float volume, const menu_sounds_t& menu ) {
		if( FAILED( XAudio2Create( &m_engine ) ) || FAILED( m_engine->CreateMasteringVoice( &m_output ) ) )
			return;

		read_menu( menu );

		if( volume > 0.0f )
			m_samples = read_sound( path );

		if( m_samples.empty( ) )
			return;

		const WAVEFORMATEX format = format_of( samples_per_second );
		if( SUCCEEDED( m_engine->CreateSourceVoice( &m_voice, &format ) ) )
			m_voice->SetVolume( volume );
	}

	void Sound::add( const step_t& first ) {
		add_piece( sound_of( first ) );

		if( first.m_part == part_t::hit )
			add_piece( last_sound( static_cast< std::int32_t >( m_samples.size( ) / channels ) ) );
	}

	void Sound::add_piece( const piece_t& piece ) {
		if( !m_voice || piece.m_length <= 0 )
			return;

		XAUDIO2_BUFFER buffer{ };
		buffer.pAudioData = reinterpret_cast< const BYTE* >( m_samples.data( ) );
		buffer.AudioBytes = static_cast< UINT32 >( m_samples.size( ) * sizeof( std::int16_t ) );
		buffer.PlayBegin  = static_cast< UINT32 >( piece.m_start );
		buffer.PlayLength = static_cast< UINT32 >( piece.m_length );
		m_voice->SubmitSourceBuffer( &buffer );
	}

	void Sound::start( ) {
		if( m_voice )
			m_voice->Start( );
	}

	void Sound::pause( ) {
		if( m_voice )
			m_voice->Stop( );
	}

	// -- the menu's sounds --

	void Sound::read_menu( const menu_sounds_t& menu ) {
		m_focus  = read_menu_sound( menu, ui_sound_file( ui_sound_t::hover ) );
		m_accept = read_menu_sound( menu, ui_sound_file( ui_sound_t::click ) );

		const WAVEFORMATEX format = format_of( menu_samples_per_second );
		if( !m_accept.empty( ) )
			m_engine->CreateSourceVoice( &m_menu_voice, &format );
	}

	void Sound::play( question_sound_t sound ) {
		const std::vector< std::int16_t >& samples = sound == question_sound_t::accept ? m_accept : m_focus;
		if( sound == question_sound_t::none || samples.empty( ) || !m_menu_voice )
			return;

		XAUDIO2_BUFFER buffer{ };
		buffer.pAudioData = reinterpret_cast< const BYTE* >( samples.data( ) );
		buffer.AudioBytes = static_cast< UINT32 >( samples.size( ) * sizeof( std::int16_t ) );

		// the next one cuts the one before off.
		m_menu_voice->Stop( );
		m_menu_voice->FlushSourceBuffers( );
		m_menu_voice->SubmitSourceBuffer( &buffer );
		m_menu_voice->Start( );
	}

	bool Sound::playing( ) const {
		if( !m_voice )
			return false;

		XAUDIO2_VOICE_STATE state{ };
		m_voice->GetState( &state, XAUDIO2_VOICE_NOSAMPLESPLAYED );

		return state.BuffersQueued != 0;
	}
}
