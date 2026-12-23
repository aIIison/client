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

	// a development command that changes something asks this first, with its name; false: it does nothing.
	using development_gate_fn_t = bool ( * )( void* context, const char* command );

	// the bridge's p2sr_debug_* console commands: checks run by hand or by the test scripts. the ones that only print
	// work in every mode. game thread only.
	class DebugCommands {
	public:
		explicit DebugCommands( EngineBridge& bridge ) : m_bridge{ bridge } {
		}

		// null: the commands always act.
		void set_gate( development_gate_fn_t gate, void* context ) noexcept {
			m_gate         = gate;
			m_gate_context = context;
		}

		void add( );
		void add_coop( );

		// p2sr_debug_drive and p2sr_debug_events end with the bridge's hooks.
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

	private:
		// p2sr_debug_drive's walk.
		struct drive_t {
			std::int32_t m_player{ -1 };
			std::int32_t m_first_tick{ -1 };
			std::int32_t m_ticks{ };
		};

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

		static bool DriveSource( void* context, std::int32_t tick, player_command_t& command );
		static void pause_trace_frame( void* context, const frame_event_t& event );

		// asks the gate.
		bool allowed( const char* command ) const;

		// 0 off, 1 every event but frame, 2 frame too.
		void set_events( int level );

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
		drive_t               m_drive{ };
		int                   m_event_level{ };
		bool                  m_draw{ };
		bool                  m_pause_trace{ };  // p2sr_debug_pause_trace: one line per frame
	};

}
