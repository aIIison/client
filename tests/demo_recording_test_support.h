#pragma once

#include "client.h"
#include "config.h"
#include "demos/demo_folder.h"
#include "demos/demos.h"
#include "demos/engine_demo_recorder.h"
#include "events.h"
#include "fake_game/fake_recorder.h"
#include "fake_game/test_client.h"
#include "fullgame/fullgame.h"
#include "private_member.h"
#include "store.h"
#include "test_demo_files.h"
#include "test_support.h"

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

// automatic demos with a recorder a test drives, for the tests of what they record.
namespace p2sr::tests {
	inline std::int64_t g_clock{ 1700000000 };

	// automatic demos in a client of their own. the game records in demos/recording of the player's folder.
	struct recording_rig_t {
		~recording_rig_t( ) {
			m_client.stop( );
		}

		explicit recording_rig_t( const char* name ) : m_folder( name ) {
			// each test starts at the same time, whichever ran before it.
			g_clock = 1700000000;
			m_demos.set_clock( []( ) { return g_clock; } );

			m_recorder.m_start = demo_bytes( "sp_a1_intro2", 565 );
			m_client.set_user_data( m_user.c_str( ) );
		}

		// the game starts with the client. keep is "Demos to keep": 0 keeps all.
		bool start( std::int32_t keep = 0 ) {
			return m_store.open( m_user.c_str( ) ) && set_keep( keep ) &&
			       m_client.start< demos::EngineDemoRecorder, demos::Demos >( );
		}

		bool set_keep( std::int32_t keep ) {
			Config& config = m_client.config( );
			demos::keep_setting( config );

			return config.set_integer( config.find( "demos_keep" ), keep );
		}

		// the store's writes land; then the next prune sees them.
		void reopen_store( ) {
			m_store.close( );
			m_store.open( m_user.c_str( ) );
		}

		// what is in the demos folder beside the one the game records in.
		std::vector< std::string > filed( ) const {
			std::vector< std::string > names = names_in( m_root / "demos" );
			names.erase( std::remove( names.begin( ), names.end( ), demos::recording_folder ), names.end( ) );

			return names;
		}

		TempFolder                  m_folder;
		const std::filesystem::path m_root{ std::filesystem::u8path( m_folder.path( ) ) };
		const std::filesystem::path m_recording{ m_root / "demos" / demos::recording_folder };
		const std::string           m_user{ m_root.u8string( ) };
		TestClient                  m_client;
		FakeRecorder                m_recorder{ m_client.game( ) };
		Events&                     m_events{ m_client.events( ) };
		Store&                      m_store{ m_client.store( ) };
		demos::Demos&               m_demos{ m_client.get< demos::Demos >( ) };
	};
}
