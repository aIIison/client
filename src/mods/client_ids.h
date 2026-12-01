#pragma once

#include <string>
#include <vector>

// the names the client binds a data model or a screen under. a mod's data
// model is named after its id, and its screens are "<id>_<name>", so a mod
// may not take any of these ids, and none of its screens may end up with one
// of these names.
namespace p2sr::mods {
	// every data model name and screen id the client registers.
	const std::vector< std::string >& client_ids( );

	// whether the client binds something under id.
	bool client_id( const std::string& id );
}
