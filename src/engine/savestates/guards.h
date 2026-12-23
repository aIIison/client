#pragma once

#include "pin_set.h"

#include <cstddef>
#include <cstdint>

// what a savestate refers to outside the memory it copies: open files, wait objects, sounds, videos, Steam callbacks,
// Direct3D objects. each guard keeps those alive while a savestate needs them (docs/re/savestates.md, "Guards").
// adapted from ChocolateLoading (MIT, Copyright (c) 2026 Blenderiste09; see THIRD_PARTY_NOTICES.md).
namespace p2sr::savestates::guards {

	// a module was mapped (os::watch_library_loads): the guard that watches
	// it hooks it now, before anything of it exists.
	void library_loaded( const char* name, std::uintptr_t base, std::size_t size );

	// every module has initialised itself: the guards that couldn't hook
	// theirs as it was mapped (Linux, where a vtable isn't there yet then).
	void modules_ready( );

	// the game's files, and on Windows its wait objects, hooked before the engine makes one.
	bool install_files( );

	void on_save( std::size_t slot );         // with the other threads running
	void before_restore( std::size_t slot );  // likewise, before the copy
	void after_restore( std::size_t slot );
	void on_drop( std::size_t slot );

	// why the savestates can't outlive a level change; null when they can.
	const char* level_change_blocker( );

	// every Direct3D object slot's savestate refers to is still alive: false
	// after a device reset (alt-tab in fullscreen, a video mode change).
	bool graphics_intact( std::size_t slot );
	bool graphics_tracked( ) noexcept;

	// the per-guard parts, in guard_*.cpp.
	namespace sound {
		bool hook( std::uintptr_t base, std::size_t size );
		bool hooked( ) noexcept;
		void on_save( std::size_t slot );
		void before_restore( std::size_t slot );
		void after_restore( std::size_t slot );
		void on_drop( std::size_t slot );
	}

	namespace video {
		bool hook( std::uintptr_t base );
		bool hooked( ) noexcept;
		void on_save( std::size_t slot );
		void before_restore( std::size_t slot );
		void after_restore( std::size_t slot );
		void on_drop( std::size_t slot );
	}

	namespace steam {
		bool hook( std::uintptr_t base );
		bool hooked( ) noexcept;
		void on_save( std::size_t slot );
		void before_restore( std::size_t slot );
		void after_restore( std::size_t slot );
		void on_drop( std::size_t slot );
	}

	namespace files {
		bool install( );
		bool intact( ) noexcept;

		// around a copy of the memory, from before the other threads are stopped: the handles go with it, as a thread
		// that runs on can open or close one at once.
		void lock( );
		void unlock( );

		// savestates::file_closing and file_closed: the savestates that still write into the file.
		void        closing_next( ) noexcept;
		slot_mask_t closed( const char* path );

		void pin( std::size_t slot );        // a save: the savestate needs every handle open now
		void switch_to( std::size_t slot );  // a load: the savestate's handles are the open ones

		void on_save( std::size_t slot );
		void after_restore( std::size_t slot );
		void on_drop( std::size_t slot );
	}

	namespace graphics {
		bool hook_runtime( std::uintptr_t base );
		bool active( ) noexcept;
		bool healthy( ) noexcept;
		bool intact( std::size_t slot ) noexcept;
		void on_save( std::size_t slot );
		void after_restore( std::size_t slot );
		void on_drop( std::size_t slot );
	}

}
