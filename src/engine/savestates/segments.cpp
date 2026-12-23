// Adapted from ChocolateLoading (https://github.com/Blenderiste09/ChocolateLoading).
// Copyright (c) 2026 Blenderiste09. MIT License: see arena.h and
// THIRD_PARTY_NOTICES.md for the full notice.
#include "segments.h"

#include "address_space.h"
#include "module.h"
#include "os.h"
#include "snapshot_memory.h"

#include <algorithm>
#include <cstring>

namespace p2sr::savestates::segments {

	namespace {

		constexpr std::size_t page{ 0x1000 };
		constexpr std::size_t max_reservations{ 512 };

		struct span_t {
			std::uintptr_t m_start;
			std::uintptr_t m_end;
		};

		span_t      g_sections[ max_module_sections ]{ };
		std::size_t g_section_count{ };

		bool query( std::uintptr_t address, os::pages_t& pages ) noexcept {
			return os::query_pages( reinterpret_cast< const void* >( address ), pages ) && pages.m_size;
		}

		// the Linux loader makes the start of a module's data read-only once
		// it has relocated it.
		std::uintptr_t first_writable( std::uintptr_t address, std::uintptr_t end ) noexcept {
			os::pages_t pages{ };
			while( address < end && query( address, pages ) && !pages.m_writable )
				address = pages.m_base + pages.m_size;

			return address;
		}

		void add_sections( const Module& module ) {
			const image::sections_t sections = module.sections( );
			for( std::size_t index = 0; index < sections.m_count && g_section_count < max_module_sections; ++index ) {
				const image::section_t& section = sections.m_sections[ index ];
				if( !os::writable( section.m_protection ) || !section.m_size )
					continue;

				// whole pages, from the first one the game can write.
				const std::uintptr_t base  = section.m_base.as< std::uintptr_t >( );
				const std::uintptr_t end   = ( base + section.m_size + page - 1 ) & ~( page - 1 );
				const std::uintptr_t start = first_writable( base, end );
				if( start < end )
					g_sections[ g_section_count++ ] = span_t{ start, end };
			}
		}

		// one run of committed, writable pages of the engine's own reservations.
		struct run_t {
			std::uintptr_t m_start;
			std::uintptr_t m_end;
			std::uintptr_t m_allocation;
		};

		// walks those runs. everything is on the stack: the other threads may
		// be stopped.
		class ReservedRuns {
		public:
			ReservedRuns( ) : m_count{ address_space::reservations( m_reservations, max_reservations ) } {
			}

			// the next run; false after the last one.
			bool next( run_t& run ) {
				while( m_index < m_count ) {
					const address_space::reservation_t& reservation = m_reservations[ m_index ];
					const std::uintptr_t                address     = reservation.m_base + m_done;
					const std::uintptr_t                end         = reservation.m_base + reservation.m_size;

					// this reservation is through: go on with the next.
					os::pages_t pages{ };
					if( address >= end || !query( address, pages ) ) {
						++m_index;
						m_done = 0;
						continue;
					}

					const std::uintptr_t run_end = std::min( pages.m_base + pages.m_size, end );
					m_done                       = run_end - reservation.m_base;
					if( pages.m_writable ) {
						run = run_t{ address, run_end, pages.m_allocation };
						return true;
					}
				}

				return false;
			}

		private:
			address_space::reservation_t m_reservations[ max_reservations ];
			std::size_t                  m_count;
			std::size_t                  m_index{ };
			std::size_t                  m_done{ };  // how much of the current reservation was walked
		};

		// a module's section is several runs of pages: its copy-on-write ones
		// turn read-write once written.
		bool module_writable( const segment_t& segment ) {
			const std::uintptr_t end = segment.m_address + segment.m_size;
			for( std::uintptr_t address = segment.m_address; address < end; ) {
				os::pages_t pages{ };
				if( !query( address, pages ) || !pages.m_image || !pages.m_writable )
					return false;

				address = pages.m_base + pages.m_size;
			}

			return true;
		}

		// a reservation's pages, committed again where they aren't.
		bool commit_reserved( const segment_t& segment ) {
			const std::uintptr_t end = segment.m_address + segment.m_size;
			for( std::uintptr_t address = segment.m_address; address < end; ) {
				// is it still the same reservation?
				os::pages_t pages{ };
				if( !query( address, pages ) || pages.m_allocation != segment.m_allocation )
					return false;

				if( pages.m_state == os::page_state_t::free )
					return false;

				// commit what its owner gave back since.
				const std::uintptr_t run_end  = std::min( pages.m_base + pages.m_size, end );
				const bool           reserved = pages.m_state == os::page_state_t::reserved;
				if( reserved && !os::commit_pages( reinterpret_cast< void* >( address ), run_end - address ) )
					return false;

				if( !reserved && !pages.m_writable )
					return false;

				address = run_end;
			}

			return true;
		}

	}

	void find_module_sections( const char* modules ) {
		g_section_count = 0;

		for( const char* cursor = modules; *cursor; ) {
			const std::size_t length = std::strcspn( cursor, " " );

			// a module that isn't loaded has no sections.
			char name[ 64 ];
			if( length && length < sizeof( name ) ) {
				std::memcpy( name, cursor, length );
				name[ length ] = '\0';

				const Module module{ name };
				if( module )
					add_sections( module );
			}

			cursor += length;
			cursor += std::strspn( cursor, " " );
		}
	}

	std::size_t bytes( ) {
		std::size_t total = 0;
		for( std::size_t index = 0; index < g_section_count; ++index )
			total += g_sections[ index ].m_end - g_sections[ index ].m_start;

		ReservedRuns runs;
		for( run_t run{ }; runs.next( run ); )
			total += run.m_end - run.m_start;

		return total;
	}

	bool lay_out( layout_t& layout, std::size_t offset, std::size_t store_size ) {
		layout.m_count = 0;

		// the modules' sections first.
		for( std::size_t index = 0; index < g_section_count; ++index ) {
			const std::size_t size                = g_sections[ index ].m_end - g_sections[ index ].m_start;
			layout.m_segments[ layout.m_count++ ] = segment_t{ g_sections[ index ].m_start, 0, offset, size };
			offset += size;
		}

		layout.m_module_count = layout.m_count;

		// then the engine's own reservations, all of them or none.
		ReservedRuns runs;
		for( run_t run{ }; runs.next( run ); ) {
			const std::size_t size = run.m_end - run.m_start;
			if( layout.m_count == max_segments || offset + size > store_size )
				return false;

			layout.m_segments[ layout.m_count++ ] = segment_t{ run.m_start, run.m_allocation, offset, size };
			offset += size;
		}

		return true;
	}

	bool make_restorable( const layout_t& layout, std::size_t index ) {
		const segment_t& segment = layout.m_segments[ index ];
		return index < layout.m_module_count ? module_writable( segment ) : commit_reserved( segment );
	}

}
