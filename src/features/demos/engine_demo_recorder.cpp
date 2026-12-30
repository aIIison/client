#include "engine_demo_recorder.h"

#include "callback.h"
#include "client.h"

#include <filesystem>
#include <system_error>

// records demos with the engine's recorder, and says when it opens and closes a file.
namespace p2sr::demos {
	// -- Demos' recordings --

	bool EngineDemoRecorder::start( const char* name ) {
		if( !name || !name[ 0 ] )
			return false;

		// the folder has to be there first.
		std::error_code error;
		std::filesystem::create_directories( folder( ), error );

		// one kind of separator, the OS's own.
		const std::string path = ( folder( ) / name ).make_preferred( ).u8string( );

		return game( ).start_recording( path.c_str( ) );
	}

	void EngineDemoRecorder::stop( ) {
		game( ).stop_recording( );
	}

	void EngineDemoRecorder::set_recording_listener( const recording_listener_t& listener ) {
		m_demos = listener;
		listen( );
	}

	// -- the stamps' data --

	bool EngineDemoRecorder::ready( ) {
		const DemoRecorderData* recorder = data( );

		return recorder && recorder->ready( );
	}

	bool EngineDemoRecorder::write( const void* bytes, std::size_t size ) {
		DemoRecorderData* recorder = data( );

		return recorder && recorder->write( bytes, size );
	}

	bool EngineDemoRecorder::visit_variables( variable_fn_t visit, void* context ) {
		const DemoRecorderData* recorder = data( );

		return recorder && recorder->visit_variables( visit, context );
	}

	void EngineDemoRecorder::set_variable_listener( variable_fn_t listener, void* context ) {
		if( DemoRecorderData* recorder = data( ) )
			recorder->set_variable_listener( listener, context );
	}

	void EngineDemoRecorder::set_file_listener( const file_listener_t& listener ) {
		m_stamps = listener;
		listen( );
	}

	// -- the engine's files --

	void EngineDemoRecorder::file_ready( ) const {
		if( m_stamps.m_ready )
			m_stamps.m_ready( m_stamps.m_context );

		if( m_demos.m_opened )
			m_demos.m_opened( m_demos.m_context );
	}

	void EngineDemoRecorder::file_closing( bool level_over ) const {
		if( m_stamps.m_closing )
			m_stamps.m_closing( m_stamps.m_context, level_over );
	}

	void EngineDemoRecorder::file_rewound( ) const {
		if( m_stamps.m_rewound )
			m_stamps.m_rewound( m_stamps.m_context );
	}

	void EngineDemoRecorder::file_closed( const char* path, bool continues ) const {
		if( m_stamps.m_closed )
			m_stamps.m_closed( m_stamps.m_context, path, continues );

		if( m_demos.m_closed )
			m_demos.m_closed( m_demos.m_context, path, continues );
	}

	void EngineDemoRecorder::recording_undone( const char* path ) const {
		if( m_stamps.m_undone )
			m_stamps.m_undone( m_stamps.m_context );

		if( m_demos.m_undone )
			m_demos.m_undone( m_demos.m_context, ours( path ) ? path : "" );
	}

	// the player's own recording stays stopped, as they left it.
	bool EngineDemoRecorder::recording_brought_back( const char* path ) const {
		return m_demos.m_brought_back && ours( path ) && m_demos.m_brought_back( m_demos.m_context );
	}

	std::filesystem::path EngineDemoRecorder::folder( ) const {
		return std::filesystem::u8path( client( ).user_data( ) ) / "demos" / recording_folder;
	}

	bool EngineDemoRecorder::ours( const char* path ) const {
		std::error_code error;
		const auto      parent = std::filesystem::u8path( path ).parent_path( );

		return !parent.empty( ) && std::filesystem::equivalent( parent, folder( ), error );
	}

	// the bridge keeps it from before its recorder is hooked.
	void EngineDemoRecorder::listen( ) {
		DemoRecorderData::file_listener_t listener{ };
		listener.m_context      = this;
		listener.m_ready        = member_callback< &EngineDemoRecorder::file_ready >;
		listener.m_closing      = member_callback< &EngineDemoRecorder::file_closing >;
		listener.m_rewound      = member_callback< &EngineDemoRecorder::file_rewound >;
		listener.m_closed       = member_callback< &EngineDemoRecorder::file_closed >;
		listener.m_ours         = member_callback< &EngineDemoRecorder::ours >;
		listener.m_undone       = member_callback< &EngineDemoRecorder::recording_undone >;
		listener.m_brought_back = member_callback< &EngineDemoRecorder::recording_brought_back >;
		game( ).set_demo_file_listener( listener );
	}
}
