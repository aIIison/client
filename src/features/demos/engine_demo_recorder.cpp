#include "engine_demo_recorder.h"

#include <cstring>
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

	// start( ) gave the recorder the folder with the OS's separators.
	bool EngineDemoRecorder::ours( const char* name ) {
		if( !name || m_folder.empty( ) )
			return false;

		const std::string folder = ( std::filesystem::u8path( m_folder ) / "" ).make_preferred( ).u8string( );
		return std::strncmp( name, folder.c_str( ), folder.size( ) ) == 0;
	}

	bool EngineDemoRecorder::ready( ) {
		const DemoRecorderData* recorder = data( );
		return recorder && recorder->ready( );
	}

	bool EngineDemoRecorder::write( const void* bytes, std::size_t size ) {
		DemoRecorderData* recorder = data( );
		return recorder && recorder->write( bytes, size );
	}

	void EngineDemoRecorder::visit_variables( variable_fn_t visit, void* context ) {
		if( const DemoRecorderData* recorder = data( ) )
			recorder->visit_variables( visit, context );
	}

	void EngineDemoRecorder::set_variable_listener( variable_fn_t listener, void* context ) {
		if( DemoRecorderData* recorder = data( ) )
			recorder->set_variable_listener( listener, context );
	}
}
