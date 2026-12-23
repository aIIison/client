#include "hold_fov.h"

#include "pattern.h"
#include "signature_patch.h"

#include <cstring>
#include <vector>

namespace p2sr {

	namespace {
		// the one match of signature in [start, start + length), or null for none or more than one.
		Address find_once( Address start, std::size_t length, const char* signature ) {
			const pattern::bytes_t bytes = pattern::parse( signature ? signature : "" );
			const Address          first = pattern::find( start, length, bytes );
			if( !first )
				return { };

			const std::size_t used = first.as< std::uintptr_t >( ) - start.as< std::uintptr_t >( ) + 1;
			return pattern::find( first.add( 1 ), length - used, bytes ) ? Address{ } : first;
		}

		// whether [address, address + size) lies inside [begin, end).
		bool inside( std::uintptr_t address, std::size_t size, Address begin, Address end ) noexcept {
			return address >= begin.as< std::uintptr_t >( ) && address <= end.as< std::uintptr_t >( ) &&
			       size <= end.as< std::uintptr_t >( ) - address;
		}

		// whether the ConVarRef built at match is for the write's cvar. its name is a string of the same module.
		bool named( Address match, const cvar_write_t& write, Address image_begin, Address image_end ) noexcept {
			const std::size_t size = std::strlen( write.m_name ) + 1;
			const auto        name = match.operand< std::uintptr_t >( write.m_xref_name );
			if( !inside( name, size, image_begin, image_end ) )
				return false;

			return std::memcmp( reinterpret_cast< const void* >( name ), write.m_name, size ) == 0;
		}

		// where the copy builds the ConVarRef for the write's cvar, or null for nowhere or more than once.
		Address find_construction( Address function, std::size_t length, Address image_begin, Address image_end,
		                           const cvar_write_t& write ) {
			const pattern::bytes_t bytes = pattern::parse( write.m_cvar_ref );
			Address                construct{ };

			for( Address match = pattern::find( function, length, bytes ); match; ) {
				// is it the cvar's, and the only one?
				if( named( match, write, image_begin, image_end ) ) {
					if( construct )
						return { };

					construct = match;
				}

				// go on one byte further.
				const std::size_t used = match.as< std::uintptr_t >( ) - function.as< std::uintptr_t >( ) + 1;
				match = used < length ? pattern::find( match.add( 1 ), length - used, bytes ) : Address{ };
			}

			return construct;
		}
	}

	cvar_write_t held_write( const game::fixes_signatures_t& signatures, held_cvar_t cvar ) noexcept {
		cvar_write_t write{ };

		// the portal gun's.
		if( cvar == held_cvar_t::viewmodel_fov ) {
			write.m_name           = "cl_viewmodelfov";
			write.m_cvar_ref       = signatures.viewmodel_fov_cvar_ref;
			write.m_xref_name      = signatures.xref_viewmodel_fov_cvar_name;
			write.m_xref_ref       = signatures.xref_viewmodel_fov_cvar_ref;
			write.m_write          = signatures.viewmodel_fov_write;
			write.m_xref_write_ref = signatures.xref_viewmodel_fov_write_ref;
			write.m_call           = signatures.viewmodel_fov_write_call;
			write.m_skip           = signatures.viewmodel_fov_write_skip;

			return write;
		}

		// the game's.
		write.m_name           = "cl_fov";
		write.m_cvar_ref       = signatures.fov_cvar_ref;
		write.m_xref_name      = signatures.xref_fov_cvar_name;
		write.m_xref_ref       = signatures.xref_fov_cvar_ref;
		write.m_write          = signatures.fov_write;
		write.m_xref_write_ref = signatures.xref_fov_write_ref;
		write.m_call           = signatures.fov_write_call;
		write.m_skip           = signatures.fov_write_skip;

		return write;
	}

	bool cvar_write_patch( const cvar_write_t& write, std::vector< std::uint8_t >& original,
	                       std::vector< std::uint8_t >& skip ) {
		original.clear( );
		skip.clear( );

		if( write.m_call < 0 )
			return false;

		const auto call = static_cast< std::size_t >( write.m_call );
		if( !signature_patch( write.m_write, call, write.m_skip, original, skip ) )
			return false;

		// the call lasts to the signature's end, and all of it has to go.
		return skip.size( ) == pattern::parse( write.m_write ).size( ) - call;
	}

	Address cvar_write_call( Address function, Address image_begin, Address image_end, std::ptrdiff_t search_length,
	                         const cvar_write_t& write ) noexcept {
		if( !function || search_length <= 0 )
			return { };

		if( !write.m_name || !write.m_cvar_ref || !write.m_write )
			return { };

		// the copy has to lie in the module.
		const auto length = static_cast< std::size_t >( search_length );
		if( !inside( function.as< std::uintptr_t >( ), length, image_begin, image_end ) )
			return { };

		// the cvar's ConVarRef, the write, and the bytes the write's call should have.
		Address                     construct{ };
		Address                     call_site{ };
		std::vector< std::uint8_t > original;
		std::vector< std::uint8_t > skip;

		try {
			construct = find_construction( function, length, image_begin, image_end, write );
			call_site = find_once( function, length, write.m_write );

			if( !construct || !call_site || !cvar_write_patch( write, original, skip ) )
				return { };
		} catch( ... ) {
			return { };
		}

		// the write goes through that same ConVarRef.
		const auto reference = construct.operand< std::uintptr_t >( write.m_xref_ref );
		if( !inside( reference, sizeof( void* ), image_begin, image_end ) ||
		    call_site.operand< std::uintptr_t >( write.m_xref_write_ref ) != reference )
			return { };

		// and the call is as expected.
		const Address call = call_site.add( write.m_call );
		if( !inside( call.as< std::uintptr_t >( ), original.size( ), image_begin, image_end ) ||
		    std::memcmp( call.as< const void* >( ), original.data( ), original.size( ) ) != 0 )
			return { };

		return call;
	}

	HoldFov::~HoldFov( ) {
		remove( );
	}

	bool HoldFov::install( const portal2_modules_t& modules, held_cvar_t cvar ) {
		remove( );

		const game::fixes_signatures_t* game   = game::fixes( );
		const Module&                   client = modules.m_client;
		if( !game || !client || !game->fov_layout_add )
			return false;

		// the bytes to skip, the same in every copy.
		const cvar_write_t write = held_write( *game, cvar );
		if( !cvar_write_patch( write, m_original, m_skip ) )
			return false;

		// each copy of the layout update has its own entry, and the same bytes at the call, so each is
		// searched by itself.
		const char* const                 layouts[ copy_count ]{ game->fov_layout_add, game->fov_layout_remove };
		std::array< Address, copy_count > sites{ };
		std::size_t                       count = 0;

		for( const char* layout : layouts ) {
			if( !layout )
				continue;

			const Address site = cvar_write_call( client.find( layout ), client.base( ), client.end( ),
			                                      game->fov_search_length, write );

			if( !site )
				return false;

			sites[ count ] = site;
			++count;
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

		// off.
		if( !enabled ) {
			unpatch( );
			return;
		}

		// every copy, or none when one refuses.
		for( std::size_t index = 0; index < m_count; ++index ) {
			if( m_patches[ index ].installed( ) )
				continue;

			if( !m_patches[ index ].install( m_sites[ index ].as< void* >( ), m_original, m_skip ) ) {
				unpatch( );
				return;
			}
		}
	}

	void HoldFov::unpatch( ) {
		for( BytePatch& patch : m_patches )
			patch.remove( );
	}

}
