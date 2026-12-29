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
#include "run/rules.h"
#include "settings/settings_model.h"
#include "store.h"
#include "test_demo_files.h"
#include "text.h"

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
}
