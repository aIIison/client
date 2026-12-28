#include "media_reader_linux.h"

#include "film.h"

#include <cerrno>
#include <cmath>

namespace p2sr::splash {
	namespace {
		// more than the film needs on a processor of today, and the loading game keeps the rest of it.
		constexpr const char* decoder_threads{ "4" };

		// FFmpeg's word for "send more first".
		constexpr int wants_more{ -EAGAIN };
	}

	// -- a file --

	MediaFile::~MediaFile( ) {
		close( );
	}

	bool MediaFile::open( const Ffmpeg& ffmpeg, const std::string& path, int type ) {
		m_ffmpeg = &ffmpeg;
		if( ffmpeg.m_open_input( &m_format, path.c_str( ), nullptr, nullptr ) < 0 || ffmpeg.m_look_into( m_format, nullptr ) < 0 )
			return false;

		m_stream = ffmpeg.m_best_stream( m_format, type, -1, -1, nullptr, 0 );
		if( m_stream < 0 || static_cast< unsigned int >( m_stream ) >= m_format->m_stream_count )
			return false;

		const void* const   stream = m_format->m_streams[ m_stream ];
		const av_rational_t step   = ffmpeg.stream_time( stream );
		if( step.m_numerator <= 0 || step.m_denominator <= 0 )
			return false;

		m_step   = static_cast< double >( step.m_numerator ) / step.m_denominator;
		m_packet = ffmpeg.m_make_packet( );

		return m_packet && open_decoder( stream );
	}

	bool MediaFile::open_decoder( const void* stream ) {
		av_parameters_t* parameters = m_ffmpeg->stream_parameters( stream );
		if( !parameters )
			return false;

		const void* const codec = m_ffmpeg->m_find_decoder( parameters->m_codec );
		m_decoder               = codec ? m_ffmpeg->m_make_decoder( codec ) : nullptr;
		const bool filled       = m_decoder && m_ffmpeg->m_use_parameters( m_decoder, parameters ) >= 0;
		m_ffmpeg->m_free_parameters( &parameters );
		if( !filled )
			return false;

		m_ffmpeg->m_set_option( m_decoder, "threads", decoder_threads, 0 );
		return m_ffmpeg->m_open_decoder( m_decoder, codec, nullptr ) >= 0;
	}

	void MediaFile::close( ) {
		if( m_packet )
			m_ffmpeg->m_free_packet( &m_packet );

		if( m_decoder )
			m_ffmpeg->m_free_decoder( &m_decoder );

		if( m_format )
			m_ffmpeg->m_close_input( &m_format );
	}

	bool MediaFile::go_to( double seconds ) {
		m_ffmpeg->m_flush( m_decoder );
		m_time_known = false;

		return m_ffmpeg->m_seek( m_format, m_stream, std::llround( seconds / m_step ), av_seek_backward ) >= 0;
	}

	bool MediaFile::read( av_frame_t* into ) {
		int received = m_ffmpeg->m_receive( m_decoder, into );
		while( received == wants_more && send_packet( ) )
			received = m_ffmpeg->m_receive( m_decoder, into );

		return received >= 0;
	}

	// gives the decoder the stream's next packet, or tells it that there is none.
	bool MediaFile::send_packet( ) {
		int read = m_ffmpeg->m_read_packet( m_format, m_packet );
		while( read >= 0 && m_packet->m_stream != m_stream ) {
			m_ffmpeg->m_empty_packet( m_packet );
			read = m_ffmpeg->m_read_packet( m_format, m_packet );
		}

		// the decoder still has the last few then.
		if( read < 0 )
			return m_ffmpeg->m_send( m_decoder, nullptr ) >= 0;

		if( !m_time_known )
			m_first_time = static_cast< double >( m_packet->m_time ) * m_step;

		m_time_known    = true;
		const bool sent = m_ffmpeg->m_send( m_decoder, m_packet ) >= 0;
		m_ffmpeg->m_empty_packet( m_packet );

		return sent;
	}

	// -- the pictures --

	bool VideoReader::open( const Ffmpeg& ffmpeg, const std::string& path, int width, int height ) {
		m_width  = width;
		m_height = height;
		close( );

		return m_file.open( ffmpeg, path, av_video );
	}

	bool VideoReader::read( std::int32_t picture, av_frame_t* into ) {
		// between two pictures, as a file can round their times.
		bool jumped = picture != m_next;
		if( jumped && !m_file.go_to( m_start + ( picture + 0.4 ) / pictures_per_second ) )
			return false;

		// a place that can be jumped to may be a little before the picture.
		do {
			if( !m_file.read( into ) )
				return false;

			if( m_start < 0.0 )
				m_start = m_file.first_time( );

			if( jumped )
				m_next = static_cast< std::int32_t >( std::lround( ( m_file.first_time( ) - m_start ) * pictures_per_second ) );

			jumped = false;
			++m_next;
		} while( m_next <= picture );

		return m_next == picture + 1 && into->m_format == av_yuv420 && into->m_width == m_width &&
		       into->m_height == m_height;
	}

	// -- the sound --

	std::vector< std::int16_t > read_sound( const Ffmpeg& ffmpeg, const std::string& path ) {
		constexpr int channels = 2;

		std::vector< std::int16_t > samples;
		MediaFile                   file;
		if( !file.open( ffmpeg, path, av_audio ) )
			return samples;

		av_frame_t* piece = ffmpeg.m_make_frame( );
		while( piece && file.read( piece ) ) {
			// one that isn't the film's own.
			const int count = piece->m_samples * channels;
			if( piece->m_format != av_signed_16 || piece->m_line_sizes[ 0 ] < count * static_cast< int >( sizeof( std::int16_t ) ) )
				break;

			const auto* const first = reinterpret_cast< const std::int16_t* >( piece->m_planes[ 0 ] );
			samples.insert( samples.end( ), first, first + count );
		}

		if( piece )
			ffmpeg.m_free_frame( &piece );

		return samples;
	}
}
