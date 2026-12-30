#pragma once

#include "boards/board_runs.h"
#include "demo_files/demo_carried.h"
#include "demos/demo_commands.h"
#include "demo_files/demo_entities.h"
#include "demo_files/demo_lag.h"
#include "demo_files/demo_positions.h"
#include "demo_files/demo_reader.h"
#include "demo_files/demo_runner.h"
#include "demo_files/demo_signals.h"
#include "demos/demo_signature.h"
#include "demos/demo_timing.h"
#include "demo_files/demo_usercmds.h"
#include "demos/demo_values.h"
#include "demos/demo_stamps.h"
#include "demos/demo_start.h"
#include "demos/demos.h"
#include "demos/stamp_summary.h"
#include "demos/watched_run.h"
#include "config.h"
#include "events.h"
#include "os.h"
#include "run/rules.h"
#include "settings/settings_model.h"
#include "store.h"
#include "test_demo_files.h"
#include "text.h"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace p2sr::tests {
	// ---- Plugin Demo Data -----------------------------------------

	// one custom data frame as the recorder writes it: a callback, the
	// cursor, then the message.
	inline void add_custom( std::vector< std::uint8_t >& bytes, std::int32_t tick, const std::uint8_t* data,
	                        std::size_t size, std::int32_t callback = 0 ) {
		add_frame( bytes, sdk::dem_customdata, tick );
		add_int( bytes, callback );
		add_int( bytes, static_cast< std::int32_t >( demos::stamp::cursor_bytes + size ) );
		bytes.insert( bytes.end( ), demos::stamp::cursor_bytes, 0 );

		if( size )
			bytes.insert( bytes.end( ), data, data + size );
	}

	inline void add_message( std::vector< std::uint8_t >& bytes, std::int32_t tick,
	                         const demos::stamp::MessageWriter& message ) {
		add_custom( bytes, tick, message.data( ), message.size( ) );
	}

	// a report's lines, each kept in the list context points at.
	inline void collect_line( void* context, const char* line ) {
		static_cast< std::vector< std::string >* >( context )->push_back( line );
	}

	// what the stamps write, kept as the frames of one demo file at a time.
	class FakeSink final : public demos::StampSink {
	public:
		bool ready( ) override {
			return m_takes;
		}

		bool write( const void* data, std::size_t size ) override {
			if( m_refuses )
				return false;

			add_custom( m_bytes, m_tick, static_cast< const std::uint8_t* >( data ), size );
			++m_writes;

			for( const demos::stamp::MessageWriter& next : std::exchange( m_after_next, { } ) )
				add_custom( m_bytes, m_tick, next.data( ), next.size( ) );

			return true;
		}

		bool visit_variables( variable_fn_t visit, void* context ) override {
			if( !m_variables )
				return m_lists;

			visit( context, "sv_cheats", "0" );
			visit( context, "fps_max", "300" );

			return m_lists;
		}

		void set_variable_listener( variable_fn_t listener, void* context ) override {
			m_listener = listener;
			m_context  = context;
		}

		void set_file_listener( const file_listener_t& listener ) override {
			m_files = listener;
		}

		// the engine opens a file for the level.
		void open( ) {
			m_bytes = demo_bytes( "sp_a1_intro3", 60 );
			m_files.m_ready( m_files.m_context );
		}

		// the level ends or the recording stops, then the engine writes its stop and closes the file at path.
		void close( const std::string& path, bool continues ) {
			if( m_files.m_closing )
				m_files.m_closing( m_files.m_context, continues );

			add_frame( m_bytes, sdk::dem_stop, m_tick );
			write_file( path, std::string( m_bytes.begin( ), m_bytes.end( ) ) );
			m_files.m_closed( m_files.m_context, path.c_str( ), continues );
		}

		std::vector< std::uint8_t > m_bytes;
		std::int32_t                m_tick{ };
		bool                        m_takes{ true };  // false: a level change winds the file down
		bool                        m_refuses{ };     // the engine doesn't take a write
		std::size_t                 m_writes{ };
		bool                        m_variables{ true };  // false: every variable is at its default
		bool                        m_lists{ true };      // false: the game's variables can't be listed

		std::vector< demos::stamp::MessageWriter > m_after_next;  // these follow the next message in the file
		variable_fn_t                              m_listener{ };
		void*                                      m_context{ };
		file_listener_t                            m_files{ };
	};

	inline std::int64_t g_stamp_clock{ 1700000000000 };  // 2023-11-14 22:13:20 UTC

	// what every stamp test installs with: its events, the sink, and Run mode.
	inline demos::stamps_sources_t stamp_sources( Events& events, FakeSink& sink ) {
		demos::stamps_sources_t sources{ };
		sources.m_events         = &events;
		sources.m_sink           = &sink;
		sources.m_version        = "test";
		sources.m_client_library = os::executable_path( );
		sources.m_state          = []( void*, demos::stamp_state_t& state ) { state.m_mode = run_mode_t::run; };

		return sources;
	}
}
