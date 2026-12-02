#pragma once

#include "abi.h"
#include "hook.h"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>

namespace p2sr {

	namespace sdk {
		class ICvar;
	}

	// what the demo stamps (#583, features/demos/demo_stamps.h) need from the
	// engine's demo recorder (docs/re/demo_recording.md): writing custom data
	// into the recording the way SourceAutoRecord does, so stock Portal 2
	// still plays the demo and SAR's tools read it, and the console variables
	// a demo is recorded with. the engine bridge owns it and tells it the
	// recorder's sign-on states; game thread only.
	class DemoRecorderData {
	public:
		// the most bytes one write takes, past the 8-byte cursor the
		// recorder's callback 0 reads first.
		static constexpr std::size_t max_data{ 2048 };

		// a variable's name and value as text, borrowed for the call.
		using variable_fn_t = void ( * )( void* context, const char* name, const char* value );

		DemoRecorderData( ) = default;
		~DemoRecorderData( );
		DemoRecorderData( const DemoRecorderData& )            = delete;
		DemoRecorderData& operator=( const DemoRecorderData& ) = delete;

		// hooks the recorder's RecordCustomData slot (to keep the radial
		// menu's last cursor, which every write leads with). false when the
		// slot isn't known on this OS (0) or can't be hooked.
		bool install( void* recorder, std::size_t record_custom_data_slot, sdk::ICvar* cvar );
		void remove( );

		bool installed( ) const noexcept {
			return m_recorder != nullptr;
		}

		// from the bridge's SetSignonState and StopRecording hooks: custom
		// data can be written from the full update a recording starts or
		// goes on with (its custom data table is in the file then) until the
		// next level's sign-on or the stop.
		void signon_state( int state, bool recording ) noexcept;
		void stopped( ) noexcept;

		// a recording runs and takes custom data now.
		bool ready( ) const noexcept {
			return m_ready;
		}

		// one custom data message at the recording's current tick: callback
		// 0's 8 cursor bytes, then data. false when not ready or too long.
		bool write( const void* data, std::size_t size );

		// every console variable a demo records (not FCVAR_DONTRECORD) whose
		// value isn't its default, as SAR lists them at a demo's start.
		bool visit_variables( variable_fn_t visit, void* context ) const;

		// from now on every change of such a variable reaches listener, on the
		// game thread only; null stops it.
		void set_variable_listener( variable_fn_t listener, void* context );

	private:
		using record_custom_data_fn_t = void( P2SR_THISCALL* )( void* self, int callback, const void* data, unsigned long size );

		static void P2SR_THISCALL_HOOK RecordCustomData( void* self P2SR_EDX, int callback, const void* data, unsigned long size );
		static void P2SR_CDECL         VariableChanged( void* variable, const char* old_text, float old_value );

		static DemoRecorderData* m_instance;
		// it outlives remove( ): a later hook on top of ours keeps calling it.
		static std::atomic< record_custom_data_fn_t > m_original;

		void*                                    m_recorder{ };
		sdk::ICvar*                              m_cvar{ };
		VmtHook                                  m_hook;
		bool                                     m_ready{ };
		std::uint32_t                            m_game_thread{ };
		std::array< std::uint8_t, 8 >            m_cursor{ };  // callback 0's last data: the radial menu cursor
		std::array< std::uint8_t, 8 + max_data > m_buffer{ };
		variable_fn_t                            m_listener{ };
		void*                                    m_listener_context{ };
		bool                                     m_listening{ };
	};
}
