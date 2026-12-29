#pragma once

#include "filesystem/file_system.h"
#include "typed_hook.h"

#include <atomic>
#include <cstddef>
#include <cstdint>

namespace p2sr {
	// the stage the engine logs once its startup picture was drawn and freed (docs/re/boot.md).
	inline constexpr const char* startup_picture_end{ "DrawStartupGraphic - Finish" };

	// which of the client's two pictures stands in for a file that the engine reads for its startup
	// picture.
	enum class startup_picture_t : std::uint8_t {
		none,
		background,  // materials/console/portal2_product_*.vtf
		title,       // materials/vgui/portal2logo.vtf
	};

	// the picture for a file name, with either slash and in any case.
	startup_picture_t startup_picture_of( const char* name ) noexcept;

	// shows the client's own startup picture in place of the game's (docs/re/boot.md), so the frames before the boot
	// screen look like its first one. the file system's open is hooked while the engine reads the two files, and gives
	// it the client's; the game's own are never touched. the main thread drives it, the hook runs on any.
	class StartupPicture {
	public:
		static constexpr std::size_t max_path{ 260 };

		StartupPicture( ) = default;
		~StartupPicture( );
		StartupPicture( const StartupPicture& )            = delete;
		StartupPicture& operator=( const StartupPicture& ) = delete;

		// background and title are the full paths of two VTF files. false when one is too long.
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
		static void* OpenEx( sdk::IFileSystem* files, const char* name, const char* options, unsigned flags,
		                     const char* path_id, char** resolved );

		using open_ex_t = void*( sdk::IFileSystem* files, const char* name, const char* options, unsigned flags,
		                         const char* path_id, char** resolved );
		static inline Hook< open_ex_t > m_OpenEx;

		void hook( );

		// any thread may read these, so they are written before the hook goes in.
		static char                         m_background[ max_path ];
		static char                         m_title[ max_path ];
		static std::atomic< std::uint32_t > m_redirected;

		bool        m_installed{ };
		bool        m_done{ };  // the picture was drawn, or the hook failed
		const char* m_problem{ };
	};

}
