#pragma once

#include "abi.h"
#include "hook.h"
#include "portal2_context.h"

#include <atomic>
#include <cstddef>
#include <cstdint>

namespace p2sr {

	namespace game {
		struct engine_signatures_t;
	}

	namespace sdk {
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

		// finds the demo player and patches the call that reads a demo's console commands. false, with problem
		// set, when a piece isn't known on this OS or isn't found; nothing stays patched then.
		bool install( const portal2_modules_t& modules, const game::engine_signatures_t& signatures,
		              sdk::IVEngineClient* engine_client, const char*& problem );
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
		// stays 0 where that isn't known.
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
		using read_command_fn_t = const char*(P2SR_THISCALL*)( void* self );

		// CDemoFile::ReadConsoleCommand at the demo player's call: "" while blocked, else the command as the filter
		// leaves it.
		static const char* P2SR_THISCALL_HOOK ReadConsoleCommand( void* self P2SR_EDX );

		// the call at the dem_stop case that gets the slot's client state: counts the end, then gets it.
		using stop_client_fn_t = void*(P2SR_CDECL*)( );
		static void* P2SR_CDECL ReachedStop( );

		// CDemoPlayer::SkipToTick, which every demo_gototick ends in: tells the listener.
		using skip_to_tick_fn_t = void( P2SR_THISCALL* )( void* self, int tick, bool relative, bool pause );
		static void P2SR_THISCALL_HOOK SkipToTick( void* self P2SR_EDX, int tick, bool relative, bool pause );

		// null when the call was patched, else what went wrong.
		const char* patch_read_command( const Module& engine, const game::engine_signatures_t& signatures );
		void        patch_stop( const Module& engine, const game::engine_signatures_t& signatures );

		static DemoPlayer* m_instance;

		// it outlives remove( ): a later patch on top of ours keeps calling it.
		static std::atomic< read_command_fn_t > m_original;
		static std::atomic_bool                 m_blocked;
		static command_filter_fn_t              m_filter;
		static std::atomic< stop_client_fn_t >  m_stop_original;
		static std::atomic< std::uint32_t >     m_ends;
		static void*                            m_filter_context;
		static std::atomic< skip_to_tick_fn_t > m_skip_original;
		static skip_fn_t                        m_skip_listener;
		static void*                            m_skip_context;

		sdk::IVEngineClient* m_engine_client{ };
		sdk::CDemoPlayer*    m_player{ };
		CallSitePatch        m_read_command;
		CallSitePatch        m_stop;
		VmtHook              m_skip;
		bool                 m_installed{ };
	};

}
