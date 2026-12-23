#pragma once

#include "abi.h"
#include "detour.h"

#include <atomic>
#include <cstddef>
#include <cstdint>

namespace p2sr {

	// tells the boot screen each step of the engine's start-up (docs/re/boot.md). every module of the game
	// logs its steps with tier0's COM_TimestampedLog( format, ... ), which writes nothing without -profile.
	// tier0 loads after the client, so the export is detoured as it is mapped, before any of its code runs,
	// and stays so for the session. tier0 still gets every message. when it can't be hooked, problem( )
	// says why.
	class StartupStages {
	public:
		// the main thread reached a stage. stage is the format string the engine passed, only good for this
		// call.
		using stage_fn_t = void ( * )( void* context, const char* stage );

		// the longest message tier0 still gets whole.
		static constexpr std::size_t max_message{ 512 };

		StartupStages( ) = default;
		~StartupStages( );
		StartupStages( const StartupStages& )            = delete;
		StartupStages& operator=( const StartupStages& ) = delete;

		// waits for tier0. call it on the main thread, before the engine loads. false when this OS has no
		// values, or can't report module loads.
		bool install( );
		void remove( );

		// null stops the calls. main thread only.
		void set_listener( stage_fn_t listener, void* context ) noexcept;

		bool hooked( ) const noexcept {
			return m_detour.installed( );
		}

		// how many stages the main thread reached so far.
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

		// detours the export of the mapped tier0, or sets the problem.
		void hook( std::uintptr_t tier0 );

		Detour                  m_detour;
		std::atomic< log_fn_t > m_original{ };
		stage_fn_t              m_listener{ };
		void*                   m_listener_context{ };
		std::uint32_t           m_thread{ };  // the main thread's, from install( )
		std::uint32_t           m_stages{ };  // main thread only
		const char*             m_problem{ };
		bool                    m_watching{ };
	};

}
