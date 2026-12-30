#pragma once

#include "feature_settings.h"

#include <cstddef>
#include <cstring>
#include <iterator>
#include <vector>

// the switches in the settings that stand for several features' rows.
namespace p2sr::settings {
	// fixes that do one job share a row, which leads their section and is on while any of them is. the members name it themselves (FeatureBase::performance); they keep their own settings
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
}
