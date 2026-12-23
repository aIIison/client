#include "demo_recorder_data.h"

#include "console_capture.h"
#include "console_commands.h"
#include "interfaces.h"
#include "os.h"
#include "text.h"
#include "vmt.h"

#include <cstring>

namespace p2sr {
	DemoRecorderData*                                        DemoRecorderData::m_instance{ };
	std::atomic< DemoRecorderData::record_custom_data_fn_t > DemoRecorderData::m_original{ };

	namespace {
		// SIGNONSTATE_NEW in the public SDK's const.h: a level's sign-on
		// starts, and a recording that goes on into it writes its new custom
		// data table only at the full update.
		constexpr int signon_state_new{ 3 };
		constexpr int signon_state_full{ 6 };

		// the variables a demo leaves out, and so does the record of them.
		constexpr int cvar_flag_dont_record{ 1 << 17 };

		// a variable as the record lists it: one the demo records, and not
		// at its default.
		const con_var_t* recorded_variable( const con_var_t* variable ) noexcept {
			if( !variable || !variable->m_name || ( variable->m_flags & cvar_flag_dont_record ) )
				return nullptr;

			return variable->m_default && std::strcmp( variable->value_text( ), variable->m_default ) == 0 ? nullptr
			                                                                                               : variable;
		}
	}

	DemoRecorderData::~DemoRecorderData( ) {
		remove( );
	}

