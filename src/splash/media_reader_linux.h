#pragma once

#include "ffmpeg_linux.h"

#include <cstdint>
#include <string>
#include <vector>

// the film's files, decoded by FFmpeg on the processor.
namespace p2sr::splash {
	// one stream of a file and its decoder.
	class MediaFile {
	public:
		~MediaFile( );
		MediaFile( )                             = default;
		MediaFile( const MediaFile& )            = delete;
		MediaFile& operator=( const MediaFile& ) = delete;

		// false when the file has no stream of that type, or the library hands out no decoder for it.
		bool open( const Ffmpeg& ffmpeg, const std::string& path, int type );
		void close( );

		// goes to the last place at or before a time, in seconds, from where the stream can be decoded.
		bool go_to( double seconds );

		// the next decoded piece; false when there is none.
		bool read( av_frame_t* into );

		// the time of the first packet after go_to, or of the file's first one: the next decoded piece has it.
		double first_time( ) const noexcept {
			return m_first_time;
		}

	private:
		bool open_decoder( const void* stream );
		bool send_packet( );

		const Ffmpeg* m_ffmpeg{ };
		av_format_t*  m_format{ };
		void*         m_decoder{ };
		av_packet_t*  m_packet{ };
		int           m_stream{ };
		double        m_step{ };        // of the stream's time, in seconds
		bool          m_time_known{ };  // of the first packet
		double        m_first_time{ };
	};

	class VideoReader {
	public:
		// size: of its pictures, as the file holds them, pictures_per_second of them.
		bool open( const Ffmpeg& ffmpeg, const std::string& path, int width, int height );

		// before its library goes.
		void close( ) {
			m_file.close( );
		}

		// a decoded picture into a frame; false when there is none. quick for the one after the last one read, and where
		// a stretch of the film starts.
		bool read( std::int32_t picture, av_frame_t* into );

	private:
		MediaFile    m_file;
		std::int32_t m_next{ };        // the picture that comes next
		double       m_start{ -1.0 };  // when the first picture is: a file's time needn't start at 0
		int          m_width{ };
		int          m_height{ };
	};

	// the whole sound: 48 kHz, two channels, 16 bits, as the film's file has it. empty when it can't be read.
	std::vector< std::int16_t > read_sound( const Ffmpeg& ffmpeg, const std::string& path );
}
