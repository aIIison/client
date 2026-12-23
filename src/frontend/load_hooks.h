#pragma once

#include "abi.h"
#include "events.h"
#include "hook.h"

#include <cstddef>
#include <cstdint>

namespace p2sr {

	// what the engine says about a load, for whoever shows something during it. every call comes on the
	// game thread, inside the load, with no frame in between. any of them may be null.
	struct load_listener_t {
		// the loading screen went up. level is the name the engine loads, only good for this call, and may
		// be null. local_server: this process runs the server.
		void ( *m_started )( void* context, const char* level, bool local_server );

		// the load reached a stage of the engine's progress enum, 0 to 26. the engine repaints for it
		// afterwards.
		void ( *m_progress )( void* context, std::int32_t stage );

		// the loading screen came down, and the first playable frame follows.
		void ( *m_finished )( void* context );

		void* m_context;
	};

	// tells its listeners about every load, through the engine's loading screen methods on IEngineVGui,
	// which it hooks: OnLevelLoadingStarted, OnLevelLoadingFinished and UpdateProgressBar
	// (docs/re/frontend.md, "The load hooks"). everything in the client that follows loads shares these
	// hooks. the engine calls the methods only for a load, so they cost nothing otherwise. when they can't
	// go in, the stock loading screen works as ever and problem( ) says why.
	class LoadHooks {
	public:
		static constexpr std::size_t max_listeners{ 4 };

		// whether this OS has the slots it needs.
		static bool supported( ) noexcept;

		LoadHooks( ) = default;
		~LoadHooks( );
		LoadHooks( const LoadHooks& )            = delete;
		LoadHooks& operator=( const LoadHooks& ) = delete;

		// hooks the methods at the next frame, when the engine is there. false on an unsupported OS, or
		// while another LoadHooks has them.
		bool install( Events& events );
		void remove( );

		// false when there is no room, or the listener has no function at all.
		bool add_listener( const load_listener_t& listener ) noexcept;
		void remove_listener( void* context ) noexcept;

		// whether the three methods are hooked.
		bool hooked( ) const noexcept {
			return m_hooked;
		}

		// whether a load runs.
		bool loading( ) const noexcept {
			return m_loading;
		}

		// why nothing is hooked, or null.
		const char* problem( ) const noexcept {
			return m_problem;
		}

	private:
		using started_fn_t  = void( P2SR_THISCALL* )( void* self, const char* level, bool local_server );
		using finished_fn_t = void( P2SR_THISCALL* )( void* self );
		using progress_fn_t = void( P2SR_THISCALL* )( void* self, std::int32_t stage );

		static LoadHooks* m_instance;

		static void P2SR_THISCALL_HOOK OnLevelLoadingStarted( void* self P2SR_EDX, const char* level,
		                                                      bool local_server );
		static void P2SR_THISCALL_HOOK OnLevelLoadingFinished( void* self P2SR_EDX );
		static void P2SR_THISCALL_HOOK UpdateProgressBar( void* self P2SR_EDX, std::int32_t stage );

		void on_frame( const frame_event_t& event );

		// hooks all three methods. false, with the problem set, when it can't.
		bool hook( ) noexcept;

		Events*         m_events{ };
		VmtHook         m_started;
		VmtHook         m_finished;
		VmtHook         m_progress;
		load_listener_t m_listeners[ max_listeners ]{ };
		std::size_t     m_listener_count{ };
		const char*     m_problem{ };
		bool            m_hooked{ };
		bool            m_loading{ };
	};

}
