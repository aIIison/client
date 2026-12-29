#pragma once

#include "feature_settings.h"

#include <cstddef>
#include <cstring>
#include <iterator>
#include <vector>

// which features have a row in the settings, and what it says.
namespace p2sr::settings {
	// a feature's section and label, and what it says instead of the feature table's help. settings_layout.h says where
	// it shows. what isn't here has no row: the timers, fixes with nothing to lose, and tools that a bind or a button starts.
	struct row_label_t {
		feature_t   m_feature;
		const char* m_section;
		const char* m_label;
		const char* m_description{ };
	};

	// feature_table's. a feature of its own says its row itself (FeatureBase::row).
	inline constexpr row_label_t table_labels[]{
	    { feature_t::auto_restart, "Challenge mode", "Restart when behind your PB",
	      "Restarts the chamber once you fall behind it, whatever you compare against." },
	    { feature_t::coop_link, "Challenge mode", "Share timer and splits",
	      "With a partner who also uses the client." },
	    { feature_t::load_removal, "Fullgame", "Load removal", "Pauses the timer while the game loads." },
	    { feature_t::triggers, "Triggers", "Split triggers", "Splits a chamber where the set for its map says." },
	    { feature_t::trigger_view, "Triggers", "Show triggers", "Draws triggers and split zones in the world." },
	    { feature_t::karaoke_subtitles, "Practice", "Karaoke subtitles",
	      "Each word fills as it's spoken. Shows in place of the game's subtitles." },
	    { feature_t::hud, "HUD", "HUD", "Timer, splits, speed, inputs and status while you play." },
	    { feature_t::custom_crosshair, "Crosshair", "Crosshair",
	      "Your own crosshair in place of the game's four dots." },
	    { feature_t::custom_quickhud, "Crosshair", "Portal indicator",
	      "Which portals are placed, on the left and right of the crosshair." },
	    { feature_t::funnel_into_portals, "Movement", "Funnel into portals",
	      "Eases you into a portal you walk toward. Always on in a full game run." },
	    { feature_t::viewsnaps, "Viewsnaps", "Viewsnaps", "One count up and one right lands the view on the shot." },
	    { feature_t::auto_demos, "Demos", "Record every attempt", "PB demos are kept forever." },
	    { feature_t::leaderboards, "Leaderboards", "Leaderboards",
	      "Shows the challenge mode boards, and downloads runs to watch." },
	    { feature_t::load_delay, "Coop", "Load delay",
	      "Milliseconds to wait at the end of every coop load, 0 for none." },
	};

	// switches that stand for several rows: fixes that do one job share a row, which leads their section and is on while
	// any of them is. the members name it themselves (FeatureBase::performance); they keep their own settings
	// (p2sr_feature, the saved file), but the list doesn't show them.
	struct group_row_t {
		const char* m_setting;
		const char* m_label;
		const char* m_description;
	};

	inline constexpr group_row_t group_rows[]{
	    { "performance_rendering", "Faster rendering", "Skips shadow and light work that wouldn't change the picture." },
	    { "performance_loading", "Faster loads",
	      "Skips the loading screen's fade and other waits, and lifts the FPS cap while a level loads." },
	};
	static_assert( std::size( group_rows ) <= FeatureSettings::max_groups, "raise max_groups" );

	// -- finding them --

	// the place in group_rows of the switch over this row; FeatureSettings::max_groups for none.
	inline std::size_t group_of( feature_t which ) {
		const char* const group = feature_info( which ).m_grouped_in;

		for( std::size_t slot = 0; group && slot < std::size( group_rows ); ++slot ) {
			if( std::strcmp( group_rows[ slot ].m_setting, group ) == 0 )
				return slot;
		}

		return FeatureSettings::max_groups;
	}

	// the rows such a switch stands for.
	inline std::vector< feature_t > members_of( std::size_t slot ) {
		std::vector< feature_t > members;

		for( std::size_t index = 0; index < feature_count( ); ++index ) {
			if( const auto which = static_cast< feature_t >( index ); group_of( which ) == slot )
				members.push_back( which );
		}

		return members;
	}

	// table_labels, and then the features' that bring their own.
	inline std::vector< row_label_t > collect_labels( ) {
		std::vector< row_label_t > labels{ std::begin( table_labels ), std::end( table_labels ) };

		for( std::size_t index = 0; index < feature_count( ); ++index ) {
			if( const feature_info_t& row = feature_rows( )[ index ]; row.m_label )
				labels.push_back(
				    { static_cast< feature_t >( index ), row.m_section, row.m_label, row.m_description } );
		}

		return labels;
	}

	// every row there is.
	inline const std::vector< row_label_t >& row_labels( ) {
		static const std::vector< row_label_t > all = collect_labels( );
		return all;
	}

	inline const row_label_t* row_of( feature_t which ) {
		for( const row_label_t& row : row_labels( ) ) {
			if( row.m_feature == which )
				return &row;
		}

		return nullptr;
	}

	// a row that can have exceptions by place, and be held by a bind when it is on/off: every listed
	// row but the load delay, a coop session's own value that nothing keeps.
	inline bool conditional_row( feature_t which ) noexcept {
		return which != feature_t::load_delay;
	}
}
