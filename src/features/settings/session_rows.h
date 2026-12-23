#pragma once

#include "config.h"
#include "settings_layout.h"

#include <cstddef>
#include <cstdint>
#include <vector>

// the Session settings panel's rows, in sections that show only where they apply. a row that isn't kept is a
// stand-in value (Config::set_override) until the game restarts; a kept one is saved like any other. a row the layout
// names (settings_layout.h) is on its page of Settings too.
namespace p2sr::settings {
	// where a section or a row shows, as bits that must all hold; none
	// means everywhere.
	namespace session_when {
		inline constexpr std::uint32_t always{ 0 };

		inline constexpr std::uint32_t practice{ 1u << 0 };  // Practice mode
		inline constexpr std::uint32_t coop{ 1u << 1 };      // a coop map or session
		inline constexpr std::uint32_t coop_chamber{ 1u
		                                             << 2 };  // a coop challenge mode chamber, for the recorded partner
		inline constexpr std::uint32_t hosting{ 1u << 3 };    // hosting an online coop session
	}

	// where the player is, as the panel sees it.
	struct session_where_t {
		bool m_practice;
		bool m_coop;
		bool m_coop_chamber;
		bool m_hosting;

		char m_map[ 64 ]{ };  // the map loaded; empty at the menu
	};

	// whether every bit of when holds here.
	constexpr bool session_shows( std::uint32_t when, const session_where_t& where ) noexcept {
		// each bit that is set needs its place.
		const bool practice     = !( when & session_when::practice ) || where.m_practice;
		const bool coop         = !( when & session_when::coop ) || where.m_coop;
		const bool coop_chamber = !( when & session_when::coop_chamber ) || where.m_coop_chamber;
		const bool hosting      = !( when & session_when::hosting ) || where.m_hosting;

		return practice && coop && coop_chamber && hosting;
	}

	// one section of the panel, and where it shows. section_label names it.
	struct session_section_t {
		const char*   m_name;
		std::uint32_t m_when;
		const char*   m_advanced{ };  // all of it is under an Advanced row that says this; null for none
	};

	// the sections something else puts a button on, or looks for.
	inline constexpr const char* loops_section{ "Loops" };
	inline constexpr const char* run_section{ "Run" };
	inline constexpr const char* coop_section{ "Coop" };

	// the panel's sections, in its order: Practice mode's first, as on the Practice page, then every mode's.
	inline constexpr session_section_t session_sections[]{
	    { savestates_section, session_when::practice },
	    { tools_section, session_when::practice },
	    { takeover_section, session_when::practice },
	    { loops_section, session_when::practice },
	    { "Recorded partner", session_when::practice | session_when::coop_chamber },
	    { run_section, session_when::always },
	    { "Viewsnaps", session_when::always },
	    { "View", session_when::always },
	    { coop_section, session_when::coop },
	    { "EHM", session_when::practice, "Prevent EHM, entity slot, serial" },
	};

	// one row of the panel, by its setting's name.
	struct session_row_t {
		const char*   m_name;
		const char*   m_section;
		bool          m_kept;        // saved, not reset at the game's start
		std::uint32_t m_when{ };     // where the row shows, past its section's (session_when)
		const char*   m_follows{ };  // a toggle the row shows under only while it is on; null for none
		bool          m_off{ };      // the row shows while that toggle is off instead
	};

	// the table's stand-in for the per-map route rows of the viewsnaps.
	inline constexpr const char* route_rows_name{ "viewsnap_route_" };

	// the row whose buttons open the trigger and the viewsnap editor.
	inline constexpr const char* editors_row{ "tool_editors" };

