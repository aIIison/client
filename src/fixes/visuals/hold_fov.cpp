#include "hold_fov.h"

#include "client/split_screen.h"
#include "fixes.h"
#include "opcodes.h"
#include "pattern.h"
#include "signature_patch.h"

#include <cstring>
#include <string>
#include <vector>

namespace p2sr {

	namespace {
		// Windows. the two copies test for the second ref's first use in different ways, so only the end they share is
		// matched, which is there for every cvar.
		constexpr cvar_write_t windows_fov{
		    "cl_fov", "F6 05 ? ? ? ? 01 75 16 83 0D ? ? ? ? 01 68 [1: ? ? ? ?] B9 [2: ? ? ? ?] E8",
		    "8B 0D [1: ? ? ? ?] 8B 11 F3 0F 10 45 F8 8B 42 08 83 C4 14 F3 0F 11 04 24 [2: FF D0]", 0x400 };
		constexpr cvar_write_t windows_viewmodel_fov{
		    "cl_viewmodelfov", "68 [1: ? ? ? ?] B9 [2: ? ? ? ?] E8",
		    "8B 0D [1: ? ? ? ?] 8B 11 F3 0F 10 45 F4 8B 42 08 51 F3 0F 11 04 24 [2: FF D0]", 0x400 };

		// Linux.
		constexpr const char*  linux_cvar_ref{ "83 EC 08 68 [1: ? ? ? ?] 68 [2: ? ? ? ?] E8" };
		constexpr cvar_write_t linux_fov{
		    "cl_fov", linux_cvar_ref, "A1 [1: ? ? ? ?] 83 C4 18 8B 10 FF 75 BC 50 [2: FF 52 04]", 0x500 };
		constexpr cvar_write_t linux_viewmodel_fov{ "cl_viewmodelfov", linux_cvar_ref,
		                                            "A1 [1: ? ? ? ?] 59 5B 8B 10 FF 75 C0 50 [2: FF 52 04]", 0x500 };

