#pragma once

#include "module.h"

#include <cstdint>
#include <cstring>

namespace p2sr::rtti {

	namespace detail {

		// call found( address ) for every pointer-aligned address of the
		// image's readable sections until it returns true.
		template < typename found_t >
		std::uintptr_t scan( const Module& module, std::size_t step, found_t found ) noexcept {
			const image::sections_t sections = module.sections( );
			for( std::size_t index = 0; index < sections.m_count; ++index ) {
				const image::section_t& section = sections.m_sections[ index ];
				if( !os::readable( section.m_protection ) )
					continue;

				const std::uintptr_t begin = section.m_base.as< std::uintptr_t >( );
				for( std::uintptr_t address = begin; address + 32 <= begin + section.m_size; address += step )
					if( found( address ) )
						return address;
			}

			return 0;
		}

	}

	// the vtable of an MSVC class from its RTTI type name, e.g.
	// ".?AVCStdMemAlloc@@" (docs/re/savestates.md): the type descriptor holds
	// the name at +8, the complete object locator of the class's primary
	// vtable points at the descriptor at +12 with offset 0, and the vtable
	// follows the pointer to its locator. null when the image has none (every
	// GCC image: its RTTI differs). reads only the image's readable sections,
	// so it is safe on an image mapped but not initialised yet.
	inline void** find_msvc_vtable( const Module& module, const char* type_name ) noexcept {
		if( !module || !type_name )
			return nullptr;

		const std::size_t    length     = std::strlen( type_name ) + 1;
		const std::uintptr_t descriptor = detail::scan( module, 1, [ & ]( std::uintptr_t address ) {
			return *reinterpret_cast< const char* >( address + 8 ) == type_name[ 0 ] &&
			       std::memcmp( reinterpret_cast< const void* >( address + 8 ), type_name, length ) == 0;
		} );

		if( !descriptor )
			return nullptr;

		const std::uintptr_t locator = detail::scan( module, 4, [ & ]( std::uintptr_t address ) {
			const auto* fields = reinterpret_cast< const std::uint32_t* >( address );
			return fields[ 0 ] == 0 && fields[ 1 ] == 0 && fields[ 3 ] == descriptor &&
			       module.contains( Address{ static_cast< std::uintptr_t >( fields[ 4 ] ) } );
		} );

		if( !locator )
			return nullptr;

		const std::uintptr_t before = detail::scan( module, 4, [ & ]( std::uintptr_t address ) {
			return *reinterpret_cast< const std::uint32_t* >( address ) == locator &&
			       module.contains( Address{
			           static_cast< std::uintptr_t >( *reinterpret_cast< const std::uint32_t* >( address + 4 ) ) } );
		} );

		return before ? reinterpret_cast< void** >( before + 4 ) : nullptr;
	}

	// the same for a GCC image, whose loader has run: its type_info points at
	// the bare name ("7CEngine") from +4, and the vtable follows the pointer to
	// it and an offset of 0.
	inline void** find_gcc_vtable( const Module& module, const char* type_name ) noexcept {
		if( !module || !type_name )
			return nullptr;

		// "7CEngine" is also the end of longer names, so it counts only where a
		// type_info points.
		const std::size_t length = std::strlen( type_name ) + 1;
		std::uintptr_t    info{ };
		detail::scan( module, 1, [ & ]( std::uintptr_t name ) {
			const auto* const text = reinterpret_cast< const char* >( name );
			if( text[ 0 ] != type_name[ 0 ] || std::memcmp( text, type_name, length ) != 0 )
				return false;

			info = detail::scan( module, 4, [ & ]( std::uintptr_t address ) {
				return reinterpret_cast< const std::uint32_t* >( address )[ 1 ] == name;
			} );

			return info != 0;
		} );

		if( !info )
			return nullptr;

		const std::uintptr_t before = detail::scan( module, 4, [ & ]( std::uintptr_t address ) {
			const auto* fields = reinterpret_cast< const std::uint32_t* >( address );
			return fields[ 0 ] == 0 && fields[ 1 ] == info &&
			       module.contains( Address{ static_cast< std::uintptr_t >( fields[ 2 ] ) } );
		} );

		return before ? reinterpret_cast< void** >( before + 8 ) : nullptr;
	}

	// either, by the name's form.
	inline void** find_vtable( const Module& module, const char* type_name ) noexcept {
		return type_name && type_name[ 0 ] == '.' ? find_msvc_vtable( module, type_name )
		                                          : find_gcc_vtable( module, type_name );
	}

	// the first object in the image's writable sections whose vtable pointer
	// is vtable: a global instance of the class. null when there is none.
	inline void* find_global_object( const Module& module, void** vtable ) noexcept {
		if( !module || !vtable )
			return nullptr;

		const image::sections_t sections = module.sections( );
		for( std::size_t index = 0; index < sections.m_count; ++index ) {
			const image::section_t& section = sections.m_sections[ index ];
			if( !os::writable( section.m_protection ) )
				continue;

			auto* const       begin = section.m_base.as< void*** >( );
			const std::size_t count = section.m_size / sizeof( void* );
			for( std::size_t slot = 0; slot < count; ++slot )
				if( begin[ slot ] == vtable )
					return begin + slot;
		}

		return nullptr;
	}

}
