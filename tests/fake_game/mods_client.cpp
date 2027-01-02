#include "mods_client.h"

#include "events.h"
#include "mod_instance.h"
#include "private_member.h"

#include <memory>
#include <vector>

namespace p2sr::tests {
	using mods::ModLoader;

	namespace {
		using loaded_mods_t = std::vector< std::unique_ptr< ModLoader::instance_t > >;

		// what the loader takes from the build, and the mods it loaded.
		std::string ModLoader::*       g_client_folder{ };
		const mods::first_party_mod_t* ModLoader::* g_first_party{ };
		const mods::approved_content_t* ModLoader::* g_approved{ };
		loaded_mods_t ModLoader::* g_mods{ };
	}

	template struct private_member_t< g_client_folder, &ModLoader::m_client_folder >;
	template struct private_member_t< g_first_party, &ModLoader::m_first_party_mods >;
	template struct private_member_t< g_approved, &ModLoader::m_approved_content >;
	template struct private_member_t< g_mods, &ModLoader::m_mods >;

	// the tests' program may have mods beside it, which no test means.
	ModsClient::ModsClient( ) {
		set_client_folder( "no client folder" );
	}

	void ModsClient::set_client_folder( const std::string& folder ) {
		loader( ).*g_client_folder = folder;
	}

	void ModsClient::set_first_party( const mods::first_party_mod_t* list ) {
		loader( ).*g_first_party = list;
	}

	void ModsClient::set_approved( const mods::approved_content_t* list ) {
		loader( ).*g_approved = list;
	}

	bool ModsClient::load( const std::string& user_data ) {
		if( loader( ).works( ) )
			unload( );

		set_user_data( user_data.c_str( ) );
		return start< ModLoader >( );
	}

	void ModsClient::unload( ) {
		loader( ).remove( );
		events( ).remove_listeners( &loader( ) );
	}

	std::string ModsClient::value( const char* mod, const char* name ) const {
		using instance_t = ModLoader::instance_t;

		for( const std::unique_ptr< instance_t >& instance : loader( ).*g_mods ) {
			if( instance->m_manifest.m_id != mod )
				continue;

			for( const instance_t::value_t& value : instance->m_values ) {
				if( value.m_name != name )
					continue;

				switch( value.m_type ) {
				case P2SR_VALUE_TOGGLE:
					return value.m_toggle ? "1" : "0";

				case P2SR_VALUE_INTEGER:
					return std::to_string( value.m_integer );

				case P2SR_VALUE_DECIMAL:
					return std::to_string( value.m_decimal );

				default:
					return value.m_text.data( );
				}
			}
		}

		return "(none)";
	}
}
