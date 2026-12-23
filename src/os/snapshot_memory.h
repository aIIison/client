#pragma once

#include <cstddef>
#include <cstdint>

// the address the current function returns to: who called a hook.
#if defined( _MSC_VER )
#include <intrin.h>
#define P2SR_RETURN_ADDRESS( ) _ReturnAddress( )
#else
#define P2SR_RETURN_ADDRESS( ) __builtin_return_address( 0 )
#endif

// the operating system's side of instant savestates
// (docs/re/savestates.md): write-watched address space, page-file backed
// stores the copies of the game's memory go to, stopping every other thread
// for the copy, module load notifications and the handful of file and stack
// queries the snapshot guards need. the implementations are
// snapshot_memory_windows.cpp and snapshot_memory_linux.cpp.
//
// everything here is safe to call while the other threads are stopped: none
// of it takes a lock a stopped thread may hold, allocates or logs.
namespace p2sr::os {

	enum class page_state_t : std::uint8_t {
		free,
		reserved,
		committed,
	};

	// one run of pages with the same state and protection.
	struct pages_t {
		std::uintptr_t m_base;
		std::size_t    m_size;
		std::uintptr_t m_allocation;  // the base of the reservation the run belongs to
		page_state_t   m_state;
		bool           m_image;     // part of a mapped module
		bool           m_writable;  // committed and writable (copy-on-write counts), no guard page
	};

	// describe the pages holding address. false when the query fails.
	bool query_pages( const void* address, pages_t& pages ) noexcept;

	// commit reserved pages read-write; false when they can't be.
	bool commit_pages( void* address, std::size_t size ) noexcept;

	// reserve address space whose writes the OS records, page by page, from
	// now or the last reset_written. commit_pages makes it usable; it is
	// never released. null when it can't be reserved.
	void* reserve_watched( std::size_t size ) noexcept;

	// whether the OS records the writes at all. Linux doesn't (soft-dirty pages
	// aren't in every kernel): every page counts as written there.
	bool writes_watched( ) noexcept;

	// the pages of [start, start + size) written since the last reset, in
	// out (at most max of them). overflow: the list is incomplete (more than
	// max, or the query failed), and every page counts as written.
	std::size_t written_pages( const void* start, std::size_t size, std::uintptr_t* out, std::size_t max,
	                           bool& overflow ) noexcept;
	void        reset_written( const void* start, std::size_t size ) noexcept;

	// a block of page-file backed memory outside the address space, seen
	// through views. offsets of views are multiples of store_alignment.
	inline constexpr std::size_t store_alignment{ 0x10000 };

	void* create_store( std::size_t size ) noexcept;
	void  close_store( void* store ) noexcept;
	void* map_store( void* store, std::size_t offset, std::size_t size, bool write ) noexcept;
	void  unmap_store( void* view ) noexcept;

	// the memory a new store can still take: free RAM plus page file.
	std::uint64_t available_commit( ) noexcept;

	// stop every thread of the process but the caller and those in keep, and
	// wait until each one has really stopped; resume_other_threads lets them
	// go again. returns how many were stopped.
	std::size_t suspend_other_threads( const std::uint32_t* keep, std::size_t keep_count ) noexcept;
	void        resume_other_threads( ) noexcept;

	// a thread-local slot that holds a pointer.
	struct thread_pointer_t {
		std::uint32_t  m_thread;
		std::uint32_t  m_slot;
		std::uintptr_t m_value;
	};

	// the pointers into [start, end) in the thread-local slots of the caller
	// and of the threads suspend_other_threads stopped, in out (at most max).
	std::size_t thread_pointers( std::uintptr_t start, std::uintptr_t end, thread_pointer_t* out,
	                             std::size_t max ) noexcept;

	// the same slots as they were when saved was read: one that points into
	// [start, end) and isn't in saved becomes null.
	void restore_thread_pointers( std::uintptr_t start, std::uintptr_t end, const thread_pointer_t* saved,
	                              std::size_t count ) noexcept;

	// loaded is called right after a module is mapped, before its own
	// initialisation runs, with its lower-case file name. it runs under the
	// loader lock: it must not load a module or wait for another thread.
	// up to four watches (instant savestates, the server plugin block), each
	// called in the order it was added; false when there's no room or the
	// OS's notification can't be had. they are added before the engine loads.
	using library_loaded_fn_t = void ( * )( const char* name, std::uintptr_t base, std::size_t size, void* context );
	bool watch_library_loads( library_loaded_fn_t loaded, void* context ) noexcept;

	// the return addresses of the calling thread's stack, innermost first.
	std::size_t capture_stack( void** frames, std::size_t max ) noexcept;

	// the file name the module at base gives itself, lower case, without
	// asking the loader (so it never waits on the loader lock). empty when it
	// has none.
	void image_name( std::uintptr_t base, char* out, std::size_t size ) noexcept;

	// a file the game opened, by its OS handle value (Linux: its FILE*): where
	// its pointer is and how long it is (false for anything but a file on
	// disk), and putting both back.
	bool file_position( std::uintptr_t file, std::int64_t& position, std::int64_t& size ) noexcept;
	bool set_file_position( std::uintptr_t file, std::int64_t position ) noexcept;
	bool truncate_file( std::uintptr_t file, std::int64_t size ) noexcept;

}
