#pragma once

#include "config.h"

#include <array>
#include <cstddef>
#include <cstdint>

// what the settings screen shows, built from the config's metadata: nothing
// here knows a particular setting. Portable and UI-free, so the tests drive
// it directly; settings_screen binds it to the UI.
namespace p2sr::settings {
	// what a row is. headings are rows too, so the list stays one flat array.
	enum class row_kind_t : std::int32_t {
		owner,    // "Client", then each mod
		section,  // a section inside an owner
		setting,
	};

	// one row as RML binds it (plain fields, fixed buffers).
	struct row_t {
		std::int32_t m_id;    // the setting id; -1 for headings
		std::int32_t m_kind;  // row_kind_t
		std::int32_t m_type;  // setting_type_t, settings only
		bool         m_on;    // a toggle's value
		bool         m_per_profile;
		bool         m_capturing;  // a key row waiting for a key
		bool         m_conflict;   // a key row sharing its key with another
		float        m_number;     // integer and decimal value
		float        m_minimum;
		float        m_maximum;
		float        m_step;  // one press of - or +
		char         m_label[ 64 ];
		char         m_description[ 192 ];
		char         m_value[ 64 ];  // the value as text (text, key, numbers; a choice's label)
		char         m_note[ 96 ];   // conflict or range note
	};

	class SettingsModel {
	public:
		// generous: every client setting plus a few mods' worth.
		static constexpr std::size_t max_rows{ 256 };

		explicit SettingsModel( Config& config );

		// rebuilds the rows from the config, the search and the capture state.
		void rebuild( );

		// filters by label, description, name, section and owner, without case.
		void set_query( const char* query );

		// edits; each saves the config. false for an unknown id, a wrong
		// type or a value the setting doesn't accept. a choice is set by id.
		bool toggle( setting_id_t setting );
		bool set_value( setting_id_t setting, const char* text );

		// one step down (direction < 0) or up for a number, kept in range;
		// the previous or next entry for a choice, wrapping around.
		bool step( setting_id_t setting, std::int32_t direction );
		bool reset( setting_id_t setting );

		// a choice setting's list, for its dropdown: the entries offered now
		// (0 for any other setting), each one's label and the current one.
		// choose picks an entry as step( ) does.
		std::size_t choice_count( setting_id_t setting ) const noexcept;
		const char* choice_label( setting_id_t setting, std::size_t index ) const noexcept;
		std::size_t current_choice( setting_id_t setting ) const noexcept;
		bool        choose( setting_id_t setting, std::size_t index );

		// the bind editor: capture waits for the next key on one key setting;
		// Escape cancels, anything else the engine can bind is taken.
		bool begin_capture( setting_id_t setting );
		bool capture_key( std::int32_t engine_code );
		void cancel_capture( );
		bool capturing( ) const noexcept {
			return m_capturing != invalid_setting;
		}

		// unbind a key setting.
		bool clear_key( setting_id_t setting );

		void set_profile( config_profile_t profile );

		const row_t* rows( ) const noexcept {
			return m_rows.data( );
		}

		// the live count RML reads; stable address.
		const std::size_t* row_count( ) const noexcept {
			return &m_count;
		}

		// a dotted name ("mods.<id>") belongs to a Settings page, which shows
		// it itself (SettingsScreen::add_page); the list leaves it out.
		static bool listed( const setting_info_t& info ) noexcept;

		// settings shown and settings in total, for the status line.
		std::size_t shown( ) const noexcept {
			return m_shown;
		}

		std::size_t total( ) const noexcept {
			return m_total;
		}

	private:
		void add_heading( row_kind_t kind, const char* label );
		void add_setting( setting_id_t setting, const setting_info_t& info );
		bool matches( const setting_info_t& info ) const noexcept;
		bool changed( bool result );

		Config&                       m_config;
		std::array< row_t, max_rows > m_rows{ };
		std::size_t                   m_count{ };
		std::size_t                   m_shown{ };
		std::size_t                   m_total{ };
		char                          m_query[ 64 ]{ };
		setting_id_t                  m_capturing{ invalid_setting };
	};
}
