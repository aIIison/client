#pragma once

#include "config.h"
#include "feature_table.h"
#include "row_conditions.h"
#include "session_rows.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// the feature table's rows a player switches, as settings rows (#263): the
// settings screen shows them like any other setting, the config saves them,
// and a row that can't be used says why instead of hiding. The console's
// p2sr_feature is for development only. A row may also be limited to where
// it acts ("only in…") and held on or off by a bind (#609): the client gets
// the row's effective value, and Run mode applies after that. Any other on/off
// or number row gets the same (#620), as the value the config returns in place
// of the saved one.
namespace p2sr::settings {
	// a hold bind on a row: none, or the row on or off while its key is down.
	enum class hold_t : std::uint8_t {
		none,
		on,
		off,
	};

	// what a row gives the client (#609): held on (its maximum) or off by a
	// bind; else off, or its default for a number row, where its condition
	// doesn't hold; else its value. Run mode applies after this
	// (feature_active), so nothing here turns on what Run mode keeps off.
	int effective_value( feature_t which, int value, condition_t condition, condition_t possible, hold_t hold ) noexcept;

	// rows the client reads once, as the game starts: their setting is the
	// next start's, the row stays what this run has.
	constexpr bool start_only( feature_t which ) noexcept {
		return which == feature_t::newer_dxvk;
	}

	// a row's lowest value, its off: 0, but 1 for the render queue, where 1
	// is the game's own depth. set( ) takes a lower value (the switch for
	// every performance row, p2sr_feature) as this; the config loads a saved
	// one as the default.
	constexpr int row_minimum( feature_t which ) noexcept {
		return which == feature_t::frame_queue_depth ? 1 : 0;
	}

	class FeatureSettings {
	public:
		// what the client gives: where a row's value goes, and its state.
		struct sources_t {
			void* m_context;

			// a row's effective value; applied whether or not the row is
			// available, so it takes effect once it is. chosen: the player's
			// value changed (or was loaded), not only where it counts.
			void ( *m_apply )( void* context, feature_t which, int value, bool chosen );
			bool ( *m_available )( void* context, feature_t which );

			// why a row is unavailable (its p2sr_status problem); null when
			// nothing says.
			const char* ( *m_reason )( void* context, feature_t which );
			// what a row that works still needs, as the note under it and
			// its own rows' (savestates in a start without Instant
			// savestates, #1019); null or empty for nothing.
			const char* ( *m_need )( void* context, feature_t which );
			run_mode_t ( *m_mode )( void* context );

			// every performance row off, or back on, at once
			// (p2sr_performance); each row then comes back through set( ).
			// null: no switch for all of them.
			void ( *m_set_performance )( void* context, bool on );

			// a practice_only row Run mode lets the player switch where
			// they are (#1212: Funnel into portals in a challenge mode
			// run); null: none.
			bool ( *m_run_allowed )( void* context, feature_t which ){ };
		};

		// the switch for every performance row at once: on while any of
		// them is on.
		static constexpr const char* performance_setting = "performance_fixes";

		// every row's condition, in one hidden text setting (row_conditions.h).
		static constexpr const char* conditions_setting = "settings.only_in";

		FeatureSettings( ) = default;
		~FeatureSettings( );
		FeatureSettings( const FeatureSettings& )            = delete;
		FeatureSettings& operator=( const FeatureSettings& ) = delete;

		// add a setting per row a player switches, give the client each
		// saved value, and follow the player's edits. false when the config
		// refused a setting or its listener.
		bool install( Config& config, const sources_t& sources );
		void remove( );

		// the Session settings panel's rows (#1079, session_rows.h): their edits
		// are kept there and never saved, so a hold or a condition that stands in
		// for a row goes through here, and a row from an old file starts at its
		// default. before install( ).
		void use_session( SessionRows* session ) noexcept;

		// a row changed elsewhere (p2sr_feature, p2sr_performance): the
		// setting follows and is saved, without applying it again, and so
		// does the switch for all performance rows. false for a row without
		// a setting. A row whose condition or hold bind says otherwise gets
		// its effective value again.
		bool set( feature_t which, int value );

		// where the player is (possible_conditions): each row whose
		// effective value changes with it is applied again. Called at map
		// loads, level starts and ends, and mode changes; never per frame.
		// gameplay_free (gameplay_conditions_free): the rows that affect
		// gameplay (gameplay_row) follow it too; else they keep what the
		// last free place gave them, so a load in a run changes none of them.
		void set_context( condition_t possible, bool gameplay_free = true );

		// the plain rows whose condition may not act on its own in a run
		// (#1059): slow walk and its speed.
		static bool gameplay_row( const char* setting ) noexcept;

		// the features and mods added their settings: their rows' saved
		// conditions count from here.
		void rows_added( );

		condition_t context( ) const noexcept {
			return m_possible;
		}

		// a row's condition; anywhere for a row without one or that can't
		// have one. set_condition saves it with the config; false for a row
		// that can't have one.
		condition_t condition( setting_id_t setting ) const noexcept;
		bool        set_condition( setting_id_t setting, condition_t condition );

