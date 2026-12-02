#include "viewmodel_sway.h"

#include "console.h"
#include "fixes_signatures.h"
#include "pattern.h"

namespace p2sr {

	bool entry_patch( const char* signature, const char* replacement, std::vector< std::uint8_t >& original, std::vector< std::uint8_t >& patched ) {
		original.clear( );
		patched.clear( );
		if( !signature || !replacement )
			return false;

		const pattern::bytes_t entry = pattern::parse( signature );
		const pattern::bytes_t bytes = pattern::parse( replacement );
		if( bytes.empty( ) || bytes.size( ) > entry.size( ) )
			return false;

		for( std::size_t index = 0; index < bytes.size( ); ++index ) {
			if( entry[ index ].m_wildcard || bytes[ index ].m_wildcard ) {
				original.clear( );
				patched.clear( );
				return false;
			}
			original.push_back( entry[ index ].m_value );
			patched.push_back( bytes[ index ].m_value );
		}
		return true;
	}

	ViewmodelSway::~ViewmodelSway( ) {
		remove( );
	}

	bool ViewmodelSway::install( const portal2_modules_t& modules ) {
		remove( );
		const game::fixes_signatures_t* game = game::fixes( );
		if( !game || !modules.m_client || !game->view_model_lag )
			return false;

		// the replacement is whole instructions at the entry: nothing jumps
		// into the bytes it covers (docs/re/viewmodel.md).
		if( !entry_patch( game->view_model_lag, game->view_model_lag_return, m_original, m_return ) )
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

		// one line each time the patch goes in or out; the game test reads it.
		if( !enabled && m_patch.installed( ) && m_patch.remove( ) )
			console_print( "[p2sr] no_weapon_sway: the view model's lag runs again\n" );
		else if( enabled && !m_patch.installed( ) && m_patch.install( m_function.as< void* >( ), m_original, m_return ) )
			console_print( "[p2sr] no_weapon_sway: the view model's lag returns at once\n" );
	}

}
