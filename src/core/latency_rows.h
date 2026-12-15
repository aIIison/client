#pragma once

#include "config.h"
#include "latency_vendor.h"

namespace p2sr {
	// NVIDIA Reflex and AMD Anti-Lag 2 as their own rows on the Video page
	// (#1180), next to the frame cap and vertical sync, shown as games show
	// them: Reflex Off / On / On + Boost, Anti-Lag 2 Off / On. Each row shows
	// only where the game's GPU has its path (platform/latency_vendor.h): a
	// choice with nothing offered isn't listed. Both default to Off: Client
	// pacing measured better (docs/performance.md, #1179). The client's
	// Vulkan layer loads at the start, so a change applies from the next one.
	// Portable and UI-free; the client and ui_sandbox use it alike.
	class LatencyRows {
	public:
		static constexpr const char* reflex_setting{ "video_reflex" };
		static constexpr const char* anti_lag_setting{ "video_anti_lag" };
		// the game's own Video section the rows join.
		static constexpr const char* section{ "Display" };

		// adds both rows, each offering every choice until offer( ); false
		// when either couldn't be added.
		bool add( Config& config );

		// once the GPU's vendor path is known: only that vendor's row stays,
		// and neither on a GPU without one.
		void offer( latency_path_t have ) noexcept;

		// the vendor path the rows ask for: client while both are Off. a row
		// that isn't offered reads as Off.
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