	// every row of the panel, section by section. a row that isn't kept is a
	// stand-in, which can't hold a choice or text; a kept row is the
	// config's own, so it can.
	inline constexpr session_row_t session_rows[]{
	    // the tools that act when used: rows that do what their bind
	    // does, never saved (practice/practice.h, recorded_partner.h).
	    { "savestate_slot", savestates_section, false },
	    { "bookmark_slot", savestates_section, false },
	    { instant_savestates_row, savestates_section, true },
	    { "feature_instant_restart", savestates_section, true },
	    { "instant_restart_lead", savestates_section, true, session_when::always, "feature_instant_restart" },
	    { "guest_bookmarks", savestates_section, true, session_when::hosting },
	    { "guest_savestates", savestates_section, true, session_when::hosting },

	    { "tool_noclip", tools_section, false },
	    { "tool_timescale", tools_section, false },
	    { "practice_timescale", tools_section, true },
	    { "feature_route_line", tools_section, true },
	    { "feature_trigger_view", tools_section, false },
	    { "trigger_view_every_trigger", tools_section, false },
	    { editors_row, tools_section, true },

	    { "takeover_point", takeover_section, true },
	    { "takeover_lead_in", takeover_section, true },

	    { "tool_segment_loop", loops_section, false },
	    { "split_loop_start", loops_section, true },
	    { "split_loop_end", loops_section, true },
	    { "tool_loop_bookmarks", loops_section, false },

	    { "tool_recorded_partner", "Recorded partner", false },
	    { "recorded_partner_robot", "Recorded partner", true },
	    { "recorded_partner_timing", "Recorded partner", true },

	    { "timer_compare", run_section, true },  // timer::compare_setting
	    { "feature_pb_ghost", run_section, true },
	    { "feature_auto_restart", run_section, true },
	    { "auto_restart_margin", run_section, true, session_when::always,
	      "feature_auto_restart" },  // restart::margin_setting
	    { "feature_auto_demos", run_section, true },

	    // the fixed divider shows only while Automatic divider is off.
	    { "feature_viewsnaps", "Viewsnaps", true },
	    { "viewsnap_auto_arm", "Viewsnaps", true },
	    { "viewsnap_hint", "Viewsnaps", true },
	    { "viewsnap_auto_divider", "Viewsnaps", true },
	    { "viewsnap_divider", "Viewsnaps", true, session_when::always, "viewsnap_auto_divider", true },

	    // the route choice of each map that has several: a row "viewsnap_route_<map>"
	    // (viewsnaps::route_row_prefix) each, only the map loaded in the panel.
	    { route_rows_name, "Viewsnaps", true },

	    // a challenge mode run may switch these too.
	    { "fullbright", "View", true },
	    { "fullbright_brightness", "View", true, session_when::always, "fullbright" },
	    { "feature_funnel_into_portals", "View", false },

	    { "coop_remote_view", coop_section, true },  // coop::RemoteView::setting

	    // a coop session's own value, never saved; it waits only in coop.
	    { "feature_load_delay", coop_section, false },

	    { "feature_prevent_ehm", "EHM", false },
	    { "ehm_slot", "EHM", false },
	    { "ehm_serial", "EHM", false },
	};

	// the panel's row for a setting's name; null for one that isn't on it.
	const session_row_t* find_session_row( const char* name ) noexcept;

	// whether a setting is one of the per-map route rows (a name that starts with route_rows_name).
	bool route_row( const char* name ) noexcept;

	// a row the lists leave out: the retired settings that kept srconfigs' route
	// choices, which Viewsnaps reads once into its picks (viewsnaps.h).
	bool hidden_row( const char* name ) noexcept;

	// a row only the panel shows: on it, and on no page of Settings (settings_layout.h).
	bool panel_only( const char* name ) noexcept;

	// the panel's section by its name; null for none.
	const session_section_t* find_session_section( const char* name ) noexcept;

	// the values the panel's rows have this session. The settings model and
	// the feature settings write and read through it.
	class SessionRows {
	public:
		explicit SessionRows( Config& config ) noexcept : m_config( config ) {
		}

		// a setting that is a row of the panel and isn't saved: its edits are
		// kept in this object. A kept row, or any other setting, is the
		// config's own.
		bool session( setting_id_t setting ) const noexcept;

		// a setting on the panel that is saved (a kept row).
		bool kept( setting_id_t setting ) const noexcept;

		// what the row stands at: this session's value, else the saved one.
		double value( setting_id_t setting ) const noexcept;

		// a new value for a session row; false for another setting or a value
		// out of its range. The row's readers follow it at once.
		bool set( setting_id_t setting, double value );

		// back to the default. false when the row was there already.
		bool reset( setting_id_t setting );

		// the stand-in the row has: this session's value, or none (the
		// saved one, the default). true when it had a value.
		bool restore( setting_id_t setting );

		// the rows' saved values go back to their defaults, which a file
		// from before the panel may hold, or one edited by hand. Idempotent:
		// edits never reach the saved value. A change is saved once.
		void start( );

		// whether the client is in a coop session (its coop role, which a level change or restart keeps). joining or
		// leaving one (disconnect, Exit to menu, the partner's return to the lobby) sets the Coop section's session
		// rows back to their defaults.
		void coop( bool in_session );

		// where a row's stand-in is applied from a place that also stands in
		// for rows (holds and conditions, FeatureSettings): it is told which
		// row changed and calls restore itself. null: restore directly.
		using arbiter_fn_t = void ( * )( void* context, setting_id_t setting );
		void set_arbiter( arbiter_fn_t arbiter, void* context ) noexcept {
			m_arbiter         = arbiter;
			m_arbiter_context = context;
		}

	private:
		struct entry_t {
			setting_id_t m_setting;
			double       m_value;
		};

		entry_t*       find( setting_id_t setting ) noexcept;
		const entry_t* find( setting_id_t setting ) const noexcept;
		void           apply( setting_id_t setting );

		Config&                m_config;
		std::vector< entry_t > m_values;
		arbiter_fn_t           m_arbiter{ };
		void*                  m_arbiter_context{ };
		bool                   m_coop{ };
	};
}
