#pragma once

#include "config.h"

#include <cstddef>
#include <cstdint>
#include <vector>

// the Session settings panel's rows (#1079): the in-play tools a player
// switches while playing, which last until the game restarts. Their rows
// leave the Settings list for the panel (settings_layout.h) and a change to
// one is never saved: it is a stand-in value (Config::set_override), so every
// feature that reads the setting follows it, and the file keeps the default.
// A row marked kept is on the panel but saved like any other. A shortcut is
// a kept row that stays in the Settings list too: the panel's Run section
// shows the run options of the chamber panel (Ghost, Auto-restart, Record
// demo, Compare against) as the same settings, never copies. Portable, no
// UI.
namespace p2sr::settings {
	// one row of the panel, by its setting's name.
	struct session_row_t {
		const char* m_name;
		bool        m_kept;         // saved, not reset at the game's start
		bool        m_shortcut{ };  // kept, and still in the Settings list: the panel's Run section shows it too
	};

	// the section at the panel's top with the shortcuts, in their order here.
	inline constexpr const char* run_section{ "Run" };

	// every row of the panel: the Run section's shortcuts, the in-play tools,
	// then the rows that stay. a row that isn't kept is a stand-in, which
	// can't hold a choice or text; a kept row is the config's own, so it can.
	inline constexpr session_row_t session_rows[]{
	    { "feature_pb_ghost", true, true },
	    { "feature_auto_restart", true, true },
	    { "feature_auto_demos", true, true },
	    { "timer_compare", true, true },  // timer::compare_setting
	    { "feature_funnel_into_portals", false },
	    // the tools that act when used (#1102): rows that do what their bind
	    // does, never saved (practice/practice.h, recorded_partner.h).
	    { "tool_noclip", false },
	    { "tool_timescale", false },
	    { "practice_timescale", true },
	    { "tool_segment_loop", false },
	    { "tool_recorded_partner", false },
	    { "savestate_slot", false },
	    { "bookmark_slot", false },
	    { "feature_prevent_ehm", false },
	    { "ehm_slot", false },
	    { "ehm_serial", false },
	    { "feature_trigger_view", false },
	    { "trigger_view_every_trigger", false },
	};

	// the panel's row for a setting's name; null for one that isn't on it.
	const session_row_t* find_session_row( const char* name ) noexcept;

	// the values the panel's rows have this session. The settings model and
	// the feature settings write and read through it.
	class SessionRows {
	public:
		explicit SessionRows( Config& config ) noexcept
		    : m_config( config ) {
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
	};
}
