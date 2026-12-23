#pragma once

#include "config.h"
#include "demos/demo_stamps.h"
#include "feature_table.h"
#include "settings/feature_settings.h"
#include "settings/row_conditions.h"
#include "settings/row_places.h"
#include "settings/settings_model.h"

#include <array>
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

	// the client FeatureSettings feeds: each row's value, and its state as
	// the run stamp records it (client_engine.cpp's stamp state).
	struct fake_client_t {
		std::array< int, feature_count > m_values{ };
		run_mode_t                       m_mode{ run_mode_t::run };
		int                              m_applied{ };
		const char*                      m_locked{ "" };  // the tool row that can't be used here

		static void apply( void* context, feature_t which, int value, bool ) {
			auto& client                                           = *static_cast< fake_client_t* >( context );
			client.m_values[ static_cast< std::size_t >( which ) ] = value;
			++client.m_applied;
		}

		static const char* locked( void* context, const char* setting ) {
			const auto& client = *static_cast< fake_client_t* >( context );

			return std::strcmp( setting, client.m_locked ) == 0 ? "Not here" : nullptr;
		}

		// sources that record what the rows apply.
		FeatureSettings::sources_t sources( ) {
			FeatureSettings::sources_t sources{ };
			sources.m_context   = this;
			sources.m_apply     = apply;
			sources.m_available = []( void*, feature_t ) { return true; };
			sources.m_mode      = []( void* context ) { return static_cast< fake_client_t* >( context )->m_mode; };
			sources.m_locked    = locked;

			return sources;
		}

		int value( feature_t which ) const {
			return m_values[ static_cast< std::size_t >( which ) ];
		}

		// "<value> <active|off> <run status>", as the stamp writes the row.
		std::string stamp( feature_t which ) const {
			const demos::stamp_feature_t row{ value( which ), true,
			                                  feature_active( which, value( which ), true, m_mode ) };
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
