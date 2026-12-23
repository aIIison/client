#include "viewmodel_sway.h"

#include "console.h"
#include "fixes_signatures.h"
#include "signature_patch.h"

namespace p2sr {

	ViewmodelSway::~ViewmodelSway( ) {
		remove( );
	}

	bool ViewmodelSway::install( const portal2_modules_t& modules ) {
		remove( );

		const game::fixes_signatures_t* game = game::fixes( );
		if( !game || !modules.m_client || !game->view_model_lag )
			return false;

		// the replacement covers whole instructions, and nothing jumps into them (docs/re/viewmodel.md).
		if( !signature_patch( game->view_model_lag, 0, game->view_model_lag_return, m_original, m_return ) )
			return false;

		m_function = modules.m_client.find( game->view_model_lag );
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
