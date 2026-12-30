#include "latency_rows.h"

#include "find_or_add.h"

#include <cstddef>
#include <cstring>
#include <iterator>

namespace p2sr {
	namespace {
		// one of the two rows, Off by default. the description fits the Video page's (under 160 bytes): what the row
		// does, and that it replaces Low latency's pacing rather than adding to it.
		setting_info_t latency_row( const char* name, const char* label, const char* description ) {
			setting_info_t row{ };

			row.m_name         = name;
			row.m_owner        = "client";
			row.m_section      = LatencyRows::section;
			row.m_label        = label;
			row.m_description  = description;
			row.m_type         = setting_type_t::choice;
			row.m_default_text = "off";

			return row;
		}

		// a row that isn't offered reads as its default, Off (Config::text).
		bool chose( const Config& config, setting_id_t setting, const char* id ) noexcept {
			return setting != invalid_setting && std::strcmp( config.text( setting ), id ) == 0;
		}
	}

	LatencyRows::LatencyRows( ) : SelfAdding{ "latency_rows", stage_t::start } {
	}

	bool LatencyRows::add( Config& config ) {
		// NVIDIA's.
		setting_info_t reflex = latency_row( reflex_setting, "NVIDIA Reflex",
		                                     "In place of Low latency. Less delay only with an FPS cap below what your GPU can draw." );

		reflex.m_choices      = m_reflex_choices;
		reflex.m_choice_count = std::size( m_reflex_choices );

		// AMD's.
		setting_info_t anti_lag = latency_row( anti_lag_setting, "AMD Anti-Lag 2",
		                                       "Shortens the time from your input to the screen, in place of Low latency." );

		anti_lag.m_choices      = m_anti_lag_choices;
		anti_lag.m_choice_count = std::size( m_anti_lag_choices );

		m_reflex   = find_or_add( config, reflex );
		m_anti_lag = find_or_add( config, anti_lag );

		return m_reflex != invalid_setting && m_anti_lag != invalid_setting;
	}

	void LatencyRows::offer( latency_path_t have ) noexcept {
		// a null first id ends the list at once: the row isn't listed.
		if( have != latency_path_t::reflex )
			m_reflex_choices[ 0 ] = setting_choice_t{ };

		if( have != latency_path_t::anti_lag )
			m_anti_lag_choices[ 0 ] = setting_choice_t{ };
	}

	latency_path_t LatencyRows::chosen( const Config& config ) const noexcept {
		if( m_reflex != invalid_setting && !chose( config, m_reflex, "off" ) )
			return latency_path_t::reflex;

		if( chose( config, m_anti_lag, "on" ) )
			return latency_path_t::anti_lag;

		return latency_path_t::client;
	}

	bool LatencyRows::boost( const Config& config ) const noexcept {
		return chosen( config ) == latency_path_t::reflex && chose( config, m_reflex, "boost" );
	}
}
