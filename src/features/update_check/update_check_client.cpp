#include "update_check.h"

#include "client.h"
#include "client/settings_part.h"
#include "clock.h"
#include "console.h"
#include "leaderboard.h"
#include "os.h"
#include "settings/about_rows.h"
#include "settings/open_settings.h"
#include "version.h"

#include <string>

namespace p2sr::update_check {
	// it asks at every start on the leaderboard's worker, and answers with a toast and About's line.
	void UpdateCheck::install( ) {
		const bool        has_settings  = get< settings::OpenSettings >( ).works( );
		const std::string client_folder = Client::core_folder( );

		sources_t sources{ };
		sources.m_leaderboard = &get< Leaderboard >( );
		sources.m_events      = &events( );
		sources.m_config      = &config( );
		sources.m_ui          = &ui( );
		sources.m_about       = &get< settings::AboutRows >( );
		sources.m_log         = &console_detail_line;

		// a development build never asks: it offers the newest release on the Updates heading.
		sources.m_settings = has_settings ? &client( ).settings( ).m_settings : nullptr;

		// this client: its version, when it started, and where an update is staged.
		sources.m_version       = version( );
		sources.m_now           = unix_time( );
		sources.m_test_mode     = client( ).test_mode( );
		sources.m_user_data     = client( ).user_data( ).c_str( );
		sources.m_client_folder = client_folder.c_str( );

		// the package of the OS this library was built for.
		const auto        library = os::module_containing( reinterpret_cast< const void* >( &Client::core_folder ) );
		const std::string path    = os::module_path( library );
		sources.m_package         = &package_for( path );

		if( !install( sources ) )
			fail( "the board worker isn't running or its setting couldn't be added" );
	}

	// a release that can't be read is only noted.
	std::string UpdateCheck::status( ) const {
		const bool        waits = enabled( ) && !done( );
		const std::string state = waits ? "checking" : about_line( result( ), enabled( ) );
		const std::string note  = result( ).m_problem.empty( ) ? "" : " (" + result( ).m_problem + ")";

		return "update check: " + state + note;
	}
}
