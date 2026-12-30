#pragma once

#include "component.h"
#include "config.h"
#include "events.h"
#include "feature_table.h"
#include "ready_binds.h"
#include "row_places.h"
#include "session_rows.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

// the feature table's rows a player switches, as settings: saved, with other values in certain
// places (row_places.h), and held on or off by a bind. a row that can't be used says why instead of
// hiding. any other on/off or number row gets the same, as the value the config returns.
namespace p2sr::settings {
	// a hold bind on a row: none, or the row on or off while its key is down.
	enum class hold_t : std::uint8_t {
		none,
		on,
		off,
	};

	// what a row gives the client: held on (its maximum) or off by a bind; else the value of the
	// exception that holds where the player is (null for none); else its value. Run mode applies after
	// this (feature_active).
	int effective_value( feature_t which, int value, const exception_t* place, hold_t hold ) noexcept;

	// the two timers: every run is timed and split, so nothing switches them off. the HUD editor hides one.
	bool always_on( feature_t which );

	// a row that can have exceptions by place, and be held by a bind when it is on/off: every listed row but the load
	// delay, a coop session's own value that nothing keeps.
	bool conditional_row( feature_t which );

	class FeatureSettings : public SelfAdding< FeatureSettings, Component > {
	public:
		// what the client gives: where a row's value goes, and its state.
		struct sources_t {
			void* m_context;

			// a row's effective value, whether or not the row is available, so it takes effect once it is.
			// chosen: the player's value changed (or was loaded), not only where it counts.
			void ( *m_apply )( void* context, feature_t which, int value, bool chosen );

			bool ( *m_available )( void* context, feature_t which );

			// why a row is unavailable (its p2sr_status problem); null when nothing says.
			const char* ( *m_reason )( void* context, feature_t which );

			// what a row that works still needs, as the note under it and its own rows' (savestates in a start
			// without Instant savestates); null or empty for nothing.
			const char* ( *m_need )( void* context, feature_t which );

			run_mode_t ( *m_mode )( void* context );

			// every performance row off, or back on, at once (p2sr_performance); each row then comes back
			// through set( ). null: no switch for all of them.
			void ( *m_set_performance )( void* context, bool on );

			// a practice_only row Run mode lets the player switch where they are (Funnel into portals in a
			// challenge mode run); null: none.
			bool ( *m_run_allowed )( void* context, feature_t which ){ };

			// why a tool's row can't be used where the player is (Recorded partner out of challenge mode): the
			// row is locked with this note; null: it can.
			const char* ( *m_locked )(void* context, const char* setting){ };
		};

		// the switch for every performance row at once: on while any of them is on.
		static constexpr const char* performance_setting = "performance_fixes";

		// an older file's two text settings, every row's exceptions and the "Only in"s from before those:
		// each row's entries become its values by place in the Config as the row is added, and leave the
		// text.
		static constexpr const char* places_setting     = "settings.by_place";
		static constexpr const char* conditions_setting = "settings.only_in";

		FeatureSettings( );
		~FeatureSettings( ) override;

		void install( ) override;

		// what a row's binds run, p2sr_feature and p2sr_by_place.
		void first_frame( ) override;

		// add a setting per row a player switches, give the client each saved value, and follow the
		// player's edits. false when the config refused a setting or its listener.
		bool install( Config& config, const sources_t& sources );
		void remove( ) override;

		// the keys that could change a gameplay setting (ready_binds.h).
		void report( Report& report ) const override;

		// the Session settings panel's rows (session_rows.h): their edits are kept there and never saved,
		// so what stands in for a row goes through here. before install( ).
		void use_session( SessionRows* session ) noexcept;

		SessionRows* session( ) const noexcept {
			return m_session;
		}

		// a row changed elsewhere (p2sr_feature, p2sr_performance): the setting follows and is saved, and
		// so do the switches over it; an exception or a hold still counts. false for a row without a
		// setting.
		bool set( feature_t which, int value );

		// a row whose value by place started or stopped holding: what a demo records as changed by the client.
		struct place_change_t {
			setting_id_t       m_setting;
			const exception_t* m_place;  // the one holding now; null: none, the row's own value is back
		};

		// where the player is (possible_conditions and the map; null or empty at the menu), at map loads,
		// level starts and ends, and mode changes. gameplay_free (gameplay_conditions_free): the gameplay
		// rows follow it too; else they keep the last free place's, so a load in a run changes none of them.
		std::vector< place_change_t > set_context( condition_t possible, const char* map = nullptr,
		                                           bool gameplay_free = true );

		// a row's value as it acts now: a feature row's effective value, a plain row's own or what stands
		// in for it. 0 for another.
		double acting( setting_id_t setting ) const;

		// the plain rows whose exceptions may not act on their own in a run: slow walk and its speed.
		static bool gameplay_row( const char* setting ) noexcept;

