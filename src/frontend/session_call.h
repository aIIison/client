#pragma once

#include "key_values.h"

namespace p2sr {

	// builds the KeyValues text into a tree, which the builder keeps alive for the call, and calls one of the
	// game's methods with it. false when the text doesn't build.
	template < typename method_t >
	bool call_with_tree( const method_t& method, const sdk::key_symbols_t& symbols, const char* root, const char* text ) {
		sdk::KeyValuesBuilder builder;
		sdk::KeyValues*       tree = builder.build( symbols, root, text );
		if( !tree )
			return false;

		method( tree );
		return true;
	}

}
