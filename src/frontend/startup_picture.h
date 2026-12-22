#pragma once

#include "abi.h"
#include "hook.h"

#include <atomic>
#include <cstddef>
#include <cstdint>

namespace p2sr {

	namespace sdk {
		class IFileSystem;
	}

	// the game's startup picture (docs/re/boot.md): which of the
	// client's two pictures stands in for a file the engine's
	// SetupStartupGraphic or its material reads. the name may use either
	// slash and any case.
	enum class startup_picture_t : std::uint8_t {
		none,
		background,  // materials/console/portal2_product_*.vtf
		title,       // materials/vgui/portal2logo.vtf
	};

	startup_picture_t startup_picture_of( const char* name ) noexcept;

	// shows the client's own startup picture in place of the game's: the
	// boot screen's background and mark, so the frames the engine draws
	// before the boot screen presents look like its first one. the engine
	// reads the pictures through the file system's open (its own ReadFile
	// and the material system's texture load both end there), so for the
	// few milliseconds between the stage that starts SetupStartupGraphic
	// and the one that ends DrawStartupGraphic that open is hooked and
	// hands those two names the client's files. the game install is never
	// touched. main thread drives it; the hook runs on any thread.
	class StartupPicture {
	public:
		static constexpr std::size_t max_path{ 260 };

		StartupPicture( ) = default;
		~StartupPicture( );
		StartupPicture( const StartupPicture& )            = delete;
		StartupPicture& operator=( const StartupPicture& ) = delete;

		// the two pictures' full paths (VTF files). false when a path is
		// too long or the file system's open slot isn't known on this OS.
		bool install( const char* background, const char* title );
		void remove( );

		// an engine start-up stage (StartupStages), on the main thread.
		void stage( const char* stage );

		// files handed the client's pictures so far.
		std::uint32_t redirected( ) const noexcept {
			return m_redirected.load( std::memory_order_relaxed );
		}

		// why it didn't hook, or null.
		const char* problem( ) const noexcept {
			return m_problem;
		}

	private:
		using open_ex_fn_t = void*(P2SR_THISCALL*)( void* self, const char* name, const char* options, unsigned flags,
		                                            const char* path_id, char** resolved );

		static void* P2SR_THISCALL_HOOK OpenEx( void* self P2SR_EDX, const char* name, const char* options,
		                                        unsigned flags, const char* path_id, char** resolved );

		void hook( );

		// read by the hook on any thread: written before it goes in.
		static char                         m_background[ max_path ];
		static char                         m_title[ max_path ];
		static std::atomic< open_ex_fn_t >  m_original;
		static std::atomic< std::uint32_t > m_redirected;

		VmtHook     m_open_ex;
		bool        m_installed{ };
		bool        m_done{ };
		const char* m_problem{ };
	};

}
