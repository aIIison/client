#include "settings_layout.h"

#include "session_rows.h"

#include <algorithm>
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
		    { "Viewsnaps", 5 },
		    { "Practice tools", 1 },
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
		    { "Import", general_page },
		    { "Updates", general_page },
		    // sections that join the game's own of the same name on its pages:
		    // the portal gun's look sits with the field of view it's drawn at,
		    // fullbright with the picture quality, NVIDIA Reflex and AMD Anti-Lag 2
		    // with the frame cap and vertical sync, slow walk with the
		    // movement keys, the dialogue mute with the volumes.
		    { "Display", video_page },
		    { "Quality", video_page },
		    { "Portal gun", video_page },
		    { "Volume", audio_page },
		    { "Movement", controls_page },
		};

		// the Crosshair section: what the crosshair is, its size, its
		// colour, and the portal indicator; the live preview stays on the
		// section's heading.
		constexpr const char* shape_rows[]{ "feature_custom_crosshair", "crosshair_style" };
		constexpr const char* size_rows[]{
		    "crosshair_resolution_scale", "feature_crosshair_pixels", "crosshair_size",   "crosshair_gap",
		    "crosshair_line_thickness",   "crosshair_outline",        "crosshair_scaling" };
		constexpr const char* colour_rows[]{ "crosshair_colour" };
		constexpr const char* indicator_rows[]{ "feature_custom_quickhud", "quickhud_style", "quickhud_blue",
		                                        "quickhud_orange" };

		constexpr row_group_t groups[]{
		    { "Crosshair", "Shape", shape_rows, std::size( shape_rows ) },
		    { "Crosshair", "Size", size_rows, std::size( size_rows ) },
		    { "Crosshair", "Colour", colour_rows, std::size( colour_rows ) },
		    { "Crosshair", "Portal indicator", indicator_rows, std::size( indicator_rows ) },
		};

		// a feature's section, or one setting, shown under another name.
		struct moved_t {
			const char* m_from;
			const char* m_to;
		};

		// the Triggers page has the trigger sets, so the section of switches
		// for them isn't a second "Triggers".
		constexpr moved_t moved_sections[]{
		    { "Practice", "Practice tools" },
		    { "Triggers", "Trigger tools" },
		};

		// rows that split a feature's long section into ones a player scans:
		// the split triggers' switches with the splits. The Session settings
		// panel's rows have their sections in session_rows.h.
		constexpr moved_t moved_settings[]{
		    { "feature_triggers", "Custom splits" },
		    { "triggers_base_updates", "Custom splits" },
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
		if( panel_only( info.m_name ) )
			return find_session_row( info.m_name )->m_section;
		if( const char* to = moved( moved_settings, std::size( moved_settings ), info.m_name ) )
			return to;

		const char* section = info.m_section && info.m_section[ 0 ] ? info.m_section : "General";
		const char* to      = moved( moved_sections, std::size( moved_sections ), section );
		return to ? to : section;
	}

	std::size_t section_rank( const char* section ) noexcept {
		std::size_t rank = 0;
		while( rank < std::size( layout_sections ) &&
		       ( !section || std::strcmp( section, layout_sections[ rank ].m_section ) != 0 ) )
			++rank;
		return rank;
	}

	std::size_t section_page( const char* section ) noexcept {
		const std::size_t rank = section_rank( section );
		return rank < std::size( layout_sections ) ? layout_sections[ rank ].m_page : general_page;
	}

	std::size_t shown_page( const setting_info_t& info ) noexcept {
		return panel_only( info.m_name ) ? session_page : section_page( shown_section( info ) );
	}

	bool file_place( void*, const setting_info_t& info, setting_file_place_t& place ) noexcept {
		if( !info.m_owner || std::strcmp( info.m_owner, "client" ) != 0 )
			return false;

		const std::size_t page    = shown_page( info );
		const char*       section = shown_section( info );
		const std::size_t rank    = std::min< std::size_t >( section_rank( section ), 0xFFFF );
		place                     = { layout_pages[ page ].m_id, section,
		                              static_cast< std::uint32_t >( nav_rank( layout_pages[ page ].m_id ) << 16 | rank ) };
		return true;
	}

	std::size_t row_groups( const char* section, const row_group_t*& out ) noexcept {
		std::size_t count = 0;
		out               = nullptr;
		for( const row_group_t& group : groups ) {
			if( section && std::strcmp( group.m_section, section ) == 0 ) {
				out = out ? out : &group;
				++count;
			}
		}
		return count;
	}

	bool grouped( const char* section, const char* name ) noexcept {
		const row_group_t* list{ };
		const std::size_t  count = row_groups( section, list );
		for( std::size_t group = 0; group < count; ++group ) {
			for( std::size_t row = 0; row < list[ group ].m_count; ++row ) {
				if( name && std::strcmp( list[ group ].m_rows[ row ], name ) == 0 )
					return true;
			}
		}
		return false;
	}
}
