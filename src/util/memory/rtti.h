#pragma once

#include "linux_build.h"
#include "module.h"

#include <cstdint>
#include <cstdio>
#include <cstring>

// finding a class's vtable, and a global object of the class, by the class's name in the image's RTTI. only the
// image's own sections are read.
namespace p2sr::rtti {
	namespace detail {
		// the first address, step bytes apart, in the image's readable sections that found( address ) returns
		// true for; 0 for none. at least 32 bytes can be read there.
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

		inline const std::uint32_t* fields_at( std::uintptr_t address ) noexcept {
			return reinterpret_cast< const std::uint32_t* >( address );
		}

		inline bool in_image( const Module& module, std::uint32_t address ) noexcept {
			return module.contains( Address{ static_cast< std::uintptr_t >( address ) } );
		}

		// length counts the terminator, so a longer name doesn't match.
		inline bool holds_name( std::uintptr_t address, const char* name, std::size_t length ) noexcept {
			const auto* const text = reinterpret_cast< const char* >( address );
			return text[ 0 ] == name[ 0 ] && std::memcmp( text, name, length ) == 0;
		}

		// a class's primary vtable's complete object locator: its offset (+4) is 0, and it points at the type
		// descriptor (+12).
		inline bool primary_locator( const Module& module, std::uintptr_t address,
		                             std::uintptr_t descriptor ) noexcept {
			const auto* fields  = fields_at( address );
			const bool  primary = fields[ 0 ] == 0 && fields[ 1 ] == 0;

			return primary && fields[ 3 ] == descriptor && in_image( module, fields[ 4 ] );
		}

		// a pointer to an MSVC class's locator, with a vtable's first function behind it.
		inline bool before_msvc_vtable( const Module& module, std::uintptr_t address,
		                                std::uintptr_t locator ) noexcept {
			const auto* fields = fields_at( address );
			return fields[ 0 ] == locator && in_image( module, fields[ 1 ] );
		}

		// an offset of 0 and a pointer to a GCC class's type_info, with a vtable's first function behind them.
		inline bool before_gcc_vtable( const Module& module, std::uintptr_t address, std::uintptr_t info ) noexcept {
			const auto* fields = fields_at( address );
			return fields[ 0 ] == 0 && fields[ 1 ] == info && in_image( module, fields[ 2 ] );
		}

		// the GCC type_info that points at the name from +4; 0 for none.
		inline std::uintptr_t type_info_of( const Module& module, std::uintptr_t name ) noexcept {
			return scan( module, 4, [ & ]( std::uintptr_t address ) { return fields_at( address )[ 1 ] == name; } );
		}

		// whether this is type_name with a type_info pointing at it, which info becomes.
		inline bool named_type_info( const Module& module, std::uintptr_t address, const char* type_name,
		                             std::size_t length, std::uintptr_t& info ) noexcept {
			if( !holds_name( address, type_name, length ) )
				return false;

			info = type_info_of( module, address );

			return info != 0;
		}
	}

	// the vtable of an MSVC class from its RTTI type name, e.g. ".?AVCStdMemAlloc@@" (docs/re/savestates.md).
	// null when the image has none, as every GCC image. safe on an image that is mapped but not initialised yet.
	inline void** find_msvc_vtable( const Module& module, const char* type_name ) noexcept {
		if( !module || !type_name )
			return nullptr;

		// the type descriptor holds the name at +8.
		const std::size_t    length     = std::strlen( type_name ) + 1;
		const std::uintptr_t descriptor = detail::scan( module, 1, [ & ]( std::uintptr_t address ) {
			return detail::holds_name( address + 8, type_name, length );
		} );

		if( !descriptor )
			return nullptr;

		const std::uintptr_t locator = detail::scan( module, 4, [ & ]( std::uintptr_t address ) {
			return detail::primary_locator( module, address, descriptor );
		} );

		if( !locator )
			return nullptr;

		// the vtable follows the pointer to its locator.
		const std::uintptr_t before = detail::scan( module, 4, [ & ]( std::uintptr_t address ) {
			return detail::before_msvc_vtable( module, address, locator );
		} );

		return before ? reinterpret_cast< void** >( before + 4 ) : nullptr;
	}

	// the same for a GCC image, whose loader has run; the name is the bare one ("7CEngine").
	inline void** find_gcc_vtable( const Module& module, const char* type_name ) noexcept {
		if( !module || !type_name )
			return nullptr;

		// the class's type_info points at the name from +4. "7CEngine" is also the end of longer names, so it
		// counts only where a type_info points.
		const std::size_t length = std::strlen( type_name ) + 1;
		std::uintptr_t    info{ };

		detail::scan( module, 1, [ & ]( std::uintptr_t name ) {
			return detail::named_type_info( module, name, type_name, length, info );
		} );

		if( !info )
			return nullptr;

		// the vtable follows an offset of 0 and the pointer to the type_info.
		const std::uintptr_t before = detail::scan(
		    module, 4, [ & ]( std::uintptr_t address ) { return detail::before_gcc_vtable( module, address, info ); } );

		return before ? reinterpret_cast< void** >( before + 8 ) : nullptr;
	}

	// the vtable of a class of the game by its plain name, which each compiler writes down in its own way:
	// ".?AVCEngine@@" or "7CEngine".
	inline void** find_vtable( const Module& module, const char* class_name ) noexcept {
		char type_name[ 128 ];
		if( os::linux_build )
			std::snprintf( type_name, sizeof( type_name ), "%zu%s", std::strlen( class_name ), class_name );
		else
			std::snprintf( type_name, sizeof( type_name ), ".?AV%s@@", class_name );

		return os::linux_build ? find_gcc_vtable( module, type_name ) : find_msvc_vtable( module, type_name );
	}

	// whether an object's class is the module's, by the type data in front of its method table. a copy of the table
	// that another plugin gave the object has that too.
	inline bool made_by( const Module& module, const void* object ) noexcept {
		const void* const* const methods = object ? *static_cast< const void* const* const* >( object ) : nullptr;
		return methods && module.contains( Address{ methods[ -1 ] } );
	}

	// the first object in the image's writable sections whose vtable pointer is vtable: a global instance of the
	// class. null when there is none.
	inline void* find_global_object( const Module& module, void** vtable ) noexcept {
		if( !module || !vtable )
			return nullptr;

		const image::sections_t sections = module.sections( );

		for( std::size_t index = 0; index < sections.m_count; ++index ) {
			const image::section_t& section = sections.m_sections[ index ];
			if( !os::writable( section.m_protection ) )
				continue;

			// every pointer in it.
			auto* const       begin = section.m_base.as< void*** >( );
			const std::size_t count = section.m_size / sizeof( void* );

			for( std::size_t slot = 0; slot < count; ++slot )
				if( begin[ slot ] == vtable )
					return begin + slot;
		}

		return nullptr;
	}
}
