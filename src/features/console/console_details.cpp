#include "../../engine/console.h"
#include "callback.h"
#include "component.h"
#include "config.h"
#include "console.h"
#include "find_or_add.h"

// the Client details row under Settings > Console, which shows the client's own status lines too. the lines go to the
// game's console as well, so it works without the client's.
namespace p2sr::console {
	class ConsoleDetails : public SelfAdding< ConsoleDetails, Component > {
	public:
		ConsoleDetails( ) : SelfAdding{ "console_details", stage_t::start } {
		}

		void install( ) override {
			m_setting = find_or_add( config( ), details_setting_info( ) );

			if( m_setting == invalid_setting ||
			    !config( ).add_listener( member_callback< &ConsoleDetails::on_change >, this ) ) {
				fail( "its row couldn't be added: the client's detail lines stay out of the console" );
				return;
			}

			on_change( m_setting );
		}

		void remove( ) override {
			config( ).remove_listener( member_callback< &ConsoleDetails::on_change >, this );
		}

	private:
		void on_change( setting_id_t setting ) {
			if( setting == m_setting )
				set_console_details( config( ).toggle( setting ) );
		}

		setting_id_t m_setting{ invalid_setting };
	};
}