		// the features and mods added their settings: their rows' saved exceptions count from here, and an
		// old "Only in" of theirs turns into one.
		void rows_added( );

		// where the player is, as the rows see it: the bits (custom actions' conditions read them too) and
		// the map.
		condition_t context( ) const noexcept {
			return m_here.m_possible;
		}

		const here_t& here( ) const noexcept {
			return m_here;
		}

		// whether a row can have exceptions: the on/off and number rows.
		bool placeable( setting_id_t setting ) const;

		// a row's exceptions, in their order; empty for none. set_places replaces and saves them, without
		// places that name nothing; false for a row that can't have them, or a list longer than
		// max_exceptions.
		std::vector< exception_t > places( setting_id_t setting ) const;
		bool                       set_places( setting_id_t setting, const std::vector< exception_t >& exceptions );

		// an "Only in" as older versions had it: the exception "there: the value", and the row's own value
		// off. nothing changes for anywhere, or a value already off. false for a row that can't have
		// exceptions.
		bool add_only_in( setting_id_t setting, condition_t condition );

		// the exception that gives the row its value where the player is now; null for none.
		const exception_t* holding_here( setting_id_t setting ) const;

		// every row of one section locked, with a note, until it is called again with null (the Crosshair
		// section while a map is loaded). the section and the note are kept, so they must outlive it.
		void set_locked_section( const char* section, const char* note ) noexcept {
			m_locked_section = section;
			m_locked_note    = note;
		}

		// the locked section's rows keep the place they see now until let go (the Crosshair section for a
		// whole Run mode attempt, across its maps). letting go returns what set_context does; empty when
		// nothing was held.
		void                          hold_section_places( );
		std::vector< place_change_t > release_section_places( );
		bool                          section_places_held( ) const noexcept {
            return m_section_held;
		}

		// the note when a row is locked that way, else null.
		const char* section_lock( setting_id_t setting ) const noexcept;
		const char* section_lock( feature_t which ) const noexcept;

		// a hold bind's press (on, off) or release (none) on an on/off row; false for a row that can't be
		// held or is locked. release_holds lets go of all of them, for when a key's release may never come
		// (a level ends).
		bool hold( setting_id_t setting, hold_t hold );
		void release_holds( );

		// what a settings row's menu offers (row_offer bits in settings_model.h) and the row's tag ("CM: 60
		// · +2": its first exception, and how many more): SettingsModel::set_row_menu.
		std::uint32_t row_menu( setting_id_t setting, char* tag, std::size_t size ) const;
		std::uint32_t offers( setting_id_t setting ) const;

		// the settings model's row state (SettingsModel::set_row_state): the note under a row and whether
		// it is locked.
		bool row_state( setting_id_t setting, char* note, std::size_t size ) const;

		// the settings model's heading state (SettingsModel::set_heading_state): a locked section's note,
		// once under its heading; its rows only fade.
		void heading_state( const char* section, char* note, std::size_t size ) const;

		// the feature a setting belongs to without being its row: a tool's row and its tuning;
		// no_feature for none.
		static feature_t owner_of( const char* setting ) noexcept;

		// a practice_only feature's setting, in Run mode: locked.
		bool practice_locked( setting_id_t setting ) const;

		// the player is in Run mode (no mode source: Run).
		bool run_mode( ) const;

		// whether a player gets a setting for this row: every row but the ones that switch off the client's
		// own way into its menus.
		static bool listed( feature_t which ) noexcept;

		// a row that a group's row stands for on the Performance page: it keeps its setting, but the list
		// shows only the group's row, which switches all its members at once.
		static bool grouped( const char* setting ) noexcept;

		// an on/off row the Keys & mouse page shows as a key row instead, its key holding the row on: Slow
		// walk. it is listed nowhere as a row, but holds and is limited like one.
		static bool held_row( const char* setting ) noexcept;

		// a game option the client keeps in a hidden setting (game_options/remembered_cvar.h: the FPS cap,
		// the fields of view): listed nowhere as a row, it changes by place like one, on its page's
		// row.
		static bool kept_option( const char* setting ) noexcept;

		// the most group rows there are (row_groups.h).
		static constexpr std::size_t max_groups{ 4 };

	private:
		// what the client gives (feature_settings_client.cpp).
		sources_t   client_sources( ) const;
		void        apply_row( feature_t which, int value, bool chosen );
		const char* unavailable_reason( feature_t which ) const;
		const char* row_need( feature_t which ) const;
		const char* row_lock( const char* setting ) const;
		bool        run_allowed( feature_t which ) const;
		void        set_performance( bool on );
		void        on_frame( const frame_event_t& event );

		struct plain_hold_t {
			setting_id_t m_setting;
			hold_t       m_hold;
		};

