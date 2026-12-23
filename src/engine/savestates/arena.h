// Adapted from ChocolateLoading (https://github.com/Blenderiste09/ChocolateLoading).
// MIT License
//
// Copyright (c) 2026 Blenderiste09
//
// Permission is hereby granted, free of charge, to any person obtaining a copy
// of this software and associated documentation files (the "Software"), to deal
// in the Software without restriction, including without limitation the rights
// to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
// copies of the Software, and to permit persons to whom the Software is
// furnished to do so, subject to the following conditions:
//
// The above copyright notice and this permission notice shall be included in all
// copies or substantial portions of the Software.
//
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
// IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
// FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
// AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
// LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
// OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
// SOFTWARE.
#pragma once

#include <cstddef>
#include <cstdint>

// the heap every engine allocation goes to while instant savestates are on
// (#619, docs/re/savestates.md): a TLSF allocator in one write-watched
// reservation. its bookkeeping lives inside the range too, so copying
// [base, image end) captures the whole heap and copying it back restores it,
// and a restore of the last snapshot only copies the pages written since.
//
// the snapshot model (one active snapshot S at a time):
// - at S every allocated block is frozen.
// - after S a frozen block is never reused: freeing it is deferred and
//   growing it never happens in place, so new blocks only take space that was
//   free at S or past S's top, and S's image is never overwritten by data a
//   restore would need to keep.
// - a restore frees every block allocated after S that is still alive (a
//   "zombie"; with every allocation in the arena nothing outside it can refer
//   to one), copies the rest back and rebuilds the free lists.
namespace p2sr::savestates::arena {

	struct range_t {
		std::uintptr_t m_start;
		std::uintptr_t m_end;  // past the last byte
	};

	// reserve the range; false when it can't be.
	bool           initialize( std::size_t reserve );
	std::uintptr_t base( ) noexcept;
	std::uintptr_t end( ) noexcept;  // past the reserved range
	bool           contains( const void* pointer ) noexcept;

	// thread safe. null when the arena is full.
	void*       allocate( std::size_t size );
	void        free( void* pointer );
	void*       reallocate( void* pointer, std::size_t size );  // null when full; pointer stays valid then
	std::size_t usable_size( const void* pointer ) noexcept;

	struct stats_t {
		std::size_t m_heap_bytes;  // start to top
		std::size_t m_committed;
		std::size_t m_used_bytes;  // allocated blocks, headers included
		std::size_t m_used_blocks;
		std::size_t m_free_blocks;
		std::size_t m_frozen_blocks;
	};

	stats_t stats( );

	// a full consistency walk; false with the reason in error when broken.
	bool check( char* error, std::size_t size );

	// the snapshot steps below hold the lock themselves (lock/unlock) and
	// need every other thread stopped.
	void lock( );
	void unlock( );
	bool snapshot_active( ) noexcept;

	// apply the deferred frees, freeze every allocated block and record the
	// free ranges. the image to save is [base, the returned end); 0 when the
	// bookkeeping couldn't be allocated (no snapshot then).
	std::uintptr_t begin_snapshot( );

	// the free ranges and top of the last begin_snapshot, which a snapshot
	// keeps for a whole-image restore.
	const range_t* snapshot_free_ranges( std::size_t& count, std::uintptr_t& top ) noexcept;

	// after the image was copied: write tracking starts over.
	void end_snapshot( );

	// forget the snapshot: the deferred frees happen.
	void drop_snapshot( );

	// restoring a snapshot other than the last one saved or restored: its
	// free ranges become the bookkeeping, the caller copies its whole image
	// back and calls finish_restore. false when the bookkeeping couldn't be
	// allocated (nothing changed).
	bool begin_full_restore( const range_t* free_ranges, std::size_t count, std::uintptr_t top );

	// restoring the last snapshot: false when the heap walk failed (nothing
	// may be restored then). the caller then copies back the pages
	// written_pages lists.
	bool        collect_zombies( );
	std::size_t written_pages( std::uintptr_t start, std::uintptr_t end, std::uintptr_t* out, std::size_t max,
	                           bool& overflow );

	// rebuild the free lists around the restored image, with every zombie
	// freed; write tracking starts over. false with the reason in error.
	bool finish_restore( char* error, std::size_t size );

	// [low, high) holds every block.
	void heap_span( std::uintptr_t& low, std::uintptr_t& high ) noexcept;

}
