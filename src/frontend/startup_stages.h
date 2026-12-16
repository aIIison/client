#pragma once

#include "abi.h"
#include "detour.h"

#include <atomic>
#include <cstddef>
#include <cstdint>

namespace p2sr {

	// the engine's start-up stages (#1226, docs/re/boot.md): every module of
	// the game marks each step of its start-up (and of a map load) with
	// tier0's COM_TimestampedLog( format, ... ), which writes nothing unless
	// the game runs with -profile. tier0 loads with launcher.dll, after the
	// client, so the watch catches it as it is mapped and detours the export
	// before any of its code runs. the boot screen moves its bar and presents
	// at each stage the game's main thread reaches; a stage on any other
	// thread is passed on and nothing else. the detour stays for the
	// session: it formats the message into a stack buffer and hands it to
	// tier0 as "%s", so tier0 writes what it always did. without the export
	// or its moved bytes nothing is hooked and problem( ) says why.
	class StartupStages {
	public:
		// a stage on the main thread: the format string the engine passed
		// (its static text names the stage; borrowed for the call).
		using stage_fn_t = void ( * )( void* context, const char* stage );

		// the longest message passed on to tier0 whole.
		static constexpr std::size_t max_message{ 512 };

		StartupStages( ) = default;
		~StartupStages( );
		StartupStages( const StartupStages& )            = delete;
		StartupStages& operator=( const StartupStages& ) = delete;

		// before the engine loads, on the main thread: watches for tier0.
		// false when the running OS has no values or module loads can't be
		// watched.
		bool install( );
		void remove( );

		// null stops the calls. main thread.
		void set_listener( stage_fn_t listener, void* context ) noexcept;

		bool hooked( ) const noexcept {
			return m_detour.installed( );
		}

		// stages the main thread reached so far.
		std::uint32_t stages( ) const noexcept {
			return m_stages;
		}

		// why nothing is hooked, or null.
		const char* problem( ) const noexcept {
			return m_problem;
		}

	private:
		using log_fn_t = void( P2SR_CDECL* )( const char* format, ... );

		static StartupStages* m_instance;

		static void P2SR_CDECL COM_TimestampedLog( const char* format, ... );
		static void            library_loaded( const char* name, std::uintptr_t base, std::size_t size, void* context );

		void hook( std::uintptr_t tier0 );

		Detour                  m_detour;
		std::atomic< log_fn_t > m_original{ };
		stage_fn_t              m_listener{ };
		void*                   m_listener_context{ };
		std::uint32_t           m_thread{ };  // the main thread's, from install( )
		std::uint32_t           m_stages{ };  // main thread only
		const char*             m_problem{ };
		bool                    m_watching{ };
		std::atomic_bool        m_installed{ };
	};

}