		// the one match of signature in [start, start + length), or null for none or more than one.
		Address find_once( Address start, std::size_t length, const std::string& signature ) {
			const pattern::bytes_t bytes = pattern::parse( signature );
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

		// the address that stands in marked bytes of the code at match.
		std::uintptr_t address_in( Address match, const marked_bytes_t& mark ) noexcept {
			return match.operand< std::uintptr_t >( static_cast< std::ptrdiff_t >( mark.m_offset ) );
		}

		// whether a cvar's name is at that address: a string of the same module.
		bool named( std::uintptr_t address, const char* name, Address image_begin, Address image_end ) noexcept {
			const std::size_t size = std::strlen( name ) + 1;
			if( !inside( address, size, image_begin, image_end ) )
				return false;

			return std::memcmp( reinterpret_cast< const void* >( address ), name, size ) == 0;
		}

		// where the copy builds the ConVarRef for the write's cvar, or null for nowhere or more than once.
		Address find_construction( Address function, Address image_begin, Address image_end, const cvar_write_t& write,
		                           const marked_signature_t& cvar_ref ) {
			const pattern::bytes_t bytes  = pattern::parse( cvar_ref.m_bytes );
			const std::size_t      length = write.m_search_length;
			Address                construct{ };

			for( Address match = pattern::find( function, length, bytes ); match; ) {
				// is it the cvar's, and the only one?
				const std::uintptr_t name = address_in( match, cvar_ref.m_numbered[ 0 ] );
				if( named( name, write.m_name, image_begin, image_end ) ) {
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

	cvar_write_t held_write( held_cvar_t cvar, bool linux_client ) noexcept {
		if( cvar == held_cvar_t::viewmodel_fov )
			return linux_client ? linux_viewmodel_fov : windows_viewmodel_fov;

		return linux_client ? linux_fov : windows_fov;
	}

	std::vector< std::uint8_t > skipped_call( bool linux_client ) {
		// GCC's caller pops the arguments. MSVC's thiscall pops its float itself, so something has to do that.
		if( linux_client )
			return { x86::nop, x86::nop, x86::nop };

		return { x86::pop_eax, x86::nop };
	}

	bool cvar_write_patch( const cvar_write_t& write, const std::vector< std::uint8_t >& skip,
	                       std::vector< std::uint8_t >& original ) {
		// all of the call has to go.
		const marked_bytes_t call = parse_marks( write.m_write ).m_numbered[ 1 ];
		return skip.size( ) == call.m_size && signature_patch( write.m_write, call.m_offset, skip, original );
	}

	Address cvar_write_call( Address function, Address image_begin, Address image_end,
	                         const cvar_write_t& write ) noexcept {
		// the copy has to lie in the module.
		if( !function || !inside( function.as< std::uintptr_t >( ), write.m_search_length, image_begin, image_end ) )
			return { };

		// the cvar's ConVarRef, and the write.
		marked_signature_t cvar_ref;
		marked_signature_t set_value;
		Address            construct{ };
		Address            call_site{ };

		try {
			cvar_ref  = parse_marks( write.m_cvar_ref );
			set_value = parse_marks( write.m_write );
			construct = find_construction( function, image_begin, image_end, write, cvar_ref );
			call_site = find_once( function, write.m_search_length, set_value.m_bytes );
		} catch( ... ) {
			return { };
		}

		if( !construct || !call_site )
			return { };

		// the write goes through that same ConVarRef.
		const std::uintptr_t reference = address_in( construct, cvar_ref.m_numbered[ 1 ] );
		if( !inside( reference, sizeof( void* ), image_begin, image_end ) ||
		    address_in( call_site, set_value.m_numbered[ 0 ] ) != reference )
			return { };

		return call_site.add( static_cast< std::ptrdiff_t >( set_value.m_numbered[ 1 ].m_offset ) );
	}

	CvarHold::~CvarHold( ) {
		remove( );
	}

	bool CvarHold::install( const Module& client, held_cvar_t cvar ) {
		remove( );

		// the bytes to skip, the same in every copy.
		const cvar_write_t write = held_write( cvar );
		m_skip                   = skipped_call( );
		if( !cvar_write_patch( write, m_skip, m_original ) )
			return false;

		// each copy of the layout update has its own entry, and the same bytes at the call, so each is searched by
		// itself. GCC made only one.
		const Signature* const layouts[ copy_count ]{ &sdk::VGui_OnSplitScreenStateChanged.signature( ),
		                                              &sdk::RemoveRemoteSplitScreenViewPlayer.signature( ) };

		std::array< Address, copy_count > sites{ };
		std::size_t                       count = 0;

		for( const Signature* layout : layouts ) {
			if( !layout->ported( ) )
				continue;

			const Address site = cvar_write_call( layout->find( ).m_address, client.base( ), client.end( ), write );
			if( !site )
				return false;

			sites[ count ] = site;
			++count;
		}

		m_sites = sites;
		m_count = count;

		return true;
	}

	void CvarHold::remove( ) {
		set_enabled( false );
		m_sites = { };
		m_count = 0;
	}

	void CvarHold::set_enabled( bool enabled ) {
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

	void CvarHold::unpatch( ) {
		for( BytePatch& patch : m_patches )
			patch.remove( );
	}

	// -- the rows --

	HoldFov::HoldFov( )
	    : Feature{ "hold_fov",
	               "keep the field of view you set (cl_fov) through every load instead of the game putting it back to "
	               "90" } {
		goes_in( stage_t::first_frame );
		needs< Fixes >( );
	}

	void HoldFov::install( ) {
		if( !m_hold.install( get< Fixes >( ).modules( ).m_client, held_cvar_t::fov ) )
			fail( "the client's cl_fov reset wasn't found on this build; cl_fov still works, but the game puts it back "
			      "to 90 on every load" );
	}

	void HoldFov::remove( ) {
		m_hold.remove( );
	}

	void HoldFov::set_enabled( bool on ) {
		m_hold.set_enabled( on );
	}

	HoldViewmodelFov::HoldViewmodelFov( )
	    : Feature{ "hold_viewmodel_fov",
	               "keep the portal gun field of view you set (cl_viewmodelfov) through every load instead of the game "
	               "putting it back to 50" } {
		goes_in( stage_t::first_frame );
		needs< Fixes >( );
	}

	void HoldViewmodelFov::install( ) {
		if( !m_hold.install( get< Fixes >( ).modules( ).m_client, held_cvar_t::viewmodel_fov ) )
			fail( "the client's cl_viewmodelfov reset wasn't found on this build; cl_viewmodelfov still works, but the "
			      "game puts it back to 50 on every load" );
	}

	void HoldViewmodelFov::remove( ) {
		m_hold.remove( );
	}

	void HoldViewmodelFov::set_enabled( bool on ) {
		m_hold.set_enabled( on );
	}

}
