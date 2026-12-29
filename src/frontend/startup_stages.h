#pragma once

#include "module.h"
#include "typed_hook.h"

#include <cstddef>
#include <cstdint>

namespace p2sr {

	// tells the boot screen each step of the engine's start-up (docs/re/boot.md). every module logs its steps with
	// tier0's COM_TimestampedLog( format, ... ), which is detoured as tier0 is mapped, before any of its code runs.
	// tier0 still gets every message. when it can't be hooked, problem( ) says why.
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

		// waits for tier0. call it on the main thread, before the engine loads. false when this OS can't report module
		// loads.
		bool install( );
		void remove( );

		// null stops the calls. main thread only.
		void set_listener( stage_fn_t listener, void* context ) noexcept;

		bool hooked( ) const noexcept {
			return m_COM_TimestampedLog.installed( );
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
		static StartupStages* m_instance;

		static void                                                   COM_TimestampedLog( const char* format, ... );
		static inline Hook< Free< void( const char* format, ... ) > > m_COM_TimestampedLog;

		static void library_loaded( const char* name, std::uintptr_t base, std::size_t size, void* context );

		// detours it in the mapped tier0, or sets the problem.
		void hook( const Module& tier0 );

		stage_fn_t    m_listener{ };
		void*         m_listener_context{ };
		std::uint32_t m_thread{ };  // the main thread's, from install( )
		std::uint32_t m_stages{ };  // main thread only
		const char*   m_problem{ };
		bool          m_watching{ };
	};

}
