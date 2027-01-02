#include "engine_demo_recorder.h"

#include "bridge/engine_bridge.h"
#include "callback.h"
#include "client.h"
#include "demo_folder.h"
#include "demo_stamps.h"
#include "demos.h"

#include <filesystem>
#include <system_error>

// records demos with the engine's recorder, and says when it opens and closes a file.
namespace p2sr::demos {
	EngineDemoRecorder::EngineDemoRecorder( ) : SelfAdding{ "demo_recorder", stage_t::demos } {
	}

	// the bridge keeps it from before its recorder is hooked.
	void EngineDemoRecorder::install( ) {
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

	void EngineDemoRecorder::remove( ) {
		game( ).set_demo_file_listener( { } );
	}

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

	std::filesystem::path EngineDemoRecorder::folder( ) const {
		return std::filesystem::u8path( client( ).user_data( ) ) / "demos" / recording_folder;
	}

	bool EngineDemoRecorder::ours( const char* path ) const {
		std::error_code error;
		const auto      parent = std::filesystem::u8path( path ).parent_path( );

		return !parent.empty( ) && std::filesystem::equivalent( parent, folder( ), error );
	}

	// -- the engine's files --

	void EngineDemoRecorder::file_ready( ) const {
		get< DemoStamps >( ).file_ready( );
		get< Demos >( ).file_opened( );
	}

	void EngineDemoRecorder::file_closing( bool level_over ) const {
		get< DemoStamps >( ).file_closing( level_over );
	}

	void EngineDemoRecorder::file_rewound( ) const {
		get< DemoStamps >( ).file_rewound( );
	}

	void EngineDemoRecorder::file_closed( const char* path, bool continues ) const {
		get< DemoStamps >( ).file_closed( path, continues );
		get< Demos >( ).file_closed( path, continues );
	}

	void EngineDemoRecorder::recording_undone( const char* path ) const {
		get< DemoStamps >( ).recording_undone( );
		get< Demos >( ).recording_undone( ours( path ) ? path : "" );
	}

	// the player's own recording stays stopped, as they left it.
	bool EngineDemoRecorder::recording_brought_back( const char* path ) const {
		return ours( path ) && get< Demos >( ).recording_brought_back( );
	}
}
