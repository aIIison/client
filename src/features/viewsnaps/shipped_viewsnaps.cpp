#include "client.h"
#include "clock.h"
#include "component.h"
#include "viewsnaps_base.h"
#include "version.h"

#include <string>

// the viewsnap routes the client ships, copied into user data by a worker at each start, then once a day newer ones,
// unless the setting is off. the client reads new ones at its next start.
namespace p2sr::viewsnaps {
	class ShippedViewsnaps : public SelfAdding< ShippedViewsnaps, Component > {
	public:
		ShippedViewsnaps( ) : SelfAdding{ "viewsnaps_base", stage_t::fullgame } {
		}

		void install( ) override {
			const upstream::options_t online{ nullptr, nullptr, user_agent( ), unix_time( ), nullptr };

			const std::string shipped = Client::core_folder( ) + "/viewsnaps/base";
			const bool        update  = base_updates_enabled( config( ) );

			m_installer.start( shipped.c_str( ), client( ).user_data( ).c_str( ), update ? &online : nullptr );
		}

		void remove( ) override {
			m_installer.stop( );
		}

		std::string status( ) const override {
			return m_installer.status( { "viewsnaps", "route files", "your own routes in viewsnaps/user" }, works( ) );
		}

	private:
		BaseInstaller m_installer;
	};
}
