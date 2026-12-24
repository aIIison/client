#include "viewmodel_sway.h"

#include "client/view_model.h"
#include "console.h"
#include "linux_build.h"
#include "signature_patch.h"

namespace p2sr {

	namespace {
		// a return, which on Windows also takes the three arguments off the stack.
		constexpr const char* return_code = os::linux_build ? "C3" : "C2 0C 00";
	}

	ViewmodelSway::~ViewmodelSway( ) {
		remove( );
	}

	bool ViewmodelSway::install( ) {
		remove( );

		// the return covers whole instructions, and nothing jumps into them (docs/re/viewmodel.md).
		const Signature& lag = sdk::C_BaseViewModel::CalcViewModelLag.signature( );
		if( !signature_patch( lag.text( ), 0, return_code, m_original, m_return ) )
			return false;

		m_function = lag.find( ).m_address;
		return installed( );
	}

	void ViewmodelSway::remove( ) {
		m_patch.remove( );
		m_function = { };
	}

	void ViewmodelSway::set_enabled( bool enabled ) {
		if( !installed( ) )
			return;

		// off: the game's bytes again. the game test reads these lines.
		if( !enabled ) {
			if( m_patch.installed( ) && m_patch.remove( ) )
				console_detail( "[p2sr] no_weapon_sway: the view model's lag runs again\n" );

			return;
		}

		// on: the function returns at once.
		if( !m_patch.installed( ) && m_patch.install( m_function.as< void* >( ), m_original, m_return ) )
			console_detail( "[p2sr] no_weapon_sway: the view model's lag returns at once\n" );
	}

}
