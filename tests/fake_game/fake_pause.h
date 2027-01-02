#pragma once

#include "abi.h"
#include "client.h"
#include "module.h"
#include "pause_takeover.h"

#include "../private_member.h"

#include <algorithm>
#include <iterator>

namespace p2sr::tests {
	// -- what the takeover of the game's pause keeps to itself --

	using pause_hook_t = Hook< void( sdk::CBaseModPanel* panel ) >;

	inline pause_hook_t*     g_pause_hook{ };
	inline sdk::IEngineVGui* PauseTakeover::* g_engine_vgui{ };

	template struct private_member_t< g_pause_hook, &PauseTakeover::m_OnGameUIActivated >;
	template struct private_member_t< g_engine_vgui, &PauseTakeover::m_engine_vgui >;

	// the game's pause, for programs without the game's. while it is there a client's panels can pause, which they ask for
	// with gameui_activate, and the test says when the game did it.
	class FakePause {
	public:
		~FakePause( ) {
			m_takeover.*g_engine_vgui = nullptr;
			g_pause_hook->remove( );
		}

		explicit FakePause( const Client& client ) : m_takeover{ client.get< PauseTakeover >( ) } {
			std::fill( std::begin( m_methods ), std::end( m_methods ), reinterpret_cast< void* >( &read_visible ) );
			m_takeover.*g_engine_vgui = reinterpret_cast< sdk::IEngineVGui* >( &m_game_ui );

			// any function will do for the one it takes over: nothing calls it.
			g_pause_hook->install_in_object< &PauseTakeover::OnGameUIActivated >( { m_methods },
			                                                                      Module::containing( m_methods[ 0 ] ) );
		}

		FakePause( const FakePause& )            = delete;
		FakePause& operator=( const FakePause& ) = delete;

		// the game is paused, with its own UI up for it.
		void set_paused( bool paused ) noexcept {
			m_game_ui.m_visible = paused;
		}

	private:
		struct game_ui_t {
			void** m_vtable;
			bool   m_visible;
		};

		static bool __fastcall read_visible( game_ui_t* game_ui, __edx ) {
			return game_ui->m_visible;
		}

		PauseTakeover& m_takeover;
		void*          m_methods[ 32 ]{ };
		game_ui_t      m_game_ui{ m_methods, false };
	};
}
