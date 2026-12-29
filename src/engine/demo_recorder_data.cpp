#include "demo_recorder_data.h"

#include "callback.h"
#include "console.h"
#include "console_capture.h"
#include "console_commands.h"
#include "engine/client_state.h"
#include "engine/demo.h"
#include "engine/engine.h"
#include "game_modules.h"
#include "os.h"
#include "savestates/savestates.h"
#include "text.h"

#include <cstring>

namespace p2sr {
	DemoRecorderData* DemoRecorderData::m_instance{ };

	namespace {
		bool recorded( const sdk::ConVar& variable ) noexcept {
			return variable.m_pszName && ( variable.m_nFlags & sdk::FCVAR_DONTRECORD ) == 0;
		}

		bool at_default( const sdk::ConVar& variable ) noexcept {
			return variable.m_pszDefaultValue && std::strcmp( variable.GetString( ), variable.m_pszDefaultValue ) == 0;
		}

		// picks the variables to list out of the engine's commands and variables.
		struct variable_walk_t {
			sdk::ICvar*                     m_cvar;
			DemoRecorderData::variable_fn_t m_visit;
			void*                           m_context;

			void add( const char* name, const char*, int ) const {
				// FindVar gives null for a command.
				const auto* variable = static_cast< const sdk::ConVar* >( m_cvar->FindVar( name ) );
				if( variable && recorded( *variable ) && !at_default( *variable ) )
					m_visit( m_context, variable->m_pszName, variable->GetString( ) );
			}
		};

		bool absolute( const std::string& path ) noexcept {
			const bool from_root  = path[ 0 ] == '/' || path[ 0 ] == '\\';
			const bool from_drive = path.size( ) > 1 && path[ 1 ] == ':';

			return from_root || from_drive;
		}
	}

	DemoRecorderData::~DemoRecorderData( ) {
		remove( );
	}

	bool DemoRecorderData::install( sdk::CDemoRecorder* recorder, sdk::ICvar* cvar ) {
		remove( );

		if( !recorder )
			return false;

		// all the hook needs is there before it goes in.
		m_instance = this;

		if( !m_RecordCustomData.install< &RecordCustomData >( &recorder->RecordCustomData, sdk::engine( ) ) ) {
			m_instance = nullptr;
			return false;
		}

		m_recorder    = recorder;
		m_cvar        = cvar;
		m_game_thread = os::current_thread_id( );
		m_cursor.fill( 0 );

		return true;
	}

	void DemoRecorderData::remove( ) {
		set_variable_listener( nullptr, nullptr );
		m_RecordCustomData.remove( );

		if( m_instance == this )
			m_instance = nullptr;

		m_recorder  = nullptr;
		m_cvar      = nullptr;
		m_recording = { };
	}

	void DemoRecorderData::started( const char* name ) noexcept {
		m_recording          = { };
		m_recording.m_number = ++m_recordings;
		m_recording.m_file   = 1;
		copy_text( m_recording.m_name, name ? name : "" );

		// a new recording's messages lead with zeros until the radial menu writes a cursor of its own.
		m_cursor.fill( 0 );
	}

	// the engine's SetSignonState closes the open file at SIGNONSTATE_NEW (and counts the next one), and opens the next
	// at SIGNONSTATE_FULL (docs/re/engine_events.md, "The recorder's files").
	void DemoRecorderData::signon_state( int state, bool recording ) {
		// a new level ends the open file. a recording that goes on into it writes its new custom data table only at the
		// full update.
		if( state == sdk::SIGNONSTATE_NEW ) {
			m_recording.m_takes_data = false;

			if( m_recording.m_file_open ) {
				close_file( true );
				++m_recording.m_file;
			}

			return;
		}

		if( state != sdk::SIGNONSTATE_FULL )
			return;

		// in the level, a recording has its next file open and takes writes.
		m_recording.m_takes_data = recording && m_recorder && m_recording.m_name[ 0 ];
		m_recording.m_file_open  = m_recording.m_takes_data;

		if( m_recording.m_takes_data && m_file_listener.m_ready )
			m_file_listener.m_ready( m_file_listener.m_context );
	}

	void DemoRecorderData::closing( bool level_over ) {
		if( m_recording.m_takes_data && m_file_listener.m_closing )
			m_file_listener.m_closing( m_file_listener.m_context, level_over );
	}

	void DemoRecorderData::stopped( ) {
		// before a recording's first file opens, and between two levels, there is none to close.
		const bool without_file  = m_recording.m_number && !m_recording.m_file_open;
		m_recording.m_takes_data = false;

		if( m_recording.m_file_open )
			close_file( false );

		m_recording = { };

		if( without_file && m_file_listener.m_undone )
			m_file_listener.m_undone( m_file_listener.m_context, "" );
	}

	void DemoRecorderData::failed( ) {
		m_recording = { };

		if( m_file_listener.m_undone )
			m_file_listener.m_undone( m_file_listener.m_context, "" );
	}

