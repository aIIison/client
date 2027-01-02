#pragma once

#include "config.h"
#include "demos/demo_stamps.h"
#include "fake_game/test_client.h"
#include "feature_table.h"
#include "settings/feature_settings.h"
#include "settings/row_conditions.h"
#include "settings/row_places.h"
#include "settings/settings_model.h"

#include <algorithm>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace p2sr::tests {
	using namespace settings;

	// where the player is, in a level.
	inline condition_t in_level( bool coop, bool blue, bool orange, bool challenge_mode, bool practice ) {
		return possible_conditions( { true, coop, blue, orange, challenge_mode, practice } );
	}

	// one exception: a place and the row's value there.
	inline std::vector< exception_t > one_place( condition_t where, double value,
	                                             std::vector< std::string > maps = { } ) {
		return { exception_t{ { where, std::move( maps ) }, value } };
	}

	// a client with the feature rows, where every feature can be switched.
	class RowsClient : public TestClient {
	public:
		FeatureSettings& m_rows{ get< FeatureSettings >( ) };

		// in a full game run's map, where Run mode locks the funnel's row.
		bool start_rows( ) {
			game( ).enter( "sp_a1_intro3" );
			client( ).available( ).fill( true );

			return start< FeatureSettings >( );
		}

		int value( feature_t which ) {
			return client( ).feature( which );
		}

		void play_in( run_mode_t mode ) {
			client( ).apply_mode( mode );
		}

		// whether the client gets no row's value while step( ) runs.
		template < typename step_t >
		bool applies_nothing( step_t step ) {
			feature_values_t&      values = client( ).features( );
			const feature_values_t before = values;

			values.fill( -1 );
			step( );
			const bool nothing = std::count( values.begin( ), values.end( ), -1 ) == std::ptrdiff_t{ max_features };

			values = before;
			return nothing;
		}

		// "<value> <active|off> <run status>", as the stamp writes the row.
		std::string stamp( feature_t which ) {
			const demos::stamp_feature_t row{ value( which ), true, client( ).feature_active( which ) };
			char                         text[ 64 ];
			demos::feature_text( text, sizeof( text ), which, row );

			return text;
		}
	};

	// the row a setting shows in, in the list as it is now.
	inline const row_t* row_for( const SettingsModel& model, setting_id_t setting ) {
		for( std::size_t index = 0; index < *model.row_count( ); ++index ) {
			const row_t& row = model.rows( )[ index ];
			if( row.m_kind == static_cast< std::int32_t >( row_kind_t::setting ) &&
			    static_cast< setting_id_t >( row.m_id ) == setting )
				return &row;
		}

		return nullptr;
	}
}
