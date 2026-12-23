#pragma once

#include "config.h"
#include "latency_vendor.h"

// the Video page's rows for the GPU vendors' latency features.
namespace p2sr {
	// NVIDIA Reflex and AMD Anti-Lag 2 as their own rows on the Video page, next to the frame cap and vertical sync,
	// named as games name them. a change applies on the next frames, with no restart. portable and UI-free; the client
	// and ui_sandbox use it alike.
	class LatencyRows {
	public:
		static constexpr const char* reflex_setting{ "video_reflex" };
		static constexpr const char* anti_lag_setting{ "video_anti_lag" };

		// the section both name; settings_layout.h says where they show.
		static constexpr const char* section{ "Display" };

		// adds both rows, each offering every choice until offer( ); false when either couldn't be added. both default
		// to Off: Client pacing measured better (docs/performance.md).
		bool add( Config& config );

		// once the GPU's vendor path is known (platform/latency_vendor.h): only that vendor's row stays, and neither on
		// a GPU without one. a choice with nothing offered isn't listed.
		void offer( latency_path_t have ) noexcept;

		// the vendor path the rows ask for: client while both are Off. a row that isn't offered reads as Off.
		latency_path_t chosen( const Config& config ) const noexcept;

		// Reflex's On + Boost: the GPU's clocks stay up as well.
		bool boost( const Config& config ) const noexcept;

		// whether a changed setting is one of the rows.
		bool owns( setting_id_t setting ) const noexcept {
			return setting != invalid_setting && ( setting == m_reflex || setting == m_anti_lag );
		}

	private:
		setting_id_t     m_reflex{ invalid_setting };
		setting_id_t     m_anti_lag{ invalid_setting };
		setting_choice_t m_reflex_choices[ 3 ]{ { "off", "Off" }, { "on", "On" }, { "boost", "On + Boost" } };
		setting_choice_t m_anti_lag_choices[ 2 ]{ { "off", "Off" }, { "on", "On" } };
	};
}
