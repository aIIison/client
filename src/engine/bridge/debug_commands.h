#pragma once

#include "bridge_types.h"
#include "events.h"
#include "game_state.h"

#include <cstddef>
#include <cstdint>

namespace p2sr {
	class Report;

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

		void add( );
		void add_coop( );

		// the drawing, a drive, a fade or the client player's view is on.
		bool on( ) const noexcept;

		void report( Report& report ) const;

		// ends those and both logs; false when nothing went on.
		bool stop( );

		// whether p2sr_debug_draw draws, and this frame's drawing.
		bool drawing( ) const noexcept {
			return m_draw;
		}

		void draw_frame( ) noexcept;

		// the fades end with the level.
		void level_end( ) noexcept {
			m_faded[ 0 ] = m_faded[ 1 ] = false;
		}

		// p2sr_debug_fade trace: a line for each player, once the frame's fades are set.
		void trace_fades( );

		// what the console calls.
		static void teleport_command( const sdk::CCommand& command );
		static void drive_command( const sdk::CCommand& command );
		static void project_command( const sdk::CCommand& command );
		static void draw_command( const sdk::CCommand& command );
		static void events_command( const sdk::CCommand& command );
		static void pause_trace_command( const sdk::CCommand& command );
		static void binds_command( const sdk::CCommand& command );
		static void video_mode_command( const sdk::CCommand& command );
		static void alias_command( const sdk::CCommand& command );
		static void entity_field_command( const sdk::CCommand& command );
		static void paint_command( const sdk::CCommand& command );
		static void sweep_command( const sdk::CCommand& command );
		static void coop_command( const sdk::CCommand& command );
		static void client_player_command( const sdk::CCommand& command );
		static void finished_courses_command( const sdk::CCommand& command );
		static void fade_command( const sdk::CCommand& command );

	private:
		// "human", "debug", or "client" for one of the client's features.
		const char* source_word( std::int32_t player ) const noexcept;

		// p2sr_debug_drive's walk.
		struct drive_t {
			std::int32_t m_player{ -1 };
			std::int32_t m_first_tick{ -1 };
			std::int32_t m_ticks{ };
			bool         m_placed{ };  // stands at m_place instead of walking
			vector_t     m_place{ };
		};

		static bool drive_source( void* context, std::int32_t tick, player_command_t& command );
		static void pause_trace_frame( void* context, const frame_event_t& event );

		// asks the gate: for what changes something, and for what prints live gameplay.
		bool allowed( const char* command ) const;
		bool readable( const char* command ) const;

		// 0 off, 1 every event but frame, 2 frame too.
		void set_events( int level );
		void set_pause_trace( bool on );

		void print_places( ) const;

		// the entity with that index, or up to limit of that class.
		std::size_t entities_of( const char* wanted, std::int32_t* out, std::size_t limit ) const;

		void print_entity_field( std::int32_t index, const char* wanted, const char* class_name, const char* field );
		void print_paint( const char* what, const vector_t& place );
		void print_coop_sides( );
		void print_coop_end( );
		void print_client_player( ) const;
		void print_fade( std::int32_t player ) const;

		EngineBridge&         m_bridge;
		development_gate_fn_t m_gate{ };
		void*                 m_gate_context{ };
		bool                  m_test_launch{ };
		drive_t               m_drive{ };
		int                   m_event_level{ };
		bool                  m_draw{ };
		bool                  m_courses{ };      // p2sr_debug_finished_courses set the hub's
		bool                  m_pause_trace{ };  // p2sr_debug_pause_trace: one line per frame
		bool                  m_faded[ 2 ]{ };   // the players p2sr_debug_fade faded out
		bool                  m_fade_trace{ };
	};

}
