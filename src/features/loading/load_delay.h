#pragma once

#include "events.h"
#include "feature.h"

namespace p2sr {
	// a wait at the end of every coop load, SAR's sar_load_delay.
	class LoadDelay : public Feature< LoadDelay > {
	public:
		LoadDelay( );

		void install( ) override;
		void first_frame( ) override;
		void report( Report& report ) const override;

	private:
		void on_map_loaded( const map_loaded_event_t& event );

		// a load without the wait counts too: report( ) says which one the level had.
		bool hears( ) const noexcept override {
			return true;
		}

		int m_waited{ };  // milliseconds, at the end of the last load
	};
}
