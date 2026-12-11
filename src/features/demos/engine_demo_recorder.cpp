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

	// the bridge keeps it from before its recorder is hooked.
	void EngineDemoRecorder::set_file_listener( const file_listener_t& listener ) {
		if( m_engine )
			m_engine->set_demo_file_listener( { listener.m_ready, listener.m_closed, listener.m_context } );
	}
}
