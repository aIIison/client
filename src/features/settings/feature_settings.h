#pragma once

#include "config.h"
#include "feature_table.h"
#include "row_places.h"
#include "session_rows.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// the feature table's rows a player switches, as settings rows (#263): the
// settings screen shows them like any other setting, the config saves them,
// and a row that can't be used says why instead of hiding. The console's
// p2sr_feature is for development only. A row may also have other values in
// certain places (row_places.h, #1269) and be held on or off by a bind
// (#609): the client gets the row's effective value, and Run mode applies
// after that. Any other on/off or number row gets the same (#620), as the
// value the config returns in place of the saved one.
namespace p2sr::settings {
	// a hold bind on a row: none, or the row on or off while its key is down.
	enum class hold_t : std::uint8_t {
		none,
		on,
		off,
	};

	// what a row gives the client (#609): held on (its maximum) or off by a
	// bind; else the value of the exception that holds where the player is
	// (row_places.h; null for none); else its value. Run mode applies after
	// this (feature_active), so nothing here turns on what Run mode keeps off.
	int effective_value( feature_t which, int value, const exception_t* place, hold_t hold ) noexcept;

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

			// why a tool's row can't be used where the player is (Recorded
			// partner out of challenge mode): the row is locked with this
			// note; null: it can.
			const char* ( *m_locked )(void* context, const char* setting){ };
		};

		// the switch for every performance row at once: on while any of
		// them is on.
		static constexpr const char* performance_setting = "performance_fixes";

		// a row's exceptions are its setting's values by place in the Config
		// (row_places.h: place_text). An older file kept them in two text
		// settings, every row's exceptions and the "Only in"s from before
		// #1269: while no row has an exception yet those are read once,
		// each row's entries become its exceptions as the row is added and
		// leave the text; once rows have exceptions they aren't registered.
		static constexpr const char* places_setting     = "settings.by_place";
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
		// are kept there and never saved, so a hold or an exception that stands in
		// for a row goes through here, and a row from an old file starts at its
		// default. before install( ).
		void use_session( SessionRows* session ) noexcept;

		// a row changed elsewhere (p2sr_feature, p2sr_performance): the
		// setting follows and is saved, without applying it again, and so
		// does the switch for all performance rows. false for a row without
		// a setting. A row whose exception or hold bind says otherwise gets
		// its effective value again.
		bool set( feature_t which, int value );

		// where the player is (possible_conditions, and the map loaded;
		// null or empty at the menu): each row whose effective value changes
		// with it is applied again. Called at map loads, level starts and
		// ends, and mode changes; never per frame. gameplay_free
		// (gameplay_conditions_free): the rows that affect gameplay
		// (gameplay_row) follow it too; else they keep what the last free
		// place gave them, so a load in a run changes none of them (#1059).
		// Returns the rows whose value by place started or stopped holding
		// (#1339): what a demo records as changed by the client itself.
		struct place_change_t {
			setting_id_t       m_setting;
			const exception_t* m_place;  // the one holding now; null: none, the row's own value is back
		};
		std::vector< place_change_t > set_context( condition_t possible, const char* map = nullptr, bool gameplay_free = true );

		// a row's value as it acts now (#1339): a feature row's effective
		// value, a plain row's own or what stands in for it. 0 for another.
		double acting( setting_id_t setting ) const;

		// the plain rows whose exceptions may not act on their own in a run
		// (#1059): slow walk and its speed.
		static bool gameplay_row( const char* setting ) noexcept;

		// the features and mods added their settings: their rows' saved
		// exceptions count from here, and an old "Only in" of theirs turns
		// into one.
		void rows_added( );

		// where the player is, as the rows see it: the bits (custom
		// actions' conditions read them too) and the map.
		condition_t context( ) const noexcept {
			return m_here.m_possible;
		}
		const here_t& here( ) const noexcept {
			return m_here;
		}

		// whether a row can have exceptions: the on/off and number rows,
		// but not those read at the start only.
		bool placeable( setting_id_t setting ) const;

		// a row's exceptions, in their order; empty for none. set_places
		// replaces them (the setting's values by place) and saves the config; false for a row that can't
		// have them, or a list longer than max_exceptions. Places that name
		// nothing are dropped.
		std::vector< exception_t > places( setting_id_t setting ) const;
		bool                       set_places( setting_id_t setting, const std::vector< exception_t >& exceptions );

		// an "Only in" condition as #609 had it: the row's value only counts
		// there. It becomes the exception "there: the value" after the row's
		// own, and the row's normal value off (its default for a number).
		// Old configs and the SAR import's place-only switches go through it.
		// Anywhere, or a value already off, changes nothing. false for a row
		// that can't have exceptions.
		bool add_only_in( setting_id_t setting, condition_t condition );

		// the exception that gives the row its value where the player is
		// now; null for none.
		const exception_t* holding_here( setting_id_t setting ) const;

		// every row of one section locked, with a note, until it is called
		// again with null (#1012: the Crosshair section while a map is
		// loaded). The section and note are kept, so they must outlive it.
		// Its rows can't be changed from the menu, a bind or set( ).
		void lock_section( const char* section, const char* note ) noexcept {
			m_locked_section = section;
			m_locked_note    = note;
		}
		// the locked section's rows keep the place they see now, their values
		// by place included, until let go (#1375: the Crosshair section for a
		// whole Run mode attempt, across its maps); set_context moves the
		// other rows only. Holding needs a locked section and keeps it while
		// held. Letting go applies where the player is now and returns the
		// rows whose value by place started or stopped holding, as
		// set_context does; empty when nothing was held.
		void                          hold_section_places( );
		std::vector< place_change_t > release_section_places( );
		bool                          section_places_held( ) const noexcept {
            return m_section_held;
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
		// settings_model.h) and the row's tag ("CM: 60 · +2": its first
		// exception, and how many more); context is this
		// (SettingsModel::set_row_menu). places on the on/off and number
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

		// a game option the client keeps in a hidden setting (#1269,
		// game_options/remembered_cvar.h: the FPS cap, the fields of view):
		// listed nowhere as a row, it changes by place like one, on its game
		// page's row; the client sets the option to the setting's value.
		static bool kept_option( const char* setting ) noexcept;

		// the most group rows there are (feature_settings.cpp, group_rows).
		static constexpr std::size_t max_groups{ 4 };

	private:
		struct plain_hold_t {
			setting_id_t m_setting;
			hold_t       m_hold;
		};

		static void                   on_change( void* context, setting_id_t setting );
		feature_t                     feature_of( setting_id_t setting ) const noexcept;
		int                           value( std::size_t index ) const noexcept;
		int                           effective( std::size_t index ) const noexcept;
		void                          apply( std::size_t index, bool chosen );                         // the effective value to the client
		void                          reapply( std::size_t index );                                    // the same, only when it changed
		void                          read_places( setting_id_t setting );                             // one setting's values by place into m_places
		void                          migrate_places( );                                               // an older file's text settings, for the rows there are now
		bool                          plain_row( setting_id_t setting ) const;                         // a row that isn't a feature's and can have exceptions
		const here_t&                 here_of( const char* setting ) const noexcept;                   // where a row's exceptions look: frozen for a gameplay row in a run
		const exception_t*            holding_of( const char* setting ) const;                         // the exception of a row that holds now
		std::vector< place_change_t > places_now( ) const;                                             // every row with exceptions and the one holding now
		void                          changed_places( std::vector< place_change_t >& changes ) const;  // keeps the rows whose holding one changed since places_now
		void                          reapply_rows( );                                                 // every row's value where it is now
		hold_t                        plain_hold( setting_id_t setting ) const noexcept;
		void                          apply_plain( setting_id_t setting );  // its stand-in value to the config, or none
		void                          apply_plain_rows( );
		void                          apply_session( setting_id_t setting );               // a session row's value changed
		bool                          follow_performance( );                               // the switch for all of them follows the rows; true when it changed
		bool                          follow_groups( );                                    // each group's row follows its members; true when one changed
		std::size_t                   group_index( setting_id_t setting ) const noexcept;  // max_groups for a setting that isn't a group's row

		Config*                                   m_config{ };
		SessionRows*                              m_session{ };
		sources_t                                 m_sources{ };
		std::array< setting_id_t, feature_count > m_ids{ };
		std::array< hold_t, feature_count >       m_holds{ };
		std::array< int, feature_count >          m_applied{ };  // what the client was given last
		std::vector< plain_hold_t >               m_plain_holds;
		std::vector< row_places_t >               m_places;         // every row's exceptions, as the Config's values by place have them
		here_t                                    m_here;           // where the player is
		here_t                                    m_gameplay_here;  // what the gameplay rows' exceptions see
		here_t                                    m_section_here;   // what the locked section's rows see while held (#1375)
		bool                                      m_section_held{ };
		setting_id_t                              m_performance{ invalid_setting };
		std::array< setting_id_t, max_groups >    m_groups{ };
		setting_id_t                              m_old_places{ invalid_setting };      // an older file's exceptions left to move
		setting_id_t                              m_old_conditions{ invalid_setting };  // an older file's "Only in"s left to move
		bool                                      m_installed{ };
		bool                                      m_writing{ };  // set( ) is writing; the listener stays out
		const char*                               m_locked_section{ };
		const char*                               m_locked_note{ };
	};

	// a row's exception at index as its menu lists it, its place and its
	// value as the row shows it ("Challenge mode: 60"); false past the last.
	bool place_item( const std::vector< exception_t >& exceptions, const setting_info_t& info, std::size_t index, char* label, std::size_t size );

	// a feature's problem among the client's errors, without the feature's
	// name in front ("hold_fov: the reset wasn't found" gives "the reset
	// wasn't found"); a group's problem ("performance fixes: ...") for a row
	// of that group. null when none mentions it.
	const char* feature_reason( feature_t which, const std::vector< std::string >& errors ) noexcept;
}
