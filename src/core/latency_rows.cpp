#include "latency_rows.h"

#include <cstring>
#include <iterator>

namespace p2sr {
	namespace {
		bool is( const Config& config, setting_id_t setting, const char* id ) noexcept {
			return setting != invalid_setting && std::strcmp( config.text( setting ), id ) == 0;
		}

		setting_id_t find_or_add( Config& config, const setting_info_t& info ) {
			const setting_id_t found = config.find( info.m_name );
			return found != invalid_setting ? found : config.add( info );
		}
	}

	bool LatencyRows::add( Config& config ) {
		// what it does, that it replaces Low latency's pacing rather than
		// adding to it, and when it applies, within the Video page's
		// description (under 160 bytes).
		m_reflex   = find_or_add( config, { reflex_setting,
		                                    "client",
		                                    section,
		                                    "NVIDIA Reflex",
		                                    "Starts frames just in time so input shows sooner; Boost also keeps clocks up. Replaces Low latency's pacing (stacked, both add delay). Applies at next start.",
		                                    setting_type_t::choice,
		                                    0.0,
		                                    0.0,
		                                    0.0,
		                                    "off",
		                                    m_reflex_choices,
		                                    std::size( m_reflex_choices ) } );
		m_anti_lag = find_or_add( config, { anti_lag_setting,
		                                    "client",
		                                    section,
		                                    "AMD Anti-Lag 2",
		                                    "Starts frames just in time so input shows sooner. Replaces Low latency's pacing (stacked, both only add delay). Applies at the next start.",
		                                    setting_type_t::choice,
		                                    0.0,
		                                    0.0,
		                                    0.0,
		                                    "off",
		                                    m_anti_lag_choices,
		                                    std::size( m_anti_lag_choices ) } );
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
		// a row that isn't offered reads as its default, Off (Config::text).
		if( m_reflex != invalid_setting && !is( config, m_reflex, "off" ) )
			return latency_path_t::reflex;
		if( is( config, m_anti_lag, "on" ) )
			return latency_path_t::anti_lag;

		return latency_path_t::client;
	}

	bool LatencyRows::boost( const Config& config ) const noexcept {
		return chosen( config ) == latency_path_t::reflex && is( config, m_reflex, "boost" );
	}
}
