#include "settings_layout.h"

#include "session_rows.h"

#include <cstring>
#include <iterator>

namespace p2sr::settings {
	namespace {
		// each shown section's page, in the order the pages list them.
		struct layout_section_t {
			const char* m_section;
			std::size_t m_page;
		};

		constexpr layout_section_t layout_sections[]{
		    { "Timer", 0 },
		    { "Custom splits", 0 },
		    { "Challenge mode", 0 },
		    { "Fullgame", 0 },
		    { "Coop", 0 },
		    // Instant savestates, a choice for the next start (#1019).
		    { "Savestates", 1 },
		    { "Practice tools", 1 },
		    { "Segment loops", 1 },
		    { "Recorded partner", 1 },
		    { "HUD", 2 },
		    { "Crosshair", 2 },
		    { "Demos", 3 },
		    { "Leaderboards", 3 },
		    { "Frame rate & latency", 4 },
		    { "Rendering", 4 },
		    { "Input", 4 },
		    { "Loading", 4 },
		    { "Fixes", 4 },
		    { "Interface", general_page },
		    { "Menu", general_page },
		    { "Console", general_page },
		    { "Chat", general_page },
		    { "Updates", general_page },
		    // sections that join the game's own of the same name on its pages:
		    // the portal gun's look sits with the field of view it's drawn at,
		    // fullbright with the picture quality, NVIDIA Reflex and AMD Anti-Lag 2
		    // with the frame cap and vertical sync (#1180), slow walk and funnel with
		    // the movement keys (#1059), the dialogue mute with the volumes (#1060).
		    { "Display", video_page },
		    { "Quality", video_page },
		    { "Portal gun", video_page },
		    { "Volume", audio_page },
		    { "Movement", controls_page },
		    // the Session settings panel's sections (#1079), in its order. Run
		    // has the shortcuts to rows that stay in Settings (session_rows.h).
		    { run_section, session_page },
		    { "Gameplay", session_page },
		    { "Savestates & bookmarks", session_page },
		    { "EHM", session_page },
		    { "Trigger tools", session_page },
		};

		// a feature's section, or one setting, shown under another name.
		struct moved_t {
			const char* m_from;
			const char* m_to;
		};

		// the Triggers page has the trigger sets, so the section of switches
		// for them isn't a second "Triggers" (#872).
		constexpr moved_t moved_sections[]{
		    { "Practice", "Practice tools" },
		    { "Triggers", "Trigger tools" },
		};

		// rows that split a feature's long section into ones a player scans:
		// the splits with the timer, and the practice tools by what they do
		// (Prevent EHM is an EHM row, not a fix).
		constexpr moved_t moved_settings[]{
		    // rows that leave Settings for the Session settings panel (#1079).
		    { "feature_funnel_into_portals", "Gameplay" },
		    { "tool_noclip", "Gameplay" },
		    { "tool_timescale", "Gameplay" },
		    { "practice_timescale", "Gameplay" },
		    { "tool_segment_loop", "Gameplay" },
		    { "tool_recorded_partner", "Gameplay" },
		    { "savestate_slot", "Savestates & bookmarks" },
		    { "bookmark_slot", "Savestates & bookmarks" },
		    { "feature_triggers", "Custom splits" },
		    { "triggers_base_updates", "Custom splits" },
		    { "split_loop_start", "Segment loops" },
		    { "split_loop_end", "Segment loops" },
		    { "feature_prevent_ehm", "EHM" },
		    { "ehm_slot", "EHM" },
		    { "ehm_serial", "EHM" },
		    { "recorded_partner_robot", "Recorded partner" },
		    { "recorded_partner_pings", "Recorded partner" },
		    { "recorded_partner_wait", "Recorded partner" },
		    { "recorded_partner_skip", "Recorded partner" },
		};

		const char* moved( const moved_t* table, std::size_t count, const char* from ) noexcept {
			for( std::size_t index = 0; from && index < count; ++index ) {
				if( std::strcmp( table[ index ].m_from, from ) == 0 )
					return table[ index ].m_to;
			}

			return nullptr;
		}
	}

	std::size_t nav_rank( const char* id ) noexcept {
		for( std::size_t rank = 0; id && rank < nav_count; ++rank ) {
			if( std::strcmp( id, nav_order[ rank ] ) == 0 )
				return rank;
		}

		return nav_count - 1;
	}

	std::size_t layout_page( const char* id ) noexcept {
		std::size_t page = 0;
		while( id && page < layout_page_count && std::strcmp( id, layout_pages[ page ].m_id ) != 0 )
			++page;
		return id ? page : layout_page_count;
	}

	const char* shown_section( const setting_info_t& info ) noexcept {
		if( const char* to = moved( moved_settings, std::size( moved_settings ), info.m_name ) )
			return to;

		const char* section = info.m_section && info.m_section[ 0 ] ? info.m_section : "General";
		const char* to      = moved( moved_sections, std::size( moved_sections ), section );
		return to ? to : section;
	}

	std::size_t section_rank( const char* section ) noexcept {
		std::size_t rank = 0;
		while( rank < std::size( layout_sections ) && ( !section || std::strcmp( section, layout_sections[ rank ].m_section ) != 0 ) )
			++rank;
		return rank;
	}

	std::size_t section_page( const char* section ) noexcept {
		const std::size_t rank = section_rank( section );
		return rank < std::size( layout_sections ) ? layout_sections[ rank ].m_page : general_page;
	}
}
