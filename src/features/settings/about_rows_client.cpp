#include "about_rows.h"

#include "client.h"
#include "open_settings.h"
#include "version.h"

namespace p2sr::settings {
	void AboutRows::install( ) {
		if( !get< OpenSettings >( ).works( ) )
			return;

		const std::string folder = Client::core_folder( );

		if( !install( config( ), get< settings::OpenSettings >( ).screen( ), p2sr::version( ), folder.c_str( ) ) )
			fail( "their rows couldn't be added" );
	}
}
