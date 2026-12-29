#pragma once

#include <dlfcn.h>

// functions of libraries that are looked up while the game runs, for the *_linux.cpp files only.
namespace p2sr::os {
	// the game's own SDL2.
	inline constexpr const char* sdl_library{ "libSDL2-2.0.so.0" };

	// a library the game has loaded, or null. the game keeps it for its whole life, so the reference this takes is
	// never given back.
	inline void* loaded_library( const char* name ) noexcept {
		return dlopen( name, RTLD_NOW | RTLD_NOLOAD );
	}

	// sets function to a library's function. false, with a null function, when the library is null or doesn't have it.
	template < typename function_t >
	bool find_function( void* library, const char* name, function_t& function ) noexcept {
		function = library ? reinterpret_cast< function_t >( dlsym( library, name ) ) : nullptr;

		return function != nullptr;
	}
}
