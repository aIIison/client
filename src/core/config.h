#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>

// the client's settings: what each one is, its value, and who hears when it changes.
namespace p2sr {

	// the value kinds a setting can hold.
	enum class setting_type_t : std::uint8_t {
		toggle,   // 0 or 1
		integer,  // whole number in [minimum, maximum]
		decimal,  // number in [minimum, maximum]
		text,     // UTF-8 string
		key,      // a key binding, stored as the engine's key code
		choice,   // one of m_choices, stored as its id (text)
	};

	// which file a setting's value is written to: settings.ini holds what a player chooses in a menu, state.ini what
	// the client remembers for the player (a last tab, starred friends, an import done).
	enum class setting_store_t : std::uint8_t {
		settings,
		state,
	};

	// one entry of a choice setting.
	struct setting_choice_t {
		const char* m_id;     // stored value, snake_case
		const char* m_label;  // shown to the player
	};

	// everything the settings screen and mods need to list and edit a setting. plain data; every string must outlive
	// the Config (string literals, or a mod's own storage while it is loaded).
	struct setting_info_t {
		const char*    m_name;         // unique key, snake_case; mod settings are prefixed with the mod id
		const char*    m_owner;        // "client" or the mod id; the settings screen groups by it
		const char*    m_section;      // section inside the owner, e.g. "HUD"
		const char*    m_label;        // short display name
		const char*    m_description;  // one plain-language sentence
		setting_type_t m_type;
		double         m_default;       // numeric default (toggle, integer, decimal, key)
		double         m_minimum;       // integer and decimal only
		double         m_maximum;       // integer and decimal only
		const char*    m_default_text;  // text default; null means empty

		// choice only. the list outlives the Config and is read live, so its owner may change it: an entry with a null
		// m_id ends the list early (choices offered only sometimes, e.g. experimental ones). zero by default, so
		// initializers that stop before them stay warning-free.
		const setting_choice_t* m_choices{ };
		std::size_t             m_choice_count{ };

		// which file it is written to. has a default too, so initializers that stop before it compile unchanged.
		setting_store_t m_store{ setting_store_t::settings };
	};

	// one value a setting takes in a place (row_places.h): the place is opaque to the Config, space-separated words of
	// [A-Za-z0-9_./-]. the value is m_value for toggle, integer, decimal and key settings and m_text for text and
	// choice ones.
	struct setting_variant_t {
		const char* m_place;
		double      m_value;
		const char* m_text;
	};

	// where the file writes a setting: under [m_page], after the "--- m_section ---" comment (none when null), by
	// m_rank within the page. the strings outlive the Config.
	struct setting_file_place_t {
		const char*   m_page;
		const char*   m_section;
		std::uint32_t m_rank;
	};

	using setting_id_t = std::uint32_t;
	inline constexpr setting_id_t invalid_setting{ 0xFFFFFFFFu };

	// typed settings with defaults and change notification. used on the game thread; reads are an index lookup, cheap
	// enough for the frame path. files live in the user data folder, never in the game install.
	class Config {
	public:
		using listener_fn_t = void ( * )( void* context, setting_id_t setting );

		// a setting's place in settings.ini; false for one the order doesn't place, which goes under [general] or a
		// mod's [mod.<id>].
		using file_order_fn_t = bool ( * )( void* context, const setting_info_t& info, setting_file_place_t& place );

		static constexpr std::size_t max_listeners{ 32 };

		~Config( );
		Config( );
		Config( const Config& )            = delete;
		Config& operator=( const Config& ) = delete;

		// reads settings.ini and state.ini from the user data folder. false only when a file existed but could not be
		// used; then, and without files, the defaults stay.
		//
		// an older config.ini is read once: the first save turns it into the two and moves it to backups/. values for
		// settings not added yet are kept and applied when they are added; a line that doesn't read is skipped and the
		// others load.
		bool load( const char* folder );

		// writes the values that differ from their defaults on a worker thread, when something changed since the last
		// save; false when nothing was queued.
		//
		// setters only mark the files changed: the Client alone calls this, at fixed points (a once-a-second
		// housekeeping tick, a map load, shutdown), never a feature.
		bool save( );

		// register a setting; returns invalid_setting when the name is taken or the description is incomplete. ids are
		// stable until the Config dies.
		setting_id_t add( const setting_info_t& info );

		setting_id_t find( const char* name ) const noexcept;

		std::size_t count( ) const noexcept;

		// null for an unknown id.
		const setting_info_t* info( setting_id_t setting ) const noexcept;

		// the value; the type's zero for a wrong type or id.
		bool         toggle( setting_id_t setting ) const noexcept;
		std::int32_t integer( setting_id_t setting ) const noexcept;
		float        decimal( setting_id_t setting ) const noexcept;
		std::int32_t key( setting_id_t setting ) const noexcept;

		// valid until the setting changes; never null.
		const char* text( setting_id_t setting ) const noexcept;

		// false for a wrong type or id, or a value out of range; nothing is clamped.
		bool set_toggle( setting_id_t setting, bool value );
		bool set_integer( setting_id_t setting, std::int32_t value );
		bool set_decimal( setting_id_t setting, float value );
		bool set_key( setting_id_t setting, std::int32_t value );
		bool set_text( setting_id_t setting, const char* value );

		// back to the default.
		bool reset( setting_id_t setting );

		// called after a setting's value changed, on the game thread. false when the listener is null, already added,
		// or the table is full.
		bool add_listener( listener_fn_t listener, void* context ) noexcept;
		void remove_listener( listener_fn_t listener, void* context ) noexcept;

		// a value that stands in for the saved one, for toggle, integer and decimal settings; never saved. false for
		// another type, an unknown id or a value out of range.
		//
		// while it is set the typed getters return it, so the features that read the setting act on it; set_x, reset( )
		// and save( ) keep working on the saved value, which saved( ) reads. listeners are called when the value read
		// changes.
		bool   set_override( setting_id_t setting, double value );
		bool   clear_override( setting_id_t setting );
		bool   overridden( setting_id_t setting ) const noexcept;
		double saved( setting_id_t setting ) const noexcept;

		// a setting's values by place, kept beside its value in the file and saved with it; the Config stores them,
		// row_places applies them. variant( ) fills a list entry, whose strings are valid until the list changes.
		//
		// set_variants replaces the list; false for an unknown id, a bad place, or a value the setting can't take
		// (nothing is set then).
		std::size_t variant_count( setting_id_t setting ) const noexcept;
		bool        variant( setting_id_t setting, std::size_t index, setting_variant_t& variant ) const noexcept;
		bool        set_variants( setting_id_t setting, const setting_variant_t* list, std::size_t count );

		// how settings.ini groups and orders the settings (the Settings screen's pages, installed by
		// features/settings); without one, by owner in the order added.
		void set_file_order( file_order_fn_t order, void* context ) noexcept;

		// the lines the last load skipped, one text each ("settings.ini line 12: no '='; the file as it was is kept as
		// settings.ini.bad-<time>"), for the log and p2sr_status. null past the last.
		std::size_t skipped_count( ) const noexcept;
		const char* skipped( std::size_t index ) const noexcept;

	private:
		// the end of the game (core_start.h) waits until the last save is on disk.
		friend void stop_core( );
		void        finish_saves( );

		// data/config_impl.h holds this type, so storage and file handling change without touching
		// this header.
		struct impl_t;

		std::unique_ptr< impl_t > m_impl;
	};

}