	bool DemoRecorderData::install( void* recorder, std::size_t record_custom_data_slot, sdk::ICvar* cvar ) {
		remove( );

		if( !recorder || record_custom_data_slot == 0 )
			return false;

		void** slot = vmt_slot( recorder, record_custom_data_slot );
		m_original.store( reinterpret_cast< record_custom_data_fn_t >( *slot ), std::memory_order_release );
		m_instance = this;

		if( !m_hook.install( slot, reinterpret_cast< void* >( &RecordCustomData ) ) ) {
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
		m_hook.remove( );

		if( m_instance == this )
			m_instance = nullptr;

		m_recorder  = nullptr;
		m_cvar      = nullptr;
		m_ready     = false;
		m_file_open = false;
		m_name[ 0 ] = '\0';
	}

	void DemoRecorderData::started( const char* name ) noexcept {
		copy_text( m_name, name ? name : "" );
		m_file_number = 1;
		m_file_open   = false;

		// a new recording's messages lead with zeros until the radial menu
		// writes a cursor of its own.
		m_cursor.fill( 0 );
	}

	// the engine's SetSignonState closes the open file at SIGNONSTATE_NEW
	// (and counts the next one), and opens the next at SIGNONSTATE_FULL
	// (docs/re/engine_events.md, "A recording's files").
	void DemoRecorderData::signon_state( int state, bool recording ) {
		if( state == signon_state_new ) {
			m_ready = false;

			if( m_file_open ) {
				close_file( true );
				++m_file_number;
			}
		}
		else if( state == signon_state_full ) {
			m_ready     = recording && m_recorder && m_name[ 0 ];
			m_file_open = m_ready;

			if( m_ready && m_file_listener.m_ready )
				m_file_listener.m_ready( m_file_listener.m_context );
		}
	}

	void DemoRecorderData::stopped( ) {
		m_ready = false;

		if( m_file_open )
			close_file( false );

		m_name[ 0 ] = '\0';
	}

	void DemoRecorderData::close_file( bool continues ) {
		m_file_open            = false;
		const std::string path = file_path( );
		if( m_file_listener.m_closed && !path.empty( ) )
			m_file_listener.m_closed( m_file_listener.m_context, path.c_str( ), continues );
	}

	std::string DemoRecorderData::file_path( ) const {
		if( !m_name[ 0 ] )
			return { };

		// the engine's own "%s.dem" and "%s_%i.dem"; a relative name is in
		// the game folder.
		std::string name = m_name;

		if( m_file_number > 1 )
			name += "_" + std::to_string( m_file_number );

		name += ".dem";
		const bool absolute = name[ 0 ] == '/' || name[ 0 ] == '\\' || ( name.size( ) > 1 && name[ 1 ] == ':' );
		if( absolute || !m_game_directory || !m_game_directory[ 0 ] )
			return name;

		return std::string( m_game_directory ) + "/" + name;
	}

	bool DemoRecorderData::ready( ) const {
		return m_ready && static_cast< sdk::CDemoRecorder* >( m_recorder )->GetRecordingTick( ) >= 0;
	}

	bool DemoRecorderData::write( const void* data, std::size_t size ) {
		const record_custom_data_fn_t original = m_original.load( std::memory_order_acquire );
		if( !m_ready || !original || !data || size == 0 || size > max_data )
			return false;

		// the cursor first: the stock game hands callback 0's data to the
		// coop radial menu as it plays, so its cursor stays where it was.
		std::memcpy( m_buffer.data( ), m_cursor.data( ), m_cursor.size( ) );
		std::memcpy( m_buffer.data( ) + m_cursor.size( ), data, size );
		original( m_recorder, 0, m_buffer.data( ), static_cast< unsigned long >( m_cursor.size( ) + size ) );

		return true;
	}

	bool DemoRecorderData::visit_variables( variable_fn_t visit, void* context ) const {
		if( !m_cvar || !visit )
			return false;

		struct walk_t {
			sdk::ICvar*   m_cvar;
			variable_fn_t m_visit;
			void*         m_context;
		} walk{ m_cvar, visit, context };

		return visit_console_commands(
		    m_cvar,
		    []( void* context, const char* name, const char*, int ) {
			    const auto& walk = *static_cast< const walk_t* >( context );

			    // a command isn't a variable: FindVar gives null for it.
			    if( const con_var_t* variable =
			            recorded_variable( static_cast< const con_var_t* >( walk.m_cvar->FindVar( name ) ) ) )
				    walk.m_visit( walk.m_context, variable->m_name, variable->value_text( ) );
		    },
		    &walk );
	}

	void DemoRecorderData::set_variable_listener( variable_fn_t listener, void* context ) {
		m_listener         = listener;
		m_listener_context = context;

		if( listener && !m_listening && m_cvar ) {
			m_cvar->InstallGlobalChangeCallback( &VariableChanged );
			m_listening = true;
		}
		else if( !listener && m_listening ) {
			if( m_cvar )
				m_cvar->RemoveGlobalChangeCallback( &VariableChanged );

			m_listening = false;
		}
	}

	void P2SR_THISCALL_HOOK DemoRecorderData::RecordCustomData( void* self P2SR_EDX, int callback, const void* data,
	                                                            unsigned long size ) {
		// callback 0 with 8 bytes is the radial menu's own cursor; a write
		// of ours (longer) leads with it again.
		DemoRecorderData* recorder = m_instance;
		if( recorder && self == recorder->m_recorder && callback == 0 && size == 8 && data )
			std::memcpy( recorder->m_cursor.data( ), data, 8 );

		m_original.load( std::memory_order_acquire )( self, callback, data, size );
	}

	void P2SR_CDECL DemoRecorderData::VariableChanged( void* variable, const char* old_text, float ) {
		DemoRecorderData* recorder = m_instance;
		if( !recorder || !recorder->m_listener || !variable || os::current_thread_id( ) != recorder->m_game_thread )
			return;

		const con_var_t* changed = con_var_t::of( variable );
		if( !changed->m_name || ( changed->m_flags & cvar_flag_dont_record ) )
			return;

		// setting a variable to the value it has is no change.
		const char* value = changed->value_text( );
		if( old_text && std::strcmp( old_text, value ) == 0 )
			return;

		recorder->m_listener( recorder->m_listener_context, changed->m_name, value );
	}
}
