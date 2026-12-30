#include "performance_switch.h"

#include "client.h"
#include "console.h"
#include "fixes.h"
#include "settings/feature_settings.h"

namespace p2sr {

	PerformanceSwitch::PerformanceSwitch( ) : SelfAdding{ "performance_switch", stage_t::first_frame } {
		needs< Fixes >( );
	}

	void PerformanceSwitch::install( ) {
		get< Fixes >( ).commands( ).add(
		    "p2sr_performance", "Switch every performance fix on or off: p2sr_performance 0|1.", &command );
	}

	// the rows themselves change, so what the client says about the run follows them.
	void PerformanceSwitch::set( bool on ) {
		// switching off: remember every row, unless they are off already.
		if( !on && !m_off ) {
			m_saved = client( ).features( );
			m_off   = true;
		}

		// switching on: what was remembered, or else the defaults. off is 0 for every row.
		feature_values_t values{ };

		if( on ) {
			values = m_off ? m_saved : default_features( );
			m_off  = false;
		}

		// all at once, so the fixes follow once.
		for( std::size_t index = 0; index < feature_count( ); ++index ) {
			const auto which = static_cast< feature_t >( index );
			if( !performance_row( which ) )
				continue;

			client( ).features( )[ index ] = values[ index ];
			get< settings::FeatureSettings >( ).set( which, values[ index ] );
		}

		client( ).apply_enabled_state( );
	}

	bool PerformanceSwitch::any_on( ) const {
		for( std::size_t index = 0; index < feature_count( ); ++index ) {
			const auto which = static_cast< feature_t >( index );
			if( performance_row( which ) && client( ).feature_active( which ) &&
			    client( ).feature( which ) > feature_info( which ).m_minimum )
				return true;
		}

		return false;
	}

	void PerformanceSwitch::command( const sdk::CCommand& command ) {
		PerformanceSwitch& performance = g_client.get< PerformanceSwitch >( );

		// without an argument it only answers.
		if( command.ArgC( ) == 1 ) {
			console_print( "[p2sr] performance fixes %s (p2sr_performance 0|1)\n", performance.any_on( ) ? "on" : "off" );
			return;
		}

		// with one it switches every row.
		bool on{ };
		if( !parse_toggle( command, on ) ) {
			console_print( "[p2sr] usage: p2sr_performance 0|1\n" );
			return;
		}

		performance.set( on );
		console_print( "[p2sr] performance fixes %s; run status %s\n", on ? "on" : "off",
		               run_status_name( g_client.run_status( ) ) );
	}

}
