#include "snapshot_memory.h"

// instant savestates aren't ported to Linux yet (docs/re/savestates.md,
// "Linux"): every call fails, and the savestates use the game's own save
// there.
namespace p2sr::os {

	bool query_pages( const void*, pages_t& ) noexcept {
		return false;
	}

	bool commit_pages( void*, std::size_t ) noexcept {
		return false;
	}

	void* reserve_watched( std::size_t ) noexcept {
		return nullptr;
	}

	std::size_t written_pages( const void*, std::size_t, std::uintptr_t*, std::size_t, bool& overflow ) noexcept {
		overflow = true;
		return 0;
	}

	void reset_written( const void*, std::size_t ) noexcept {
	}

	void* create_store( std::size_t ) noexcept {
		return nullptr;
	}

	void close_store( void* ) noexcept {
	}

	void* map_store( void*, std::size_t, std::size_t, bool ) noexcept {
		return nullptr;
	}

	void unmap_store( void* ) noexcept {
	}

	std::uint64_t available_commit( ) noexcept {
		return 0;
	}

	std::size_t suspend_other_threads( const std::uint32_t*, std::size_t ) noexcept {
		return 0;
	}

	void resume_other_threads( ) noexcept {
	}

	bool watch_library_loads( library_loaded_fn_t, void* ) noexcept {
		return false;
	}

	std::size_t capture_stack( void**, std::size_t ) noexcept {
		return 0;
	}

	void image_name( std::uintptr_t, char* out, std::size_t size ) noexcept {
		if( out && size )
			out[ 0 ] = '\0';
	}

	bool file_position( std::uintptr_t, std::int64_t&, std::int64_t& ) noexcept {
		return false;
	}

	bool set_file_position( std::uintptr_t, std::int64_t ) noexcept {
		return false;
	}

	bool truncate_file( std::uintptr_t, std::int64_t ) noexcept {
		return false;
	}

}
