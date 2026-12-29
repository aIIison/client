#include "client.h"
#include "clock.h"
#include "component.h"
#include "triggers.h"
#include "version.h"

#include <string>

// the trigger sets the client ships, copied into user data by a worker at each start, then once a day a newer set from
// the community, unless the setting is off. it never touches the player's own.
namespace p2sr::triggers {
	class ShippedTriggers : public SelfAdding< ShippedTriggers, Component > {
	public:
		ShippedTriggers( ) : SelfAdding{ "triggers_base", stage_t::fullgame } {
		}

		void install( ) override {
			const upstream::options_t online{ nullptr, nullptr, user_agent( ), unix_time( ), nullptr };

			const std::string shipped = Client::core_folder( ) + "/triggers/base";
			const bool        update  = base_updates_enabled( config( ) );

			m_installer.start( shipped.c_str( ), client( ).user_data( ).c_str( ), update ? &online : nullptr );
		}

		void remove( ) override {
			m_installer.stop( );
		}

		std::string status( ) const override {
			return m_installer.status( { "triggers", "sets", "your own sets in triggers/user" }, works( ) );
		}

	private:
		BaseInstaller m_installer;
	};
}
