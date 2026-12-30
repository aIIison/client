#pragma once

#include "component.h"
#include "demos/stamp_format.h"
#include "events.h"
#include "feature_settings.h"

#include <string>
#include <vector>

// where the player is, which the rows' values by place follow.
namespace p2sr::settings {
	// they change at a map load, a level's start and end and a mode change, never per frame. it goes in before every
	// feature, so each already acts on the row's value when its own listener runs.
	class ValuesByPlace : public SelfAdding< ValuesByPlace, Component > {
	public:
		ValuesByPlace( );

		void install( ) override;
		void first_frame( ) override;

		// a value by place as a demo keeps it. trigger is what made it change; place is null for the row's own value.
		static demos::stamp::place_t stamp( const Config& config, const FeatureSettings& rows, setting_id_t setting,
		                                    const exception_t* place, const std::string& trigger );

		// p2sr_test_crosshair_lock: off, the Crosshair section stays free in maps, for the tests that change it there.
		void set_crosshair_lock( bool locks );

	private:
		using changes_t = std::vector< FeatureSettings::place_change_t >;

		void on_map_loaded( const map_loaded_event_t& event );
		void on_level_start( const level_start_event_t& event );
		void on_level_end( const level_end_event_t& );
		void on_mode_changed( const mode_changed_event_t& );
		void on_timer_reset( const timer_reset_event_t& );
		void on_timer_finish( const timer_finish_event_t& );

		// map: "" at the menu. started: its level runs, so who plays which colour is known.
		play_t play_at( const char* map, bool started ) const noexcept;
		void   follow_play( const char* map, bool started, const std::string& trigger );
		void   stamp_changes( const changes_t& changes, const std::string& trigger );

		// the Crosshair section is locked while a map is loaded, and for a whole Run mode attempt, whose rows keep the
		// place they had across its maps. map_change: a map loaded or a level ended.
		bool crosshair_attempt( ) const;
		void follow_crosshair_lock( bool in_map, bool map_change );
		void follow_crosshair_lock( );

		bool m_crosshair_lock{ true };  // off only for game tests
	};
}
