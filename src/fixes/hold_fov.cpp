#include "hold_fov.h"

#include "pattern.h"

#include <cstring>
#include <vector>

namespace p2sr {

	namespace {
		// the one match of signature in [start, start + length); null for
		// none or more than one.
		Address find_once( Address start, std::size_t length, const char* signature ) {
			const pattern::bytes_t bytes = pattern::parse( signature ? signature : "" );
			const Address          first = pattern::find( start, length, bytes );
			if( !first )
				return { };

			const std::size_t used = first.as< std::uintptr_t >( ) - start.as< std::uintptr_t >( ) + 1;
			return pattern::find( first.add( 1 ), length - used, bytes ) ? Address{ } : first;
		}

		// [address, address + size) lies inside [begin, end).
		bool inside( std::uintptr_t address, std::size_t size, Address begin, Address end ) noexcept {
			return address >= begin.as< std::uintptr_t >( ) && address <= end.as< std::uintptr_t >( ) && size <= end.as< std::uintptr_t >( ) - address;
		}
	}

	Address fov_write_call( Address function, Address image_begin, Address image_end, const game::fixes_signatures_t& signatures ) noexcept {
		if( !function || !signatures.fov_cvar_ref || !signatures.fov_write || signatures.fov_search_length <= 0 )
			return { };

		const auto length = static_cast< std::size_t >( signatures.fov_search_length );
		if( !inside( function.as< std::uintptr_t >( ), length, image_begin, image_end ) )
			return { };

		Address construct{ };
		Address write{ };
		try {
			construct = find_once( function, length, signatures.fov_cvar_ref );
			write     = find_once( function, length, signatures.fov_write );
		} catch( ... ) {
			return { };
		}
		if( !construct || !write )
			return { };

		// the lazy ConVarRef is built with the name "cl_fov", a string of
		// this module.
		constexpr char cvar_name[]{ "cl_fov" };
		const auto     name = construct.at< std::uintptr_t >( signatures.xref_fov_cvar_name );
		if( !inside( name, sizeof( cvar_name ), image_begin, image_end ) || std::memcmp( reinterpret_cast< const void* >( name ), cvar_name, sizeof( cvar_name ) ) != 0 )
			return { };

		// and the SetValue goes through that same ConVarRef.
		const auto reference = construct.at< std::uintptr_t >( signatures.xref_fov_cvar_ref );
		if( !inside( reference, sizeof( void* ), image_begin, image_end ) || write.at< std::uintptr_t >( signatures.xref_fov_write_ref ) != reference )
			return { };

		const Address call = write.add( signatures.fov_write_call );
		if( !inside( call.as< std::uintptr_t >( ), fov_write_original.size( ), image_begin, image_end ) ||
		    std::memcmp( call.as< const void* >( ), fov_write_original.data( ), fov_write_original.size( ) ) != 0 )
			return { };

		return call;
	}

	HoldFov::~HoldFov( ) {
		remove( );
	}

	bool HoldFov::install( const portal2_modules_t& modules ) {
		remove( );
		const game::fixes_signatures_t* game   = game::fixes( );
		const Module&                   client = modules.m_client;
		if( !game || !client || !game->fov_layout_add || !game->fov_layout_remove )
			return false;

		// each copy of the layout update has its own entry; the call sites in
		// them are byte for byte the same, so each is looked for in its copy.
		const Address                     copies[ copy_count ]{ client.find( game->fov_layout_add ), client.find( game->fov_layout_remove ) };
		std::array< Address, copy_count > sites{ };
		for( std::size_t index = 0; index < copy_count; ++index ) {
			sites[ index ] = fov_write_call( copies[ index ], client.base( ), client.end( ), *game );
			if( !sites[ index ] )
				return false;
		}

		m_sites = sites;
		return true;
	}

	void HoldFov::remove( ) {
		set_enabled( false );
		m_sites = { };
	}

	void HoldFov::set_enabled( bool enabled ) {
		if( !installed( ) )
			return;

		if( !enabled ) {
			for( BytePatch& patch : m_patches )
				patch.remove( );
			return;
		}

		const std::vector< std::uint8_t > original{ fov_write_original.begin( ), fov_write_original.end( ) };
		const std::vector< std::uint8_t > skip{ fov_write_skip.begin( ), fov_write_skip.end( ) };
		for( std::size_t index = 0; index < copy_count; ++index ) {
			if( m_patches[ index ].installed( ) )
				continue;
			if( !m_patches[ index ].install( m_sites[ index ].as< void* >( ), original, skip ) ) {
				for( BytePatch& patch : m_patches )
					patch.remove( );
				return;
			}
		}
	}

}
