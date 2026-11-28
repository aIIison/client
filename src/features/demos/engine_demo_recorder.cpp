#include "engine_demo_recorder.h"

#include <filesystem>
#include <system_error>

namespace p2sr::demos {
	bool EngineDemoRecorder::start( const char* name ) {
		if( !m_engine || !name || !name[ 0 ] )
			return false;

		std::error_code error;
		std::filesystem::create_directories( std::filesystem::u8path( m_folder ), error );
		// one kind of separator, the OS's own.
		const std::string path = ( std::filesystem::u8path( m_folder ) / name ).make_preferred( ).u8string( );
		return m_engine->start_recording( path.c_str( ) );
	}

	void EngineDemoRecorder::stop( ) {
		if( m_engine )
			m_engine->stop_recording( );
	}

	std::string EngineDemoRecorder::finished_path( const char* name ) {
		return m_folder + "/" + ( name ? name : "" ) + ".dem";
	}
}