		// adding the rows.
		bool         add_leading_rows( feature_t which );
		bool         add_feature_row( feature_t which );
		setting_id_t add_switch_row( const char* name, const char* section, const char* label,
		                             const char* description );
		setting_id_t add_old_values( const char* name, const char* label );

		// the features' rows and their values, by their index in the feature table.
		feature_t feature_of( setting_id_t setting ) const noexcept;
		bool      available( feature_t which ) const;
		int       value( std::size_t index ) const noexcept;
		int       effective( std::size_t index ) const noexcept;
		void      apply( std::size_t index, bool chosen );  // the effective value to the client
		void      reapply( std::size_t index );             // the same, only when it changed
		bool      store( std::size_t index, int value );
		void      on_change( setting_id_t setting );

		// the switches over several rows; follow_* are true when one changed.
		std::size_t group_index( setting_id_t setting ) const noexcept;  // max_groups for any other setting
		bool        switched_on( feature_t which ) const noexcept;
		bool        write_switch( setting_id_t setting, bool on );
		void        switch_group( std::size_t slot );
		bool        follow_performance( );
		bool        follow_groups( );

		// row_state for each kind of row, and the notes they share: feature_row_state.cpp.
		bool performance_state( char* note, std::size_t size ) const;
		bool group_state( std::size_t slot, char* note, std::size_t size ) const;
		bool plain_state( setting_id_t setting, char* note, std::size_t size ) const;
		bool feature_state( feature_t which, setting_id_t setting, char* note, std::size_t size ) const;
		bool note_unavailable( feature_t which, char* note, std::size_t size ) const;
		bool note_elsewhere( setting_id_t setting, char* note, std::size_t size ) const;
		bool note_need( feature_t owner, char* note, std::size_t size ) const;

		// the values by place, and an older file's moved into them: feature_places.cpp.
		void read_places( setting_id_t setting );
		void migrate_places( );
		bool migrate_old_places( );
		void migrate_old_conditions( bool changed );

		static std::vector< exception_t > kept_values( const setting_info_t&             info,
		                                               const std::vector< exception_t >& exceptions );
		bool                              set_off( setting_id_t setting );

		// where a row's exceptions look, and the one that holds there now.
		const here_t&      here_of( const char* setting ) const noexcept;
		const exception_t* holding_of( const char* setting ) const;

		// the rows with exceptions around a move: what held before, and what changed since.
		std::vector< place_change_t > places_now( ) const;
		void                          changed_places( std::vector< place_change_t >& changes ) const;
		bool                          place_moved( place_change_t& change ) const;
		void                          reapply_rows( );

		// the plain rows, which aren't a feature's: what stands in for a value goes to the config.
		bool   plain_row( setting_id_t setting ) const;
		hold_t plain_hold( setting_id_t setting ) const noexcept;
		void   apply_plain( setting_id_t setting );
		void   apply_plain_rows( );
		void   apply_session( setting_id_t setting );

		Config*                      m_config{ };
		SessionRows*                 m_session{ };
		std::optional< SessionRows > m_session_rows;  // the client's own
		sources_t                    m_sources{ };
		mutable ReadyBinds           m_ready_binds;  // reads the keys as it is asked

		// each feature's setting, hold, and what the client was given last.
		std::array< setting_id_t, max_features > m_ids{ };
		std::array< hold_t, max_features >       m_holds{ };
		std::array< int, max_features >          m_applied{ };

		// the plain rows' holds, and every row's exceptions, as the Config's values by place have them.
		std::vector< plain_hold_t > m_plain_holds;
		std::vector< row_places_t > m_places;

		// where the player is, what the gameplay rows see of it, and the locked section's rows while held.
		here_t m_here;
		here_t m_gameplay_here;
		here_t m_section_here;
		bool   m_section_held{ };

		// the switches over several rows, and an older file's values left to move.
		setting_id_t                           m_performance{ invalid_setting };
		std::array< setting_id_t, max_groups > m_groups{ };
		setting_id_t                           m_old_places{ invalid_setting };
		setting_id_t                           m_old_conditions{ invalid_setting };

		bool m_installed{ };
		bool m_writing{ };  // set( ) is writing; the listener stays out

		const char* m_locked_section{ };
		const char* m_locked_note{ };
	};

	// a row's exception at index as its menu lists it, its place and its value as the row shows it
	// ("Challenge mode: 60"); false past the last.
	bool place_item( const std::vector< exception_t >& exceptions, const setting_info_t& info, std::size_t index,
	                 char* label, std::size_t size );

	// a feature's problem among the client's errors, without the feature's name in front ("hold_fov:
	// the reset wasn't found" gives "the reset wasn't found"); a group's problem ("performance fixes:
	// ...") for a row of that group. null when none mentions it.
	const char* feature_reason( feature_t which, const std::vector< std::string >& errors ) noexcept;
}
