#include "sound_windows.h"

#include "media_reader_windows.h"

namespace p2sr::splash {
	namespace {
		constexpr WORD channels = 2;
	}

	Sound::~Sound( ) {
		finish_opening( );

		if( m_voice )
			m_voice->DestroyVoice( );

		if( m_output )
			m_output->DestroyVoice( );
	}

	void Sound::open( const std::wstring& path, float volume ) {
		if( volume > 0.0f )
			m_reading = std::async( std::launch::async, &Sound::read, this, path, volume );
	}

	void Sound::finish_opening( ) {
		if( m_reading.valid( ) )
			m_reading.get( );
	}

	void Sound::read( const std::wstring& path, float volume ) {
		m_samples = read_sound( path );
		if( m_samples.empty( ) || FAILED( XAudio2Create( &m_engine ) ) ||
		    FAILED( m_engine->CreateMasteringVoice( &m_output ) ) )
			return;

		WAVEFORMATEX format{ };
		format.wFormatTag      = WAVE_FORMAT_PCM;
		format.nChannels       = channels;
		format.nSamplesPerSec  = samples_per_second;
		format.wBitsPerSample  = 16;
		format.nBlockAlign     = channels * sizeof( std::int16_t );
		format.nAvgBytesPerSec = format.nSamplesPerSec * format.nBlockAlign;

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

	bool Sound::playing( ) const {
		if( !m_voice )
			return false;

		XAUDIO2_VOICE_STATE state{ };
		m_voice->GetState( &state, XAUDIO2_VOICE_NOSAMPLESPLAYED );

		return state.BuffersQueued != 0;
	}
}