		// every row of one section locked, with a note, until it is called
		// again with null (#1012: the Crosshair section while a map is
		// loaded). The section and note are kept, so they must outlive it.
		// Its rows can't be changed from the menu, a bind or set( ).
		void lock_section( const char* section, const char* note ) noexcept {
			m_locked_section = section;
			m_locked_note    = note;
		}
		// the note when a row is locked that way, else null.
		const char* section_lock( setting_id_t setting ) const noexcept;
		const char* section_lock( feature_t which ) const noexcept;

		// a hold bind's press (on, off) or release (none) on an on/off row.
		// false for a row that can't be held or is locked; a locked row's
		// hold from before stays until release_holds. release_holds lets go of all
		// of them, for when a key's release may never come (a level ends).
		bool hold( setting_id_t setting, hold_t hold );
		void release_holds( );

		// what a settings row's menu offers (row_offer bits in
		// settings_model.h) and the row's tag; context is this
		// (SettingsModel::set_row_menu). conditions on the on/off and number
		// rows, toggle and hold binds on the on/off ones.
		static std::uint32_t row_menu( void* context, setting_id_t setting, char* tag, std::size_t size );
		std::uint32_t        offers( setting_id_t setting ) const;

		// the settings model's row state (SettingsModel::set_row_state): the
		// note under a row and whether it is locked. context is this.
		static bool row_state( void* context, setting_id_t setting, char* note, std::size_t size );

		// the settings model's heading state (SettingsModel::set_heading_state):
		// a locked section's note, once under its heading; its rows only fade.
		static void heading_state( void* context, const char* section, char* note, std::size_t size );

		// the feature a setting belongs to without being its row (#1102): a
		// tool's row and its tuning; feature_t::count for none.
		static feature_t owner_of( const char* setting ) noexcept;
		// a practice_only feature's setting, in Run mode: locked.
		bool practice_locked( setting_id_t setting ) const;
		// the Settings sections (not the Session settings panel's) that
		// hold a practice_only feature's settings, at most capacity of them:
		// each gets a note and Switch to Practice in Run mode.
		static constexpr std::size_t max_practice_sections{ 4 };
		std::size_t                  practice_sections( const char** sections, std::size_t capacity ) const;
		// the player is in Run mode (no mode source: Run).
		bool run_mode( ) const;

		// whether a player gets a setting for this row: every row but the
		// ones that switch off the client's own way into its menus.
		static bool listed( feature_t which ) noexcept;

		// a row that a group's row stands for on the Performance page
		// (#1169): it keeps its setting, but the list shows only the
		// group's row, which switches all its members at once.
		static bool grouped( const char* setting ) noexcept;

		// an on/off row the Controls page shows as a key row instead, its
		// key holding the row on (#1268): Slow walk. It is listed nowhere as
		// a row, but holds and is limited like one.
		static bool held_row( const char* setting ) noexcept;

		// the most group rows there are (feature_settings.cpp, group_rows).
		static constexpr std::size_t max_groups{ 4 };

	private:
		struct plain_hold_t {
			setting_id_t m_setting;
			hold_t       m_hold;
		};

		static void on_change( void* context, setting_id_t setting );
		feature_t   feature_of( setting_id_t setting ) const noexcept;
		int         value( std::size_t index ) const noexcept;
		int         effective( std::size_t index ) const noexcept;
		void        apply( std::size_t index, bool chosen );                      // the effective value to the client
		void        reapply( std::size_t index );                                 // the same, only when it changed
		void        read_conditions( );                                           // from the hidden setting
		bool        plain_row( setting_id_t setting ) const;                      // a row that isn't a feature's and can be limited
		condition_t plain_possible( const setting_info_t& info ) const noexcept;  // where a plain row's condition looks
		hold_t      plain_hold( setting_id_t setting ) const noexcept;
		void        apply_plain( setting_id_t setting );  // its stand-in value to the config, or none
		void        apply_plain_rows( );
		void        apply_session( setting_id_t setting );               // a session row's value changed
		bool        follow_performance( );                               // the switch for all of them follows the rows; true when it changed
		bool        follow_groups( );                                    // each group's row follows its members; true when one changed
		std::size_t group_index( setting_id_t setting ) const noexcept;  // max_groups for a setting that isn't a group's row

		Config*                                   m_config{ };
		SessionRows*                              m_session{ };
		sources_t                                 m_sources{ };
		std::array< setting_id_t, feature_count > m_ids{ };
		std::array< condition_t, feature_count >  m_conditions{ };
		std::array< hold_t, feature_count >       m_holds{ };
		std::array< int, feature_count >          m_applied{ };  // what the client was given last
		std::vector< plain_hold_t >               m_plain_holds;
		condition_t                               m_possible{ only_in::every };
		condition_t                               m_gameplay_possible{ only_in::every };  // what the gameplay rows' conditions see
		setting_id_t                              m_performance{ invalid_setting };
		std::array< setting_id_t, max_groups >    m_groups{ };
		setting_id_t                              m_conditions_id{ invalid_setting };
		bool                                      m_installed{ };
		bool                                      m_writing{ };  // set( ) is writing; the listener stays out
		const char*                               m_locked_section{ };
		const char*                               m_locked_note{ };
	};

	// a feature's problem among the client's errors, without the feature's
	// name in front ("hold_fov: the reset wasn't found" gives "the reset
	// wasn't found"); a group's problem ("performance fixes: ...") for a row
	// of that group. null when none mentions it.
	const char* feature_reason( feature_t which, const std::vector< std::string >& errors ) noexcept;
}
