#pragma once

#include "mod_loader.h"
#include "test_client.h"

#include <string>

namespace p2sr::tests {
	// a client whose mods come from a test's folders only, with what its loader takes from the build in the test's hands.
	class ModsClient : public TestClient {
	public:
		ModsClient( );

		// the folder the first-party mods ship in; none by default.
		void set_client_folder( const std::string& folder );

		// the native mods that count as first-party, and the content mods approved for runs, each ended by a null id. the
		// build's own by default.
		void set_first_party( const mods::first_party_mod_t* list );
		void set_approved( const mods::approved_content_t* list );

		// takes the mods out if they are in, and loads those of this player's folder. what else is in stays in.
		bool load( const std::string& user_data );
		void unload( );

		mods::ModLoader& loader( ) const {
			return get< mods::ModLoader >( );
		}

		// what a mod published under this name, as text; "(none)" without it.
		std::string value( const char* mod, const char* name ) const;
	};
}
