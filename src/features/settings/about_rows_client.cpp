#include "about_rows.h"

#include "client.h"
#include "open_settings.h"
#include "version.h"

namespace p2sr::settings {
	void AboutRows::install( ) {
		if( !get< OpenSettings >( ).works( ) )
			return;

		SettingsScreen&   screen = get< OpenSettings >( ).screen( );
		const std::string folder = client( ).user_data( );

		if( !install( config( ), screen, p2sr::version( ), folder.c_str( ) ) )
			fail( "their rows couldn't be added" );
	}
}