	void DemoRecorderData::close_file( bool continues ) {
		m_recording.m_file_open = false;

		const std::string path = file_path( );
		if( path.empty( ) )
			return;

		// a savestate from before now still writes into the file the engine closed: this one stays as it is.
		const file_listener_t& listener = m_file_listener;
		const bool             ours     = listener.m_ours && listener.m_ours( listener.m_context, path.c_str( ) );
		if( !savestates::file_closed( ours ? path.c_str( ) : nullptr ) )
			console_print( "[p2sr] savestates saved while %s was recording are gone: loading one would cut that demo\n",
			               path.c_str( ) );

		if( listener.m_closed )
			listener.m_closed( listener.m_context, path.c_str( ), continues );
	}

	bool DemoRecorderData::savestate_loaded( const recording_t& saved ) {
		const file_listener_t& listener = m_file_listener;
		const bool             same     = saved.m_number == m_recording.m_number;

		// the file goes on from the savestate, or nothing is recorded, now and then.
		if( same && saved.m_file == m_recording.m_file ) {
			m_recording = saved;

			if( m_recording.m_takes_data && listener.m_rewound )
				listener.m_rewound( listener.m_context );

			return true;
		}

		if( m_recording.m_number && listener.m_undone ) {
			const std::string path = m_recording.m_file_open ? file_path( ) : std::string{ };
			listener.m_undone( listener.m_context, path.c_str( ) );
		}

		m_recording = saved;

		if( !saved.m_number )
			return true;

		// stopped since: whoever started it says whether it goes on.
		const bool goes_on = listener.m_brought_back &&
		                     listener.m_brought_back( listener.m_context, file_path( ).c_str( ) );

		if( !goes_on && !same ) {
			m_recording = { };
			return false;
		}

		if( m_recording.m_takes_data && listener.m_ready )
			listener.m_ready( listener.m_context );

		return true;
	}

	std::string DemoRecorderData::file_path( ) const {
		if( !m_recording.m_name[ 0 ] )
			return { };

		// the engine's own "%s.dem" and "%s_%i.dem".
		std::string name = m_recording.m_name;

		if( m_recording.m_file > 1 )
			name += "_" + std::to_string( m_recording.m_file );

		name += ".dem";

		// a relative name is in the game folder.
		if( absolute( name ) || !m_game_directory || !m_game_directory[ 0 ] )
			return name;

		return std::string( m_game_directory ) + "/" + name;
	}

	bool DemoRecorderData::ready( ) const {
		return m_recording.m_takes_data && m_recorder->GetRecordingTick( ) >= 0;
	}

	bool DemoRecorderData::write( const void* data, std::size_t size ) {
		if( !data || size == 0 || size > max_data )
			return false;

		if( !m_recording.m_takes_data || !m_recorder )
			return false;

		// the cursor comes first. the stock game hands callback 0's data to the coop radial menu as it plays the demo,
		// so its cursor stays where it was.
		std::memcpy( m_buffer.data( ), m_cursor.data( ), m_cursor.size( ) );
		std::memcpy( m_buffer.data( ) + m_cursor.size( ), data, size );
		m_RecordCustomData.original( m_recorder, 0, m_buffer.data( ),
		                             static_cast< unsigned long >( m_cursor.size( ) + size ) );

		return true;
	}

	bool DemoRecorderData::visit_variables( variable_fn_t visit, void* context ) const {
		if( !m_cvar || !visit )
			return false;

		variable_walk_t walk{ m_cvar, visit, context };
		return visit_console_commands( m_cvar, member_callback< &variable_walk_t::add >, &walk );
	}

	void DemoRecorderData::set_variable_listener( variable_fn_t listener, void* context ) {
		m_listener         = listener;
		m_listener_context = context;

		// the engine's own callback is there only while someone listens.
		if( listener && !m_listening && m_cvar ) {
			m_cvar->InstallGlobalChangeCallback( &variable_changed );
			m_listening = true;
		}
		else if( !listener && m_listening ) {
			if( m_cvar )
				m_cvar->RemoveGlobalChangeCallback( &variable_changed );

			m_listening = false;
		}
	}

	void DemoRecorderData::RecordCustomData( sdk::CDemoRecorder* recorder, int callback, const void* data,
	                                         unsigned long size ) {
		// callback 0 with 8 bytes is the radial menu's own cursor; a write of ours, which is longer, leads with it
		// again.
		DemoRecorderData* instance = m_instance;
		const bool        ours     = instance && recorder == instance->m_recorder;
		const bool        cursor   = callback == 0 && size == 8 && data;
		if( ours && cursor )
			std::memcpy( instance->m_cursor.data( ), data, 8 );

		m_RecordCustomData.original( recorder, callback, data, size );
	}

	void DemoRecorderData::variable_changed( void* variable, const char* old_text, float ) {
		DemoRecorderData* recorder = m_instance;
		if( !recorder || !recorder->m_listener || !variable )
			return;

		if( os::current_thread_id( ) != recorder->m_game_thread )
			return;

		const sdk::ConVar* changed = sdk::ConVar::of( variable );
		if( !recorded( *changed ) )
			return;

		// setting a variable to the value it has is no change.
		const char* value = changed->GetString( );
		if( old_text && std::strcmp( old_text, value ) == 0 )
			return;

		recorder->m_listener( recorder->m_listener_context, changed->m_pszName, value );
	}
}
