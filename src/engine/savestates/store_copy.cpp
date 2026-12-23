// Adapted from ChocolateLoading (https://github.com/Blenderiste09/ChocolateLoading).
// Copyright (c) 2026 Blenderiste09. MIT License: see arena.h and
// THIRD_PARTY_NOTICES.md for the full notice.
#include "store_copy.h"

#include "copy_pool.h"
#include "snapshot_memory.h"

#include <algorithm>
#include <atomic>
#include <cstring>

namespace p2sr::savestates::store_copy {

	namespace {

		// every piece goes through a view of its own: most of the cost is the
		// page faults of fresh views, which the copy pool spreads over cores.
		constexpr std::size_t piece_size{ std::size_t{ 4 } << 20 };
		constexpr std::size_t max_pieces{ 16384 };

		struct piece_t {
			std::uint8_t* m_memory;
			std::size_t   m_offset;
			std::size_t   m_size;
		};

		piece_t          g_pieces[ max_pieces ]{ };
		std::size_t      g_piece_count{ };
		std::atomic_bool g_failed{ };

		struct job_t {
			void* m_store;
			bool  m_write;
		};

		void copy_piece( void* context, std::size_t index ) {
			const job_t&   job   = *static_cast< const job_t* >( context );
			const piece_t& piece = g_pieces[ index ];

			// a view starts at a multiple of store_alignment.
			const std::size_t start  = piece.m_offset & ~( os::store_alignment - 1 );
			const std::size_t inside = piece.m_offset - start;
			void* const       view   = os::map_store( job.m_store, start, inside + piece.m_size, job.m_write );
			if( !view ) {
				g_failed.store( true );
				return;
			}

			std::uint8_t* const stored = static_cast< std::uint8_t* >( view ) + inside;
			if( job.m_write )
				std::memcpy( stored, piece.m_memory, piece.m_size );
			else
				std::memcpy( piece.m_memory, stored, piece.m_size );

			os::unmap_store( view );
		}

		void copy_piece_from_view( void* context, std::size_t index ) {
			const view_t&  view  = *static_cast< const view_t* >( context );
			const piece_t& piece = g_pieces[ index ];
			std::memcpy( piece.m_memory, view.m_data + ( piece.m_offset - view.m_offset ), piece.m_size );
		}

		bool run( copy_pool::part_fn_t copy, void* context ) {
			g_failed.store( false );
			copy_pool::run( copy, context, g_piece_count );
			g_piece_count = 0;

			return !g_failed.load( );
		}

		constexpr std::size_t window_size{ std::size_t{ 32 } << 20 };  // a multiple of store_alignment
		void*                 g_window_store{ };
		view_t                g_window{ };

		// slide the window to the part of the store that holds offset.
		bool open_window( void* store, std::size_t store_size, std::size_t offset ) {
			const std::size_t start = offset - offset % window_size;
			if( g_window.m_data && g_window_store == store && g_window.m_offset == start )
				return true;

			unmap( g_window );
			g_window_store = store;
			g_window       = map( store, start, std::min( start + window_size, store_size ) );

			return g_window.m_data != nullptr;
		}

	}

	bool add( std::uintptr_t address, std::size_t offset, std::size_t size ) {
		auto* const memory = reinterpret_cast< std::uint8_t* >( address );
		for( std::size_t done = 0; done < size; done += piece_size ) {
			if( g_piece_count == max_pieces )
				return false;

			g_pieces[ g_piece_count++ ] = piece_t{ memory + done, offset + done, std::min( size - done, piece_size ) };
		}

		return true;
	}

	bool write_listed( void* store ) {
		job_t job{ store, true };
		return run( &copy_piece, &job );
	}

	bool read_listed( void* store ) {
		job_t job{ store, false };
		return run( &copy_piece, &job );
	}

	view_t map( void* store, std::size_t offset, std::size_t end ) {
		const std::size_t start = offset & ~( os::store_alignment - 1 );
		return view_t{ static_cast< std::uint8_t* >( os::map_store( store, start, end - start, false ) ), start };
	}

	void unmap( view_t& view ) {
		if( view.m_data )
			os::unmap_store( view.m_data );

		view = view_t{ };
	}

	bool read_listed( const view_t& view ) {
		view_t copy = view;
		return run( &copy_piece_from_view, &copy );
	}

	bool read( void* store, std::size_t store_size, std::size_t offset, std::uintptr_t address, std::size_t size ) {
		auto* out = reinterpret_cast< std::uint8_t* >( address );
		while( size ) {
			if( !open_window( store, store_size, offset ) )
				return false;

			// up to the window's end.
			const std::size_t inside = offset - g_window.m_offset;
			const std::size_t part   = std::min( size, window_size - inside );
			std::memcpy( out, g_window.m_data + inside, part );

			offset += part;
			out += part;
			size -= part;
		}

		return true;
	}

	void close_window( ) {
		unmap( g_window );
		g_window_store = nullptr;
	}

}
