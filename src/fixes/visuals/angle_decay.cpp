#include "angle_decay.h"

#include "console.h"
#include "fixes_signatures.h"
#include "interfaces/client.h"
#include "os.h"
#include "x86.h"

#include <cstring>
#include <vector>

namespace p2sr {

	AngleDecay*                                 AngleDecay::m_instance{ };
	std::atomic< AngleDecay::apply_mouse_fn_t > AngleDecay::m_original{ };

	float P2SR_CDECL precise_acos( float cosine ) noexcept {
		return std::acos( cosine );
	}

	AngleDecay::~AngleDecay( ) {
		remove( );
	}

	bool AngleDecay::install( const portal2_modules_t& modules, sdk::IClientEntityList* entities ) {
		remove( );
		const game::fixes_signatures_t* game = game::fixes( );
		if( m_instance || !game || !modules.m_client || !game->apply_mouse )
			return false;

		const Address function = modules.m_client.find( game->apply_mouse );
		if( !function )
			return false;

		const Address local_player = function.add( game->apply_mouse_local_player_call ).call_target( );
		const Address portal_local = function.add( game->apply_mouse_portal_local_call ).call_target( );
		if( !local_player || !portal_local )
			return false;

		// Linux has no apply_mouse_acos: its game needs no minor fix.
		if( game->apply_mouse_acos ) {
			const Address acos_site = modules.m_client.find( game->apply_mouse_acos );
			const Address acos_call = acos_site ? acos_site.add( game->xref_apply_mouse_acos ) : Address{ };
			if( !acos_call || !acos_call.call_target( ) || !build_thunk( ) )
				return false;

			m_acos_call = acos_call.as< std::uint8_t* >( );
			std::memcpy( m_acos_original, m_acos_call, sizeof( m_acos_original ) );
		}

		m_function     = function.as< void* >( );
		m_local_player = local_player.as< local_player_fn_t >( );
		m_portal_local = portal_local.as< portal_local_fn_t >( );
		m_entities     = entities;
		m_up_offset    = game->portal_local_up;
		m_prologue     = game->apply_mouse_prologue;
		m_min_pitch    = game->small_angle_decay_min_pitch;

		// the input object only the test needs; the rows work without it.
		const Address input = game->client_input ? modules.m_client.find( game->client_input ) : Address{ };
		m_input             = input ? input.operand< void** >( game->xref_client_input ) : nullptr;
		m_apply_mouse_slot  = game->apply_mouse_slot;
		m_instance          = this;

		return true;
	}

	bool AngleDecay::build_thunk( ) {
		// the thunk takes the game's x87 calling convention, the argument in
		// st0 and the result there too, to a cdecl call:
		//   sub esp, 4 ; fstp dword [esp] ; call precise_acos ; add esp, 4 ; ret
		// a cdecl float comes back in st0, and nothing in ApplyMouse keeps a
		// caller-saved register across the call (docs/re/angle_decay.md).
		const std::size_t size = os::page_size( );
		auto* const thunk = static_cast< std::uint8_t* >( os::allocate_pages( size, os::protection_t::read_write ) );
		if( !thunk )
			return false;

		std::vector< std::uint8_t > code{ 0x83, 0xec, 0x04, 0xd9, 0x1c, 0x24 };
		const auto                  call = x86::relative_call( Address{ thunk + code.size( ) },
		                                                       Address{ reinterpret_cast< void* >( &precise_acos ) } );
		code.insert( code.end( ), call.begin( ), call.end( ) );
		code.insert( code.end( ), { 0x83, 0xc4, 0x04, 0xc3 } );
		std::memcpy( thunk, code.data( ), code.size( ) );

		os::protection_t ignored{ };
		if( call.empty( ) || !os::protect( thunk, size, os::protection_t::read_execute, &ignored ) ) {
			os::free_pages( thunk, size );
			return false;
		}

		os::flush_instruction_cache( thunk, size );

		m_thunk      = thunk;
		m_thunk_size = size;

		return true;
	}

