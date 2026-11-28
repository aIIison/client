#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

// everything platform-specific the rest of the client needs, behind one API.
// the implementations are os_windows.cpp and os_linux.cpp; nothing outside
// src/os/ includes a platform header or tests _WIN32. strings are UTF-8 and
// paths use '/' on both OSes; the Windows layer converts at the API boundary.
// every function is safe to call on any thread unless it says otherwise.
namespace p2sr::os {

	// the access a page allows. Windows' copy-on-write pages report as their
	// writable counterpart; guard, uncommitted and unmapped pages as none.
	enum class protection_t : std::uint8_t {
		none,
		read,
		read_write,
		execute,
		read_execute,
		read_write_execute,
	};

	constexpr bool readable( protection_t protection ) noexcept {
		return protection == protection_t::read || protection == protection_t::read_write ||
		       protection == protection_t::read_execute || protection == protection_t::read_write_execute;
	}

	constexpr bool writable( protection_t protection ) noexcept {
		return protection == protection_t::read_write || protection == protection_t::read_write_execute;
	}

	constexpr bool executable( protection_t protection ) noexcept {
		return protection == protection_t::execute || protection == protection_t::read_execute ||
		       protection == protection_t::read_write_execute;
	}

	// one run of pages with the same protection, as the OS reports it. an
	// address that isn't mapped yields the unmapped run around it (protection
	// none), so a caller can skip it whole.
	struct region_t {
		std::uintptr_t m_base;
		std::size_t    m_size;
		protection_t   m_protection;
	};

	// describe the region holding address. false only when the query fails.
	// Windows: VirtualQuery. Linux: /proc/self/maps, so it reads a file;
	// never call it per frame.
	bool query( const void* address, region_t& region ) noexcept;

	// set the protection of every page touching [address, address + size) and
	// report the previous one through old_protection, which restores it. fails
	// without changing anything when those pages don't share one protection.
	bool protect( void* address, std::size_t size, protection_t protection, protection_t* old_protection ) noexcept;

	// make freshly written code visible to the processor.
	void flush_instruction_cache( const void* address, std::size_t size ) noexcept;

	// the page size the protection functions round to.
	std::size_t page_size( ) noexcept;

	// reserve and commit whole pages, e.g. for a generated thunk. free_pages
	// takes the same size; null when the allocation fails.
	void* allocate_pages( std::size_t size, protection_t protection ) noexcept;
	void  free_pages( void* address, std::size_t size ) noexcept;

	// one image mapped into the process: an exe or DLL (PE) on Windows, the
	// executable or a shared object (ELF) on Linux. m_base is where its headers
	// are mapped: the HMODULE on Windows, the first PT_LOAD segment on Linux.
	// m_size spans every mapped part of it: SizeOfImage on Windows, the first
	// PT_LOAD segment to the end of the last on Linux.
	struct module_info_t {
		std::uintptr_t m_base;
		std::size_t    m_size;
		const char*    m_path;  // borrowed for the call; never null
	};

	// called once per module, in load order; return false to stop.
	using module_fn_t = bool ( * )( const module_info_t& module, void* context );

	// enumerate the mapped modules. the callback must not load or unload one.
	void for_each_module( module_fn_t callback, void* context );

	// these never load or unload a module, and never change its reference
	// count: the game remains the owner of everything it loaded.

	// the base of the loaded module with this file name ("engine.dll",
	// "engine.so") or full path; 0 when none is loaded. Windows matches
	// case-insensitively, as its loader does.
	std::uintptr_t find_module( const char* name ) noexcept;

	// the base of the module mapping address; 0 when it belongs to none.
	std::uintptr_t module_containing( const void* address ) noexcept;

	// the loader's full path of the module at base; empty when unknown.
	std::string module_path( std::uintptr_t base );

	// a symbol exported by the module at base itself, never one found in a
	// module it depends on; null when it has none of that name.
	void* module_export( std::uintptr_t base, const char* name ) noexcept;

	// load a library the client owns (a mod, the core from the boot binary).
	// the caller frees it once; null when it can't be loaded.
	void* load_library( const char* path ) noexcept;
	void  free_library( void* library ) noexcept;

	// a symbol of a library returned by load_library; null when missing.
	void* library_symbol( void* library, const char* name ) noexcept;

	// the full path of the running executable; empty when unknown.
	std::string executable_path( );

	// the calling thread's OS id, never 0.
	std::uint32_t current_thread_id( ) noexcept;

	// send one line of text to the debugger (Windows) or stderr (Linux).
	void debug_print( const char* text ) noexcept;

}
