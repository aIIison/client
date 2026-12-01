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

	bool fov_write_patch( const game::fixes_signatures_t& signatures, std::vector< std::uint8_t >& original, std::vector< std::uint8_t >& skip ) {
		original.clear( );
		skip.clear( );
		if( !signatures.fov_write || !signatures.fov_write_skip || signatures.fov_write_call < 0 )
			return false;

		const pattern::bytes_t write = pattern::parse( signatures.fov_write );
		const pattern::bytes_t patch = pattern::parse( signatures.fov_write_skip );
		const auto             call  = static_cast< std::size_t >( signatures.fov_write_call );
		if( call >= write.size( ) || patch.size( ) != write.size( ) - call )
			return false;

		for( std::size_t index = 0; index < patch.size( ); ++index ) {
			if( write[ call + index ].m_wildcard || patch[ index ].m_wildcard )
				return false;
			original.push_back( write[ call + index ].m_value );
			skip.push_back( patch[ index ].m_value );
		}
		return true;
	}

	Address fov_write_call( Address function, Address image_begin, Address image_end, const game::fixes_signatures_t& signatures ) noexcept {
		if( !function || !signatures.fov_cvar_ref || !signatures.fov_write || signatures.fov_search_length <= 0 )
			return { };

		const auto length = static_cast< std::size_t >( signatures.fov_search_length );
		if( !inside( function.as< std::uintptr_t >( ), length, image_begin, image_end ) )
			return { };

		// the lazy ConVarRef built with the name "cl_fov", a string of this
		// module: exactly one of the constructions in the copy.
		constexpr char cvar_name[]{ "cl_fov" };
		const auto     named = [ & ]( Address match ) {
            const auto name = match.at< std::uintptr_t >( signatures.xref_fov_cvar_name );
            return inside( name, sizeof( cvar_name ), image_begin, image_end ) && std::memcmp( reinterpret_cast< const void* >( name ), cvar_name, sizeof( cvar_name ) ) == 0;
		};
		Address construct{ };
		Address write{ };
		try {
			const pattern::bytes_t bytes = pattern::parse( signatures.fov_cvar_ref );
			for( Address match = pattern::find( function, length, bytes ); match; ) {
				if( named( match ) ) {
					if( construct )
						return { };
					construct = match;
				}
				const std::size_t used = match.as< std::uintptr_t >( ) - function.as< std::uintptr_t >( ) + 1;
				match                  = used < length ? pattern::find( match.add( 1 ), length - used, bytes ) : Address{ };
			}
			write = find_once( function, length, signatures.fov_write );
		} catch( ... ) {
			return { };
		}
		if( !construct || !write )
			return { };

		// and the SetValue goes through that same ConVarRef.
		const auto reference = construct.at< std::uintptr_t >( signatures.xref_fov_cvar_ref );
		if( !inside( reference, sizeof( void* ), image_begin, image_end ) || write.at< std::uintptr_t >( signatures.xref_fov_write_ref ) != reference )
			return { };

		std::vector< std::uint8_t > original, skip;
		try {
			if( !fov_write_patch( signatures, original, skip ) )
				return { };
		} catch( ... ) {
			return { };
		}
		const Address call = write.add( signatures.fov_write_call );
		if( !inside( call.as< std::uintptr_t >( ), original.size( ), image_begin, image_end ) || std::memcmp( call.as< const void* >( ), original.data( ), original.size( ) ) != 0 )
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
		if( !game || !client || !game->fov_layout_add || !fov_write_patch( *game, m_original, m_skip ) )
			return false;

		// each copy of the layout update has its own entry (one on Linux);
		// the call sites in them are byte for byte the same, so each is looked
		// for in its copy.
		const char* const                 layouts[ copy_count ]{ game->fov_layout_add, game->fov_layout_remove };
		std::array< Address, copy_count > sites{ };
		std::size_t                       count = 0;
		for( const char* layout : layouts ) {
			if( !layout )
				continue;
			sites[ count ] = fov_write_call( client.find( layout ), client.base( ), client.end( ), *game );
			if( !sites[ count++ ] )
				return false;
		}

		m_sites = sites;
		m_count = count;
		return true;
	}

	void HoldFov::remove( ) {
		set_enabled( false );
		m_sites = { };
		m_count = 0;
	}

	void HoldFov::set_enabled( bool enabled ) {
		if( !installed( ) )
			return;

		if( !enabled ) {
			for( BytePatch& patch : m_patches )
				patch.remove( );
			return;
		}

		for( std::size_t index = 0; index < m_count; ++index ) {
			if( m_patches[ index ].installed( ) )
				continue;
			if( !m_patches[ index ].install( m_sites[ index ].as< void* >( ), m_original, m_skip ) ) {
				for( BytePatch& patch : m_patches )
					patch.remove( );
				return;
			}
		}
	}

}
