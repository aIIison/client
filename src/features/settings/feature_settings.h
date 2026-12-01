#pragma once

#include "config.h"
#include "feature_table.h"

#include <array>
#include <cstddef>
#include <string>
#include <vector>

// the feature table's rows a player switches, as settings rows (#263): the
// settings screen shows them like any other setting, the config saves them,
// and a row that can't be used says why instead of hiding. The console's
// p2sr_feature is for development only.
namespace p2sr::settings {
	class FeatureSettings {
	public:
		// what the client gives: where a row's value goes, and its state.
		struct sources_t {
			void* m_context;

			// a row's value as the player set it; applied whether or not the
			// row is available, so it takes effect once it is.
			void ( *m_apply )( void* context, feature_t which, int value );
			bool ( *m_available )( void* context, feature_t which );

			// why a row is unavailable (its p2sr_status problem); null when
			// nothing says.
			const char* ( *m_reason )( void* context, feature_t which );
			run_mode_t ( *m_mode )( void* context );

			// every performance row off, or back on, at once
			// (p2sr_performance); each row then comes back through set( ).
			// null: no switch for all of them.
			void ( *m_set_performance )( void* context, bool on );
		};

		// the switch for every performance row at once: on while any of
		// them is on.
		static constexpr const char* performance_setting = "performance_fixes";

		FeatureSettings( ) = default;
		~FeatureSettings( );
		FeatureSettings( const FeatureSettings& )            = delete;
		FeatureSettings& operator=( const FeatureSettings& ) = delete;

		// add a setting per row a player switches, give the client each
		// saved value, and follow the player's edits. false when the config
		// refused a setting or its listener.
		bool install( Config& config, const sources_t& sources );
		void remove( );

		// a row changed elsewhere (p2sr_feature, p2sr_performance): the
		// setting follows and is saved, without applying it again, and so
		// does the switch for all performance rows. false for a row without
		// a setting.
		bool set( feature_t which, int value );

		// the settings model's row state (SettingsModel::set_row_state): the
		// note under a row and whether it is locked. context is this.
		static bool row_state( void* context, setting_id_t setting, char* note, std::size_t size );

		// whether a player gets a setting for this row: every row but the
		// ones that switch off the client's own way into its menus.
		static bool listed( feature_t which ) noexcept;

	private:
		static void on_change( void* context, setting_id_t setting );
		feature_t   feature_of( setting_id_t setting ) const noexcept;
		int         value( std::size_t index ) const noexcept;
		bool        follow_performance( );  // the switch for all of them follows the rows; true when it changed

		Config*                                   m_config{ };
		sources_t                                 m_sources{ };
		std::array< setting_id_t, feature_count > m_ids{ };
		setting_id_t                              m_performance{ invalid_setting };
		bool                                      m_installed{ };
		bool                                      m_writing{ };  // set( ) is writing; the listener stays out
	};

	// a feature's problem among the client's errors, without the feature's
	// name in front ("hold_fov: the reset wasn't found" gives "the reset
	// wasn't found"); a group's problem ("performance fixes: ...") for a row
	// of that group. null when none mentions it.
	const char* feature_reason( feature_t which, const std::vector< std::string >& errors ) noexcept;
}
