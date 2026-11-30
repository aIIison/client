#pragma once

#include "abi.h"
#include "events.h"
#include "hook.h"

#include <cstddef>
#include <cstdint>

namespace p2sr {

	// what the engine says about one load, for whoever shows something
	// during it. every call is on the game's main thread, inside the load:
	// no frame runs between them. any function may be null.
	struct load_listener_t {
		// the loading plaque went up. level is the name the engine loads
		// (borrowed for the call, may be null); local_server is true when
		// this process runs the server (single player, a coop host).
		void ( *m_started )( void* context, const char* level, bool local_server );

		// the load reached a stage of the engine's progress enum (0 to 26),
		// before the engine repaints for it.
		void ( *m_progress )( void* context, std::int32_t stage );

		// the loading plaque came down; the first playable frame follows.
		void ( *m_finished )( void* context );

		void* m_context;
	};

	// whether the engine's own progress update runs for this stage. the
	// update repaints and presents the loading screen, so a fix that limits
	// those repaints (#146's load_progress_fps) filters them here instead
	// of hooking the same method a second time.
	using progress_filter_fn_t = bool ( * )( void* context, std::int32_t stage );

	// the engine's loading screen methods on IEngineVGui (VEngineVGui001):
	// OnLevelLoadingStarted, OnLevelLoadingFinished and UpdateProgressBar
	// (docs/re/frontend.md, "The load hooks"). frontend/ owns these hooks
	// and hands each call to its listeners, then to the engine, so the
	// client's loading screen and a load fix share them. the hooks go in at
	// the first frame, once the engine is there; until a load runs they cost
	// nothing, and outside a load the engine never calls them. without the
	// interface or its slots nothing is hooked, the stock loading screen
	// works as before and problem( ) says why.
	class LoadHooks {
	public:
		static constexpr std::size_t max_listeners{ 4 };

		// true when the running OS has the slots.
		static bool supported( ) noexcept;

		LoadHooks( ) = default;
		~LoadHooks( );
		LoadHooks( const LoadHooks& )            = delete;
		LoadHooks& operator=( const LoadHooks& ) = delete;

		// hooks at the next frame. false on an unsupported OS or while
		// another LoadHooks has the methods.
		bool install( Events& events );
		void remove( );

		// false when the table is full or a function pointer is missing.
		bool add_listener( const load_listener_t& listener ) noexcept;
		void remove_listener( void* context ) noexcept;

		// null lets every update through, as the engine does. on the game
		// thread, like the engine's calls.
		void set_progress_filter( progress_filter_fn_t filter, void* context ) noexcept;

		// the three methods are hooked.
		bool hooked( ) const noexcept {
			return m_hooked;
		}

		// a load is between its start and its finish.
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

		static void P2SR_THISCALL_HOOK OnLevelLoadingStarted( void* self P2SR_EDX, const char* level, bool local_server );
		static void P2SR_THISCALL_HOOK OnLevelLoadingFinished( void* self P2SR_EDX );
		static void P2SR_THISCALL_HOOK UpdateProgressBar( void* self P2SR_EDX, std::int32_t stage );

		static void on_frame( void* context, const frame_event_t& event );

		bool hook( ) noexcept;

		Events*              m_events{ };
		VmtHook              m_started;
		VmtHook              m_finished;
		VmtHook              m_progress;
		load_listener_t      m_listeners[ max_listeners ]{ };
		std::size_t          m_listener_count{ };
		progress_filter_fn_t m_filter{ };
		void*                m_filter_context{ };
		const char*          m_problem{ };
		bool                 m_hooked{ };
		bool                 m_loading{ };
	};

}