	void AngleDecay::remove( ) {
		set_small_enabled( false );

		// the thunk stays while another tool's later patch keeps ours in place.
		const bool restored = m_acos_patch.remove( );
		if( restored && m_thunk )
			os::free_pages( m_thunk, m_thunk_size );

		if( restored ) {
			m_thunk      = nullptr;
			m_thunk_size = 0;
		}

		m_function  = nullptr;
		m_acos_call = nullptr;
		m_input     = nullptr;

		if( m_instance == this )
			m_instance = nullptr;
	}

	void AngleDecay::set_minor_enabled( bool enabled ) {
		if( !minor_available( ) )
			return;

		// one line each time the patch goes in or out; the game test reads it.
		const std::vector< std::uint8_t > original( std::begin( m_acos_original ), std::end( m_acos_original ) );

		if( !enabled && m_acos_patch.installed( ) && m_acos_patch.remove( ) )
			console_detail( "[p2sr] no_minor_angle_decay: the view's arc cosine is the game's again\n" );
		else if( enabled && !m_acos_patch.installed( ) && m_thunk &&
		         m_acos_patch.install( m_acos_call, original, m_thunk ) )
			console_detail( "[p2sr] no_minor_angle_decay: the view's arc cosine is computed in float\n" );
	}

	void AngleDecay::set_small_enabled( bool enabled ) {
		if( !enabled ) {
			if( m_apply_mouse.installed( ) && m_apply_mouse.remove( ) ) {
				m_original.store( nullptr, std::memory_order_release );
				console_detail( "[p2sr] no_small_angle_decay: off\n" );
			}

			return;
		}

		if( !installed( ) || m_apply_mouse.installed( ) )
			return;

		if( m_apply_mouse.install( m_function, m_prologue, reinterpret_cast< void* >( &ApplyMouse ) ) ) {
			m_original.store( reinterpret_cast< apply_mouse_fn_t >( m_apply_mouse.trampoline( ) ),
			                  std::memory_order_release );
			console_detail( "[p2sr] no_small_angle_decay: an axis the mouse didn't move keeps its angle\n" );
		}
	}

	bool AngleDecay::upright( int slot ) const noexcept {
		void* const player = m_entities && slot >= 0 ? m_entities->GetClientEntity( slot + 1 ) : nullptr;
		if( !player )
			return false;

		const std::uint8_t* local = m_portal_local( player );
		if( !local )
			return false;

		float up[ 3 ];
		std::memcpy( up, local + m_up_offset, sizeof( up ) );

		return up[ 2 ] == 1.0f;
	}

	bool AngleDecay::hold_still( int passes, float mouse_y, float ( &angles )[ 3 ] ) const {
		// the input object, the one whose vtable holds ApplyMouse, and a
		// player for ApplyMouse to read (it returns at once without one).
		void* const input = installed( ) && m_input ? *m_input : nullptr;
		if( !input || ( *static_cast< void*** >( input ) )[ m_apply_mouse_slot ] != m_function ||
		    !m_local_player( -1 ) )
			return false;

		// a user command ApplyMouse writes the mouse into; the game's is
		// smaller than this.
		alignas( 16 ) std::uint8_t command[ 0x100 ]{ };
		const auto                 apply = reinterpret_cast< apply_mouse_fn_t >( m_function );

		for( int pass = 0; pass < passes; ++pass )
			apply( input, 0, angles, command, 0.0f, mouse_y );

		return true;
	}

	void P2SR_THISCALL_HOOK AngleDecay::ApplyMouse( void* input P2SR_EDX, int slot, float* angles, void* command,
	                                                float mouse_x, float mouse_y ) {
		const apply_mouse_fn_t original = m_original.load( std::memory_order_acquire );
		AngleDecay* const      self     = m_instance;

		if( !original )
			return;

		if( !self || !angles ) {
			original( input, slot, angles, command, mouse_x, mouse_y );
			return;
		}

		const float before[ 3 ]{ angles[ 0 ], angles[ 1 ], angles[ 2 ] };
		original( input, slot, angles, command, mouse_x, mouse_y );

		float after[ 3 ]{ angles[ 0 ], angles[ 1 ], angles[ 2 ] };
		hold_unmoved_angles( before, after, mouse_x, mouse_y, self->upright( slot ), self->m_min_pitch );
		angles[ 0 ] = after[ 0 ];
		angles[ 1 ] = after[ 1 ];
	}

}
