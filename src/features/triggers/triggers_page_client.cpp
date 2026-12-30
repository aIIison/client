#include "client.h"
#include "client_callbacks.h"
#include "settings/open_settings.h"
#include "split_triggers.h"
#include "trigger_tools.h"
#include "triggers_page.h"

// what the Split triggers page asks of the client.
namespace p2sr::triggers {
	void TriggersPage::install( ) {
		page_sources_t sources{ };
		sources.m_context = &client( );

		// where it shows, and the sets it lists.
		sources.m_ui        = &ui( );
		sources.m_events    = &events( );
		sources.m_settings  = &get< settings::OpenSettings >( ).screen( );
		sources.m_state     = &client( ).game_state( );
		sources.m_user_data = client( ).user_data( ).c_str( );

		// its buttons.
		sources.m_edit   = component_callback< &TriggerTools::open_in_level >;
		sources.m_reload = component_callback< &SplitTriggers::reload >;

		if( !install( sources ) )
			fail( "the UI refused its document or data" );
	}
}
