#include "viewmodel_sway.h"

#include "client/view_model.h"
#include "console.h"
#include "linux_build.h"
#include "opcodes.h"
#include "signature_patch.h"

namespace p2sr {

	namespace {
		// a return, which on Windows also takes the three arguments off the stack.
		std::vector< std::uint8_t > return_code( ) {
			if( os::linux_build )
				return { x86::ret };

			return { x86::ret_imm16, 3 * sizeof( void* ), 0 };
		}
	}

	ViewmodelSway::ViewmodelSway( )
	    : Feature{ "no_weapon_sway", "keep the portal gun fixed in view instead of trailing behind as you turn" } {
		row( "Portal gun", "No weapon sway", "The portal gun stays still as you turn." );
		off_by_default( );
		goes_in( stage_t::first_frame );
	}

	ViewmodelSway::~ViewmodelSway( ) {
		remove( );
	}

	void ViewmodelSway::install( ) {
		// the return covers whole instructions, and nothing jumps into them (docs/re/viewmodel.md).
		const Signature& lag = sdk::C_BaseViewModel::CalcViewModelLag.signature( );
		m_return             = return_code( );

		if( signature_patch( lag.text( ), 0, m_return, m_original ) )
			m_function = lag.find( ).m_address;

		if( !m_function )
			fail( lag.ported( ) ? "the view model's lag function wasn't found on this build; the portal gun sways as the "
			                      "game has it"
			                    : "not ported to this OS yet; the portal gun sways as the game has it" );
	}

	void ViewmodelSway::remove( ) {
		m_patch.remove( );
		m_function = { };
	}

	void ViewmodelSway::set_enabled( bool on ) {
		// off: the game's bytes again. the game test reads these lines.
		if( !on ) {
			if( m_patch.remove( ) )
				console_detail( "[p2sr] no_weapon_sway: the view model's lag runs again\n" );

			return;
		}

		// on: the function returns at once.
		if( m_patch.install( m_function.as< void* >( ), m_original, m_return ) )
			console_detail( "[p2sr] no_weapon_sway: the view model's lag returns at once\n" );
	}

}
