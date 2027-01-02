#pragma once

#include "abi.h"
#include "demo_player.h"
#include "engine/demo.h"
#include "engine/engine_client.h"
#include "fake_game.h"

#include "../fake_object.h"
#include "../private_member.h"

#include <atomic>
#include <cstdint>

namespace p2sr::tests {
	// -- what the client's demo player keeps to itself --

	inline sdk::IVEngineClient* DemoPlayer::* g_demo_client{ };
	inline sdk::CDemoPlayer* DemoPlayer::* g_demo_object{ };
	inline std::atomic_bool*               g_demo_blocked{ };

	template struct private_member_t< g_demo_client, &DemoPlayer::m_engine_client >;
	template struct private_member_t< g_demo_object, &DemoPlayer::m_player >;
	template struct private_member_t< g_demo_blocked, &DemoPlayer::m_blocked >;

	// the game's demo player while this is there, with a demo that is where the test says. only one at a time.
	class FakeDemoPlayer {
	public:
		~FakeDemoPlayer( ) {
			m_game.m_demo_player = nullptr;
		}

		explicit FakeDemoPlayer( FakeGame& game ) : m_game{ game } {
			auto* const client = reinterpret_cast< sdk::IVEngineClient* >( &m_client );
			auto* const object = reinterpret_cast< sdk::CDemoPlayer* >( &m_object );

			m_tick     = 0;
			m_skipping = false;

			*( &client->GetDemoPlaybackTick ).m_slot = reinterpret_cast< void* >( &tick );
			*( &object->IsSkipping ).m_slot          = reinterpret_cast< void* >( &skipping );

			m_player.*g_demo_client = client;
			m_player.*g_demo_object = object;
			m_game.m_demo_player    = &m_player;
		}

		FakeDemoPlayer( const FakeDemoPlayer& )            = delete;
		FakeDemoPlayer& operator=( const FakeDemoPlayer& ) = delete;

		// the console commands that the demo carries are held.
		bool blocked( ) const noexcept {
			return *g_demo_blocked;
		}

		static inline std::int32_t m_tick{ };      // the demo's own
		static inline bool         m_skipping{ };  // ahead to a tick

	private:
		static int __fastcall tick( void*, __edx ) {
			return m_tick;
		}

		static bool __fastcall skipping( void*, __edx ) {
			return m_skipping;
		}

		static inline void* m_table[ 128 ]{ };

		void**     m_client{ hidden_table( m_table ) };
		void**     m_object{ hidden_table( m_table ) };
		DemoPlayer m_player;
		FakeGame&  m_game;
	};
}
