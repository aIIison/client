#pragma once

#include "config.h"

#include <cstddef>
#include <cstdint>
#include <vector>

// the Session settings panel's rows, in sections that show only where they apply. a row that isn't kept is a
// stand-in value (Config::set_override) until the game restarts; a kept one is saved like any other, and a shared
// one stays in the Settings list too. any other row leaves the list for the panel.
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

	// one section of the panel: where it shows, and the note under its
	// heading for tools that reset when the game restarts (null for none).
	struct session_section_t {
		const char*   m_name;
		std::uint32_t m_when;
		const char*   m_note;
	};

	// the section at the panel's top: the run options, always there.
	inline constexpr const char* run_section{ "Run" };

	// the section whose heading has the instant savestates restart,
	// the one whose heading has Restart segment, and the one whose heading
	// has Edit triggers.
	inline constexpr const char* savestate_section{ "Savestates & bookmarks" };
	inline constexpr const char* segment_section{ "Segment loops" };
	inline constexpr const char* trigger_section{ "Trigger tools" };

	// the section whose heading has Start.
	inline constexpr const char* takeover_section{ "Takeover" };

	// the section whose heading has Edit viewsnaps.
	inline constexpr const char* practice_tools_section{ "Practice tools" };

	// the panel's sections, in its order: the run options, the practice
	// tools, coop, then the trigger tools and EHM, last.
	inline constexpr session_section_t session_sections[]{
	    { run_section, session_when::always, "Funnel into portals resets when the game restarts." },
	    { practice_tools_section, session_when::practice, "Noclip and Timescale reset when the game restarts." },
	    { savestate_section, session_when::practice, "The slots reset when the game restarts." },
	    { segment_section, session_when::practice, "A loop stops when the game restarts." },
	    { takeover_section, session_when::practice, "Plays the run you compare with, then you play on from there." },
	    { "Recorded partner", session_when::practice | session_when::coop_chamber,
	      "The partner stops when the game restarts." },
	    { "Coop", session_when::coop, "Load delay goes back to 0 when the coop session ends." },
	    { trigger_section, session_when::practice, "These reset when the game restarts." },
	    { "EHM", session_when::practice, "These reset when the game restarts." },
	};

	// one row of the panel, by its setting's name.
	struct session_row_t {
		const char*   m_name;
		const char*   m_section;
		bool          m_kept;        // saved, not reset at the game's start
		bool          m_shared{ };   // kept, and still in the Settings list
		std::uint32_t m_when{ };     // where the row shows, past its section's (session_when)
		const char*   m_follows{ };  // a toggle the row shows under only while it is on; null for none
		bool          m_off{ };      // the row shows while that toggle is off instead
	};

	// the table's stand-in for the per-map route rows of the viewsnaps.
	inline constexpr const char* route_rows_name{ "viewsnap_route_" };

	// every row of the panel, section by section. a row that isn't kept is a
	// stand-in, which can't hold a choice or text; a kept row is the
	// config's own, so it can.
	inline constexpr session_row_t session_rows[]{
	    { "timer_compare", run_section, true, true },  // timer::compare_setting
	    { "feature_pb_ghost", run_section, true, true },
	    { "feature_auto_restart", run_section, true, true },
	    { "auto_restart_margin", run_section, true, true, session_when::always,
	      "feature_auto_restart" },  // restart::margin_setting
	    { "feature_auto_demos", run_section, true, true },

	    // the viewsnap rows are in Settings too; the fixed divider shows only while Auto count divider is off.
	    { "feature_viewsnaps", run_section, true, true },
	    { "viewsnap_auto_divider", run_section, true, true },
	    { "viewsnap_divider", run_section, true, true, session_when::always, "viewsnap_auto_divider", true },
	    { "viewsnap_auto_arm", run_section, true, true },
	    { "viewsnap_hint", run_section, true, true },

	    // the route choice of each map that has several: a row "viewsnap_route_<map>"
	    // (viewsnaps::route_row_prefix) each, only the map loaded in the panel.
	    { route_rows_name, run_section, true, true },

	    // a challenge mode run may switch it too.
	    // Fullbright is in Settings too; its brightness shows only while it is on.
	    { "fullbright", run_section, true, true },
	    { "fullbright_brightness", run_section, true, true, session_when::always, "fullbright" },
	    { "feature_funnel_into_portals", run_section, false },

	    // the tools that act when used: rows that do what their bind
	    // does, never saved (practice/practice.h, recorded_partner.h).
	    { "tool_noclip", "Practice tools", false },
	    { "tool_timescale", "Practice tools", false },
	    { "practice_timescale", "Practice tools", true },
	    { "feature_route_line", "Practice tools", true },
	    { "feature_instant_restart", savestate_section, true },
	    { "instant_restart_lead", savestate_section, true, false, session_when::always, "feature_instant_restart" },
	    { "savestate_slot", savestate_section, false },
	    { "bookmark_slot", savestate_section, false },
	    { "guest_bookmarks", savestate_section, true, false, session_when::hosting },
	    { "guest_savestates", savestate_section, true, false, session_when::hosting },
	    { "tool_segment_loop", "Segment loops", false },
	    { "split_loop_start", "Segment loops", true },
	    { "split_loop_end", "Segment loops", true },
	    { "tool_loop_bookmarks", "Segment loops", false },
	    { "takeover_point", takeover_section, true },
	    { "takeover_lead_in", takeover_section, true },
	    { "tool_recorded_partner", "Recorded partner", false },
	    { "recorded_partner_robot", "Recorded partner", true },
	    { "recorded_partner_timing", "Recorded partner", true },
	    { "coop_remote_view", "Coop", true, true },  // coop::RemoteView::setting

	    // a coop session's own value, never saved; it waits only in coop.
	    { "feature_load_delay", "Coop", false },
	    { "feature_trigger_view", "Trigger tools", false },
	    { "trigger_view_every_trigger", "Trigger tools", false },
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

	// a row only the panel shows: on it, and not shared with the Settings list.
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
