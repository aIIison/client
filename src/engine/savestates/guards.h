#pragma once

#include <cstddef>
#include <cstdint>

// what a savestate refers to outside the memory it copies (#619,
// docs/re/savestates.md "Guards"): MP3 decoders, Bink videos, Steam callback
// registrations, open files and Direct3D objects. each guard pins at save
// time what the savestate refers to, undoes what the discarded timeline made
// around a restore, and lets go once no savestate needs it. that is also
// what lets a savestate outlive a reload of its map (a death or a restart in
// challenge mode). adapted from ChocolateLoading (MIT, Copyright (c) 2026
// Blenderiste09; see arena.h).
namespace p2sr::savestates::guards {

	// a module was mapped (os::watch_library_loads): the guard that watches
	// it hooks it now, before anything of it exists.
	void library_loaded( const char* name, std::uintptr_t base, std::size_t size );

	// every module has initialised itself: the guards that couldn't hook
	// theirs as it was mapped (Linux, where a vtable isn't there yet then).
	void modules_ready( );

	// the game's file handles, hooked before the engine opens one.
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
