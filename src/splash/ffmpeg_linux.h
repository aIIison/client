#pragma once

#include <cstdint>
#include <string>

// FFmpeg, loaded at runtime: the 32-bit one that Steam brings for itself, or the system's own. a decoder is asked for by
// its number only, and one that the library keeps to itself is left alone.
namespace p2sr::splash {
	// the first fields of FFmpeg's structs. they are the same in FFmpeg 4 (libavutil 56, libavcodec and libavformat 58)
	// and in FFmpeg 8 (60 and 62), the only versions that are loaded; what follows them differs.
	struct av_rational_t {
		int m_numerator;
		int m_denominator;
	};

	// AVFormatContext.
	struct av_format_t {
		const void*  m_class;
		const void*  m_input;
		const void*  m_output;
		void*        m_private;
		void*        m_io;
		int          m_flags;
		unsigned int m_stream_count;
		void**       m_streams;  // a stream's fields differ: Ffmpeg::stream_time and stream_parameters
	};

	// AVCodecParameters.
	struct av_parameters_t {
		int m_type;
		int m_codec;
	};

	// AVPacket.
	struct av_packet_t {
		void*         m_buffer;
		std::int64_t  m_time;
		std::int64_t  m_decode_time;
		std::uint8_t* m_data;
		int           m_size;
		int           m_stream;
	};

	// AVFrame.
	struct av_frame_t {
		std::uint8_t*  m_planes[ 8 ];
		int            m_line_sizes[ 8 ];
		std::uint8_t** m_all_planes;
		int            m_width;
		int            m_height;
		int            m_samples;
		int            m_format;
	};

	// AVMediaType, AVPixelFormat and AVSampleFormat.
	inline constexpr int av_video{ 0 };
	inline constexpr int av_audio{ 1 };
	inline constexpr int av_yuv420{ 0 };
	inline constexpr int av_signed_16{ 1 };

	inline constexpr int av_seek_backward{ 1 };

	// the numbers of the libraries that belong together. libavformat has libavcodec's.
	struct av_versions_t {
		int m_util;
		int m_codec;
	};

	class Ffmpeg {
	public:
		~Ffmpeg( );
		Ffmpeg( )                          = default;
		Ffmpeg( const Ffmpeg& )            = delete;
		Ffmpeg& operator=( const Ffmpeg& ) = delete;

		// Steam's FFmpeg, or the system's own when steam is empty. keep the first loader error for the log.
		bool load( const std::string& steam, const av_versions_t& versions, std::string& problem );
		void unload( );

		// how long one step of a stream's time is, in seconds.
		av_rational_t stream_time( const void* stream ) const;

		// what a stream holds, for a decoder. the caller frees it; null when there is nothing.
		av_parameters_t* stream_parameters( const void* stream ) const;

		// libavformat.
		int ( *m_open_input )( av_format_t** format, const char* path, const void* input, void** options );
		void ( *m_close_input )( av_format_t** format );
		int ( *m_look_into )( av_format_t* format, void** options );
		int ( *m_best_stream )( av_format_t* format, int type, int wanted, int related, const void** decoder, int flags );
		int ( *m_read_packet )( av_format_t* format, av_packet_t* packet );
		int ( *m_seek )( av_format_t* format, int stream, std::int64_t time, int flags );

		// libavcodec.
		const void* ( *m_find_decoder )( int codec );
		void* ( *m_make_decoder )( const void* decoder );
		void ( *m_free_decoder )( void** decoder );
		int ( *m_open_decoder )( void* decoder, const void* codec, void** options );
		int ( *m_send )( void* decoder, const av_packet_t* packet );
		int ( *m_receive )( void* decoder, av_frame_t* frame );
		void ( *m_flush )( void* decoder );
		av_packet_t* ( *m_make_packet )( );
		void ( *m_free_packet )( av_packet_t** packet );
		void ( *m_empty_packet )( av_packet_t* packet );
		void ( *m_free_parameters )( av_parameters_t** parameters );
		int ( *m_use_parameters )( void* decoder, const av_parameters_t* parameters );

		// libavutil.
		av_frame_t* ( *m_make_frame )( );
		void ( *m_free_frame )( av_frame_t** frame );
		int ( *m_set_option )( void* object, const char* name, const char* value, int flags );

	private:
		bool find_functions( );

		av_versions_t m_versions{ };
		void*         m_va{ };
		void*         m_vpx{ };
		void*         m_util{ };
		void*         m_codec{ };
		void*         m_format{ };

		av_parameters_t* ( *m_make_parameters )( );
		int ( *m_copy_parameters )( av_parameters_t* to, const av_parameters_t* from );
		int ( *m_parameters_of )( av_parameters_t* to, const void* decoder );
	};
}
