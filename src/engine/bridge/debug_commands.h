#pragma once

#include "abi.h"
#include "bridge_types.h"
#include "events.h"
#include "game_state.h"

#include <cstddef>
#include <cstdint>

namespace p2sr {

	namespace sdk {
		class CCommand;
	}

	class EngineBridge;
	struct player_command_t;

	// a development command asks this first, with its name; false: it does nothing.
	using development_gate_fn_t = bool ( * )( void* context, const char* command );

	// the bridge's p2sr_debug_* console commands: checks run by hand or by the test scripts. the ones that print the
	// client's settings work in every mode, the others only in practice mode. game thread only.
	class DebugCommands {
	public:
		explicit DebugCommands( EngineBridge& bridge ) : m_bridge{ bridge } {
		}

		// null: the commands always act. a test launch, never a legal run, prints live gameplay in Run mode too.
		void set_gate( development_gate_fn_t gate, void* context, bool test_launch ) noexcept {
			m_gate         = gate;
			m_gate_context = context;
			m_test_launch  = test_launch;
		}

		// a switch to Run mode ends p2sr_debug_events and p2sr_debug_pause_trace; false: it goes unheard.
		bool follow_mode( ) noexcept;

		void add( );
		void add_coop( );

		// everything that goes on ends with the bridge.
		void stop( );

		// whether p2sr_debug_draw draws, and this frame's drawing.
		bool drawing( ) const noexcept {
			return m_draw;
		}

		void draw_frame( ) noexcept;

		// the drawing or a drive is on.
		bool on( ) const noexcept {
			return m_draw || m_drive.m_player >= 0;
		}

		// what the console calls.
		static void P2SR_CDECL TeleportCommand( const sdk::CCommand& command );
		static void P2SR_CDECL DriveCommand( const sdk::CCommand& command );
		static void P2SR_CDECL ProjectCommand( const sdk::CCommand& command );
		static void P2SR_CDECL DrawCommand( const sdk::CCommand& command );
		static void P2SR_CDECL EventsCommand( const sdk::CCommand& command );
		static void P2SR_CDECL PauseTraceCommand( const sdk::CCommand& command );
		static void P2SR_CDECL BindsCommand( const sdk::CCommand& command );
		static void P2SR_CDECL VideoModeCommand( const sdk::CCommand& command );
		static void P2SR_CDECL AliasCommand( const sdk::CCommand& command );
		static void P2SR_CDECL EntityFieldCommand( const sdk::CCommand& command );
		static void P2SR_CDECL PaintCommand( const sdk::CCommand& command );
		static void P2SR_CDECL SweepCommand( const sdk::CCommand& command );
		static void P2SR_CDECL CoopCommand( const sdk::CCommand& command );
		static void P2SR_CDECL ClientPlayerCommand( const sdk::CCommand& command );

	private:
		// p2sr_debug_drive's walk.
		struct drive_t {
			std::int32_t m_player{ -1 };
			std::int32_t m_first_tick{ -1 };
			std::int32_t m_ticks{ };
		};

		static bool DriveSource( void* context, std::int32_t tick, player_command_t& command );
		static void pause_trace_frame( void* context, const frame_event_t& event );

		// asks the gate: for what changes something, and for what prints live gameplay.
		bool allowed( const char* command ) const;
		bool readable( const char* command ) const;

		// 0 off, 1 every event but frame, 2 frame too.
		void set_events( int level );
		void set_pause_trace( bool on );

		void on_mode_changed( const mode_changed_event_t& event );

		void print_places( ) const;

		// the entity with that index, or up to limit of that class.
		std::size_t entities_of( const char* wanted, std::int32_t* out, std::size_t limit ) const;

		void print_entity_field( std::int32_t index, const char* wanted, const char* class_name, const char* field );
		void print_paint( const char* what, const vector_t& place );
		void print_coop_sides( );
		void print_coop_end( );
		void print_client_player( ) const;

		EngineBridge&         m_bridge;
		development_gate_fn_t m_gate{ };
		void*                 m_gate_context{ };
		bool                  m_test_launch{ };
		drive_t               m_drive{ };
		int                   m_event_level{ };
		bool                  m_draw{ };
		bool                  m_pause_trace{ };  // p2sr_debug_pause_trace: one line per frame
	};

}
