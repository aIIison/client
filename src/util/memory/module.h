#pragma once

#include "address.h"
#include "image.h"
#include "os.h"
#include "pattern.h"

#include <cstddef>
#include <string>

namespace p2sr {

	// describes one image that is already mapped into the current process:
	// a PE image on Windows, an ELF executable or shared object on Linux.
	// Module never loads or unloads a library; Portal 2 remains its sole owner.
	class Module {
	public:
		Module( ) noexcept = default;

		// the loaded image with this file name, e.g. "engine.dll" or "engine.so".
		explicit Module( const char* name ) noexcept
		    : Module{ Address{ name ? os::find_module( name ) : 0 } } {
		}

		// the image whose headers are mapped at base.
		explicit Module( Address base ) noexcept
		    : m_base{ base }, m_size{ pattern::image_size( m_base ) } {
		}

		// find the image that owns one address without changing its reference count.
		static Module containing( const void* address ) noexcept {
			const std::uintptr_t base = os::module_containing( address );
			if( !base )
				return { };

			return Module{ Address{ base } };
		}

		// a valid image has both a mapped base and a readable PE or ELF image size.
		explicit operator bool( ) const noexcept {
			return m_base && m_size;
		}

		Address base( ) const noexcept {
			return m_base;
		}

		Address end( ) const noexcept {
			return m_base.add( static_cast< std::ptrdiff_t >( m_size ) );
		}

		std::size_t size( ) const noexcept {
			return m_size;
		}

		// the mapped sections (PE) or loaded segments (ELF), from the image's
		// own headers. empty when the headers list more than image::max_sections.
		image::sections_t sections( ) const noexcept {
			image::sections_t out{ };
			if( *this )
				image::sections( m_base, out );

			return out;
		}

		// return the loader's canonical path (UTF-8, '/' separators) for
		// fingerprint and identity checks.
		std::string path( ) const {
			if( !( *this ) )
				return { };

			return os::module_path( m_base.as< std::uintptr_t >( ) );
		}

		// prove that a complete byte range belongs to this mapped image.
		bool contains( Address address, std::size_t length = 1 ) const noexcept {
			if( !( *this ) || !address || !length || length > m_size )
				return false;

			const std::uintptr_t first = address.as< std::uintptr_t >( );
			const std::uintptr_t begin = m_base.as< std::uintptr_t >( );
			return first >= begin && first - begin <= m_size - length;
		}

		// a complete byte range lies in one of this image's writable sections
		// (its global data), by the image's own section flags.
		bool writable( Address address, std::size_t length ) const noexcept {
			if( !contains( address, length ) )
				return false;

			const image::sections_t sections = this->sections( );
			for( std::size_t index = 0; index < sections.m_count; ++index ) {
				const image::section_t& section = sections.m_sections[ index ];
				const std::uintptr_t    first   = address.as< std::uintptr_t >( );
				const std::uintptr_t    begin   = section.m_base.as< std::uintptr_t >( );
				if( os::writable( section.m_protection ) && first >= begin && length <= section.m_size && first - begin <= section.m_size - length )
					return true;
			}
			return false;
		}

		// validate a recovered function at its exact address.
		bool matches( Address address, const char* signature ) const {
			if( !signature )
				return false;

			const pattern::bytes_t bytes = pattern::parse( signature );
			return !bytes.empty( ) && contains( address, bytes.size( ) ) &&
			       pattern::find( address, bytes.size( ), bytes ) == address;
		}

		// scan only this image and reject ambiguous signatures.
		Address find( const char* signature ) const {
			return signature && *this ? pattern::find_unique( m_base, signature ) : Address{ };
		}

		// find the single pointer-aligned slot in this image that holds one
		// function address, such as its entry in a class vtable.
		void** unique_slot( Address function ) const noexcept {
			if( !( *this ) || !function )
				return nullptr;

			constexpr std::size_t per_page = 0x1000 / sizeof( std::uintptr_t );
			const auto            target   = function.as< std::uintptr_t >( );
			auto*                 begin    = m_base.as< std::uintptr_t* >( );
			const std::size_t     count    = m_size / sizeof( std::uintptr_t );
			void**                found{ };
			std::size_t           matches{ };
			// one query covers a whole region of equal protection; on Linux a
			// query reads /proc/self/maps, so it isn't repeated for every page.
			std::uintptr_t readable_end{ };
			for( std::size_t index = 0; index < count; ++index ) {
				const auto address = reinterpret_cast< std::uintptr_t >( begin + index );
				if( index % per_page == 0 && address >= readable_end ) {
					os::region_t region{ };
					if( !os::query( begin + index, region ) || !os::readable( region.m_protection ) ) {
						index += per_page - 1;
						continue;
					}
					readable_end = region.m_base + region.m_size;
				}
				if( begin[ index ] == target ) {
					found = reinterpret_cast< void** >( begin + index );
					++matches;
				}
			}
			return matches == 1 ? found : nullptr;
		}

		// resolve one exported symbol without repeating OS casts at call sites.
		template < typename function_t >
		function_t export_function( const char* name ) const noexcept {
			if( !( *this ) || !name )
				return nullptr;

			return reinterpret_cast< function_t >( os::module_export( m_base.as< std::uintptr_t >( ), name ) );
		}

	private:
		Address     m_base{ };
		std::size_t m_size{ };
	};

	// the image that maps one patched address, remembered when the patch goes
	// in. at process exit the game unloads its modules before the client's
	// shutdown, so whatever undoes a patch asks mapped( ) first and never
	// writes into an image that's gone (#369). memory outside every image,
	// such as the heap, stays mapped( ).
	class ModuleWatch {
	public:
		ModuleWatch( ) noexcept = default;

		explicit ModuleWatch( const void* address ) noexcept
		    : m_address{ address }, m_base{ os::module_containing( address ) } {
		}

		bool mapped( ) const noexcept {
			return os::module_containing( m_address ) == m_base;
		}

	private:
		const void*    m_address{ };
		std::uintptr_t m_base{ };
	};

}
