#include "ffmpeg_linux.h"

#include "library_functions_linux.h"
#include "runtime_library_linux.h"

#include <dlfcn.h>

namespace p2sr::splash {
	namespace {
		using os::find_function;

		// AVStream in libavformat 58. its decoder is deprecated there, but has all that the parameters further down have.
		struct stream_58_t {
			int           m_index;
			int           m_id;
			void*         m_decoder;
			void*         m_private;
			av_rational_t m_time;
		};

		// AVStream in libavformat 62.
		struct stream_62_t {
			const void*      m_class;
			int              m_index;
			int              m_id;
			av_parameters_t* m_parameters;
			void*            m_private;
			av_rational_t    m_time;
		};

		constexpr int old_format{ 58 };

		// a library of exactly that version, or null.
		void* open_library( const std::string& folder, const std::string& name, int version ) {
			const std::string file    = "lib" + name + ".so." + std::to_string( version );
			void* const       library = dlopen( ( folder.empty( ) ? file : folder + "/" + file ).c_str( ), RTLD_NOW );

			// it says its number itself, as major << 16 | minor << 8 | micro.
			unsigned int ( *own_version )( );
			if( find_function( library, ( name + "_version" ).c_str( ), own_version ) &&
			    own_version( ) >> 16 == static_cast< unsigned int >( version ) )
				return library;

			if( library )
				dlclose( library );

			return nullptr;
		}
	}

	Ffmpeg::~Ffmpeg( ) {
		unload( );
	}

	bool Ffmpeg::load( const std::string& steam, const av_versions_t& versions, std::string& problem ) {
		unload( );
		m_versions = versions;

		std::string folder;
		if( !steam.empty( ) ) {
			folder = steam + steam_libraries;
			// Steam's FFmpeg needs libva even for software decoding. its older version also needs libvpx.
			m_va  = runtime_library( steam, "libva.so.2" );
			m_vpx = dlopen( ( folder + "/libvpx.so.6" ).c_str( ), RTLD_NOW );
		}

		// each needs the ones before it.
		dlerror( );
		m_util   = open_library( folder, "avutil", versions.m_util );
		m_codec  = m_util ? open_library( folder, "avcodec", versions.m_codec ) : nullptr;
		m_format = m_codec ? open_library( folder, "avformat", versions.m_codec ) : nullptr;

		if( m_format && find_functions( ) )
			return true;

		const char* error = dlerror( );
		if( error && problem.empty( ) )
			problem = error;

		return false;
	}

	void Ffmpeg::unload( ) {
		for( void** const library : { &m_format, &m_codec, &m_util, &m_vpx, &m_va } ) {
			if( *library )
				dlclose( *library );

			*library = nullptr;
		}
	}

	bool Ffmpeg::find_functions( ) {
		return find_function( m_format, "avformat_open_input", m_open_input ) &&
		       find_function( m_format, "avformat_close_input", m_close_input ) &&
		       find_function( m_format, "avformat_find_stream_info", m_look_into ) &&
		       find_function( m_format, "av_find_best_stream", m_best_stream ) &&
		       find_function( m_format, "av_read_frame", m_read_packet ) &&
		       find_function( m_format, "av_seek_frame", m_seek ) &&

		       find_function( m_codec, "avcodec_find_decoder", m_find_decoder ) &&
		       find_function( m_codec, "avcodec_alloc_context3", m_make_decoder ) &&
		       find_function( m_codec, "avcodec_free_context", m_free_decoder ) &&
		       find_function( m_codec, "avcodec_open2", m_open_decoder ) &&
		       find_function( m_codec, "avcodec_send_packet", m_send ) &&
		       find_function( m_codec, "avcodec_receive_frame", m_receive ) &&
		       find_function( m_codec, "avcodec_flush_buffers", m_flush ) &&
		       find_function( m_codec, "av_packet_alloc", m_make_packet ) &&
		       find_function( m_codec, "av_packet_free", m_free_packet ) &&
		       find_function( m_codec, "av_packet_unref", m_empty_packet ) &&
		       find_function( m_codec, "avcodec_parameters_alloc", m_make_parameters ) &&
		       find_function( m_codec, "avcodec_parameters_free", m_free_parameters ) &&
		       find_function( m_codec, "avcodec_parameters_copy", m_copy_parameters ) &&
		       find_function( m_codec, "avcodec_parameters_from_context", m_parameters_of ) &&
		       find_function( m_codec, "avcodec_parameters_to_context", m_use_parameters ) &&

		       find_function( m_util, "av_frame_alloc", m_make_frame ) &&
		       find_function( m_util, "av_frame_free", m_free_frame ) &&
		       find_function( m_util, "av_opt_set", m_set_option );
	}

	av_rational_t Ffmpeg::stream_time( const void* stream ) const {
		return m_versions.m_codec == old_format ? static_cast< const stream_58_t* >( stream )->m_time
		                                        : static_cast< const stream_62_t* >( stream )->m_time;
	}

	av_parameters_t* Ffmpeg::stream_parameters( const void* stream ) const {
		av_parameters_t* parameters = m_make_parameters( );
		if( !parameters )
			return nullptr;

		const int copied = m_versions.m_codec == old_format
		                       ? m_parameters_of( parameters, static_cast< const stream_58_t* >( stream )->m_decoder )
		                       : m_copy_parameters( parameters, static_cast< const stream_62_t* >( stream )->m_parameters );
		if( copied < 0 )
			m_free_parameters( &parameters );

		return parameters;
	}
}
