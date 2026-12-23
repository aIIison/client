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

// the heap every engine allocation goes to while instant savestates are on: a
// TLSF allocator in one write-watched reservation, with its bookkeeping inside.
// what a snapshot asks of it: docs/re/savestates.md, "The arena".
namespace p2sr::savestates::arena {

	struct range_t {
		std::uintptr_t m_start;
		std::uintptr_t m_end;  // past the last byte
	};

	// reserve the range, or a smaller one of at least 256 MB. false when neither works.
	bool           initialize( std::size_t reserve );
	std::uintptr_t base( ) noexcept;
	std::uintptr_t end( ) noexcept;  // past the reserved range
	bool           contains( const void* pointer ) noexcept;

	// thread safe. null when the arena is full.
	void*       allocate( std::size_t size );
	void        free( void* pointer );
	void*       reallocate( void* pointer, std::size_t size );  // null when full; pointer stays valid then
	std::size_t usable_size( const void* pointer ) noexcept;

	// a full consistency walk; false with the reason in error when broken.
	bool check( char* error, std::size_t size );

	// the snapshot steps below hold the lock themselves (lock/unlock) and
	// need every other thread stopped.
	void lock( );
	void unlock( );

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
	// freed; write tracking starts over.
	void finish_restore( );

	// [low, high) holds every block.
	void heap_span( std::uintptr_t& low, std::uintptr_t& high ) noexcept;

}
