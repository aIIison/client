#pragma once

#include "report.h"

#include <map>
#include <string>

// what a part of the client says of itself, as a demo has it.
namespace p2sr::tests {
	using states_t = std::map< std::string, std::string >;

	inline void keep_state( void* context, const char* name, const char* text ) {
		( *static_cast< states_t* >( context ) )[ name ] = text;
	}

	// every state that reporter's report( ) names: "on fps=30" by its name.
	template < typename reporter_t >
	states_t states_of( const reporter_t& reporter ) {
		Report   report;
		states_t states;

		report.start( &keep_state, &states );
		reporter.report( report );
		report.finish( );

		return states;
	}
}
