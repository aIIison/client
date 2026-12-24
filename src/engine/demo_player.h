#pragma once

#include "typed_hook.h"

#include <atomic>
#include <cstdint>

namespace p2sr {

	namespace sdk {
		struct CClientState;
		class CDemoFile;
		class CDemoPlayer;
		class IVEngineClient;
	}

	// the engine's demo player (docs/re/demo_playback.md), for features/demos: the playing demo's own tick, whether it
	// is skipping to a tick (demo_gototick), and a filter on the console commands it carries. the engine bridge owns
	// it; game thread only.
	class DemoPlayer {
	public:
		DemoPlayer( ) = default;
		~DemoPlayer( );
		DemoPlayer( const DemoPlayer& )            = delete;
		DemoPlayer& operator=( const DemoPlayer& ) = delete;

		// finds the demo player and hooks the call that reads a demo's console commands. false, with problem set, when
		// one of them isn't found; nothing stays hooked then. problem can also name a piece it does without.
		bool install( sdk::IVEngineClient* engine_client, const char*& problem );
		void remove( );

		bool installed( ) const noexcept {
			return m_installed;
		}

		// the playing demo's tick (IVEngineClient::GetDemoPlaybackTick). it means something only while a demo plays and
		// no map loads.
		std::int32_t playback_tick( ) const;

		// a demo_gototick is skipping ahead (CDemoPlayer::IsSkipping).
		bool skipping( ) const;

		// called on the game thread when a skip starts, which can be over within the same frame.
		using skip_fn_t = void ( * )( void* context );
		static void set_skip_listener( skip_fn_t listener, void* context ) noexcept {
			m_skip_listener = listener;
			m_skip_context  = context;
		}

		// how many demos played to their stop frame: the engine's own end, never stopdemo, a disconnect, a map or quit.
		// stays 0 when that wasn't found.
		std::uint32_t ends( ) const noexcept {
			return m_ends.load( std::memory_order_relaxed );
		}

		// while blocked, every console command the playing demo carries (dem_consolecmd) is read and dropped instead of
		// run.
		void set_commands_blocked( bool blocked ) noexcept {
			m_blocked.store( blocked, std::memory_order_relaxed );
		}

		// while not blocked, the filter gives the line to run in place of each console command the demo carries: the
		// line itself, "" for nothing, or a line of its own that lives until its next call. null for no filter.
		using command_filter_fn_t = const char* (*)( void* context, const char* line ) noexcept;
		static void set_command_filter( command_filter_fn_t filter, void* context ) noexcept {
			m_filter         = filter;
			m_filter_context = context;
		}

	private:
		// at the demo player's call: "" while blocked, else the command as the filter leaves it.
		static const char* ReadConsoleCommand( sdk::CDemoFile* file );

		// at its call where the demo ends: counts the end.
		static sdk::CClientState* GetBaseLocalClient( );

		// tells the listener.
		static void SkipToTick( sdk::CDemoPlayer* player, int tick, bool relative, bool pause );

		static inline Hook< const char*( sdk::CDemoFile* ) >                                 m_ReadConsoleCommand;
		static inline Hook< Free< sdk::CClientState*( ) > >                                  m_GetBaseLocalClient;
		static inline Hook< void( sdk::CDemoPlayer*, int tick, bool relative, bool pause ) > m_SkipToTick;

		// the steps of install( ). the first is null when the call was hooked, else what went wrong.
		const char* hook_console_commands( );
		bool        hook_end( );

		static DemoPlayer* m_instance;

		static std::atomic_bool             m_blocked;
		static command_filter_fn_t          m_filter;
		static void*                        m_filter_context;
		static std::atomic< std::uint32_t > m_ends;
		static skip_fn_t                    m_skip_listener;
		static void*                        m_skip_context;

		sdk::IVEngineClient* m_engine_client{ };
		sdk::CDemoPlayer*    m_player{ };
		bool                 m_installed{ };
	};

}
