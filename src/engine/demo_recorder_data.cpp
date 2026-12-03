#include "demo_recorder_data.h"

#include "console_capture.h"
#include "console_commands.h"
#include "interfaces.h"
#include "os.h"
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

			return variable->m_default && std::strcmp( variable->value_text( ), variable->m_default ) == 0 ? nullptr : variable;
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
		m_recorder = nullptr;
		m_cvar     = nullptr;
		m_ready    = false;
	}

	void DemoRecorderData::signon_state( int state, bool recording ) noexcept {
		if( state == signon_state_new )
			m_ready = false;
		else if( state == signon_state_full )
			m_ready = recording && m_recorder;
	}

	void DemoRecorderData::stopped( ) noexcept {
		m_ready = false;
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
			    if( const con_var_t* variable = recorded_variable( static_cast< const con_var_t* >( walk.m_cvar->FindVar( name ) ) ) )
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
		} else if( !listener && m_listening ) {
			if( m_cvar )
				m_cvar->RemoveGlobalChangeCallback( &VariableChanged );
			m_listening = false;
		}
	}

	void P2SR_THISCALL_HOOK DemoRecorderData::RecordCustomData( void* self P2SR_EDX, int callback, const void* data, unsigned long size ) {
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

		// the callback gets the variable's IConVar, iconvar_offset into it.
		const auto* changed = reinterpret_cast< const con_var_t* >( static_cast< const std::uint8_t* >( variable ) - sdk::ICvar::iconvar_offset );
		if( !changed->m_name || ( changed->m_flags & cvar_flag_dont_record ) )
			return;

		// setting a variable to the value it has is no change.
		const char* value = changed->value_text( );
		if( old_text && std::strcmp( old_text, value ) == 0 )
			return;

		recorder->m_listener( recorder->m_listener_context, changed->m_name, value );
	}
}
