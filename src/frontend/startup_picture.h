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

	// which of the client's two pictures stands in for a file that the engine reads for its startup
	// picture.
	enum class startup_picture_t : std::uint8_t {
		none,
		background,  // materials/console/portal2_product_*.vtf
		title,       // materials/vgui/portal2logo.vtf
	};

	// the picture for a file name, with either slash and in any case.
	startup_picture_t startup_picture_of( const char* name ) noexcept;

	// shows the client's own startup picture in place of the game's (docs/re/boot.md): the boot screen's
	// background and mark, so the frames before the boot screen look like its first one. the engine reads
	// both files through the file system's open, which is hooked for the few milliseconds the picture
	// takes, and gets the client's files under those two names. the game's own files are never touched. the
	// main thread drives it, and the hook runs on any thread.
	class StartupPicture {
	public:
		static constexpr std::size_t max_path{ 260 };

		StartupPicture( ) = default;
		~StartupPicture( );
		StartupPicture( const StartupPicture& )            = delete;
		StartupPicture& operator=( const StartupPicture& ) = delete;

		// background and title are the full paths of two VTF files. false when one is too long, or the file
		// system's open slot isn't known on this OS.
		bool install( const char* background, const char* title );
		void remove( );

		// the engine reached a start-up stage (StartupStages), on the main thread.
		void stage( const char* stage );

		// how many times the engine got one of the client's pictures.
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

		// any thread may read these, so they are written before the hook goes in.
		static char                         m_background[ max_path ];
		static char                         m_title[ max_path ];
		static std::atomic< open_ex_fn_t >  m_original;
		static std::atomic< std::uint32_t > m_redirected;

		VmtHook     m_open_ex;
		bool        m_installed{ };
		bool        m_done{ };  // the picture was drawn, or the hook failed
		const char* m_problem{ };
	};

}
