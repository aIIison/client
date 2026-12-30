#include "component.h"
#include "config.h"
#include "events.h"

// writes the client's settings files while it runs (docs/settings-format-plan.md): once a second when something changed,
// and at a map load. the client itself writes them as it stops.
namespace p2sr::settings {
	class SettingsSaver : public SelfAdding< SettingsSaver, Component > {
	public:
		SettingsSaver( ) : SelfAdding{ "settings_saver", stage_t::start } {
		}

		void install( ) override {
			m_waited = 0.0f;
			listen< &SettingsSaver::on_frame >( );
			listen< &SettingsSaver::on_map_loaded >( );
		}

	private:
		static constexpr float interval{ 1.0f };  // seconds

		void on_frame( const frame_event_t& event ) {
			m_waited += event.m_frame_time;

			if( m_waited < interval )
				return;

			m_waited = 0.0f;
			config( ).save( );
		}

		// a load is a good moment to write.
		void on_map_loaded( const map_loaded_event_t& ) {
			config( ).save( );
		}

		float m_waited{ };
	};
}
