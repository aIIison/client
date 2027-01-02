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
#include "demos/engine_demo_recorder.h"
#include "demos/setting_stamps.h"
#include "demos/stamp_summary.h"
#include "demos/watched_run.h"
#include "config.h"
#include "events.h"
#include "fake_game/fake_display.h"
#include "fake_game/fake_recorder.h"
#include "fake_game/test_client.h"
#include "hud/crosshair.h"
#include "job_queue.h"
#include "game_modules.h"
#include "os.h"
#include "private_member.h"
#include "run/rules.h"
#include "settings/settings_model.h"
#include "store.h"
#include "test_demo_files.h"
#include "test_support.h"
#include "text.h"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <optional>
#include <string>
#include <vector>

namespace p2sr::tests {
	// ---- Plugin Demo Data -----------------------------------------

	inline void add_message( std::vector< std::uint8_t >& bytes, std::int32_t tick,
	                         const demos::stamp::MessageWriter& message ) {
		add_custom( bytes, tick, message.data( ), message.size( ) );
	}

	// a report's lines, each kept in the list context points at.
	inline void collect_line( void* context, const char* line ) {
		static_cast< std::vector< std::string >* >( context )->push_back( line );
	}

	// the game's engine, loaded from a folder, as the client finds the game: a copy of the test mod's library stands in
	// for it.
	class LoadedEngine {
	public:
		~LoadedEngine( ) {
			os::free_library( m_engine );
		}

		explicit LoadedEngine( const TempFolder& game ) {
			const std::string path = game.file( "bin/" ) + sdk::module_files::engine;
			put_file( path, read_text( P2SR_TEST_MOD_LIBRARY ) );
			m_engine = os::load_library( path.c_str( ) );
		}

		LoadedEngine( const LoadedEngine& )            = delete;
		LoadedEngine& operator=( const LoadedEngine& ) = delete;

	private:
		void* m_engine{ };
	};

	// a folder with a game that runs.
	struct GameFolder {
		std::string file( const char* name ) const {
			return m_folder.file( name );
		}

		TempFolder   m_folder{ "game" };
		LoadedEngine m_engine{ m_folder };
	};

	inline std::int64_t g_stamp_clock{ 1700000000000 };  // 2023-11-14 22:13:20 UTC

	// the stamps' workers.
	inline JobQueue demos::DemoStamps::* g_stamp_hashing{ };
	inline demos::ScriptInputs demos::DemoStamps::* g_stamp_scripts{ };

	template struct private_member_t< g_stamp_hashing, &demos::DemoStamps::m_hashing >;
	template struct private_member_t< g_stamp_scripts, &demos::DemoStamps::m_scripts >;

	// waits until the stamps' workers did everything asked of them so far.
	inline void finish_hashing( demos::DemoStamps& stamps ) {
		( stamps.*g_stamp_hashing ).flush( );
		( stamps.*g_stamp_scripts ).flush( );
	}

	// the demo stamps in a client of their own, in Run mode, with a recorder a test drives. demos' files go in its folder.
	struct stamp_rig_t {
		~stamp_rig_t( ) {
			m_client.stop( );
		}

		stamp_rig_t( ) {
			g_stamp_clock = 1700000000000;
			m_stamps.set_clock( []( ) { return g_stamp_clock; } );
			m_client.set_user_data( m_folder.path( ) );
			m_state.m_interval_per_tick = default_interval_per_tick;
		}

		// the stamps, and these after them. everything that is hashed ahead of a demo is when this returns.
		template < typename... components_t >
		bool start( ) {
			const bool all = m_client.start< demos::EngineDemoRecorder, demos::DemoStamps, components_t... >( );
			flush( );

			// what the rows became at the start is of the menu, and not of the level that loads next.
			m_events.dispatch( frame_event_t{ 0, 0.0f, &m_state } );

			return all;
		}

		void flush( ) {
			finish_hashing( m_stamps );
		}

		// what the stamps said in a file, which has to be signed and valid: otherwise nothing.
		static demos::stamp::report_t read( const std::string& path ) {
			demos::stamp::report_t report;
			const bool             read = demos::stamp::read_file( path, report ) && demos::stamp::valid( report );

			return read ? report : demos::stamp::report_t{ };
		}

		std::optional< GameFolder > m_game_folder{ std::in_place };  // without it the client doesn't know the game's

		TempFolder         m_folder{ "stamps" };
		TestClient         m_client;
		FakeRecorder       m_recorder{ m_client.game( ) };
		demos::DemoStamps& m_stamps{ m_client.get< demos::DemoStamps >( ) };
		Events&            m_events{ m_client.events( ) };
		game_state_t&      m_state{ m_client.game( ).m_state };
	};

	// the same with the crosshair, whose pictures are in crosshairs/ of the folder.
	struct crosshair_stamps_t : stamp_rig_t {
		bool start( ) {
			return stamp_rig_t::start< crosshair::Crosshair >( );
		}

		FakeDisplay m_display{ m_client.client( ) };
	};
}
