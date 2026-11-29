#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>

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

	// one entry of a choice setting.
	struct setting_choice_t {
		const char* m_id;     // stored value, snake_case
		const char* m_label;  // shown to the player
	};

	// the three setting profiles; per-profile settings keep one value each.
	enum class config_profile_t : std::uint8_t {
		challenge_mode,
		fullgame,
		practice,
		count
	};

	inline constexpr std::size_t config_profile_count{ static_cast< std::size_t >( config_profile_t::count ) };

	inline const char* config_profile_name( config_profile_t profile ) noexcept {
		switch( profile ) {
		case config_profile_t::challenge_mode:
			return "challenge_mode";
		case config_profile_t::fullgame:
			return "fullgame";
		case config_profile_t::practice:
			return "practice";
		default:
			return "unknown";
		}
	}

	// everything the settings screen and mods need to list and edit a setting.
	// plain data; every string must outlive the Config (string literals, or a
	// mod's own storage while it is loaded).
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
		bool           m_per_profile;   // one value per profile instead of one shared value

		// choice only. the list outlives the Config and is read live, so its
		// owner may change it: an entry with a null m_id ends the list early
		// (choices offered only sometimes, e.g. experimental ones). zero by
		// default, so initializers that stop before them stay warning-free.
		const setting_choice_t* m_choices{ };
		std::size_t             m_choice_count{ };
	};

	using setting_id_t = std::uint32_t;
	inline constexpr setting_id_t invalid_setting{ 0xFFFFFFFFu };

	// typed settings with defaults, profiles and change notification. used on
	// the game thread; reads are an index lookup, cheap enough for the frame
	// path. files live in the user data folder, never in the game install.
	class Config {
	public:
		using listener_fn_t = void ( * )( void* context, setting_id_t setting );

		static constexpr std::size_t max_listeners{ 32 };

		~Config( );
		Config( );
		Config( const Config& )            = delete;
		Config& operator=( const Config& ) = delete;

		// read the config from the user data folder (the implementation picks
		// the file name in it). values for settings not added yet are kept and
		// applied when they are added. a missing or corrupt file leaves the
		// defaults in place; returns false only when a file existed but could
		// not be used.
		bool load( const char* folder );

		// write the current values; the write itself runs on a worker thread.
		// false when nothing was queued.
		bool save( );

		// register a setting; returns invalid_setting when the name is taken or
		// the description is incomplete. ids are stable until the Config dies.
		setting_id_t add( const setting_info_t& info );

		setting_id_t find( const char* name ) const noexcept;

		std::size_t count( ) const noexcept;

		// null for an unknown id.
		const setting_info_t* info( setting_id_t setting ) const noexcept;

		// the active profile's value; the type's zero for a wrong type or id.
		bool         toggle( setting_id_t setting ) const noexcept;
		std::int32_t integer( setting_id_t setting ) const noexcept;
		float        decimal( setting_id_t setting ) const noexcept;
		std::int32_t key( setting_id_t setting ) const noexcept;

		// valid until the setting changes; never null.
		const char* text( setting_id_t setting ) const noexcept;

		// set the active profile's value (or the shared one). false for a wrong
		// type or id, or a value out of range; nothing is clamped.
		bool set_toggle( setting_id_t setting, bool value );
		bool set_integer( setting_id_t setting, std::int32_t value );
		bool set_decimal( setting_id_t setting, float value );
		bool set_key( setting_id_t setting, std::int32_t value );
		bool set_text( setting_id_t setting, const char* value );

		// back to the default in the active profile.
		bool reset( setting_id_t setting );

		config_profile_t profile( ) const noexcept;

		// switch profiles; listeners hear about every setting whose value changed.
		void set_profile( config_profile_t profile );

		// called after a setting's value changed, on the game thread. false when
		// the listener is null, already added, or the table is full.
		bool add_listener( listener_fn_t listener, void* context ) noexcept;
		void remove_listener( listener_fn_t listener, void* context ) noexcept;

	private:
		// data/config.cpp: the implementing task owns this type, so storage and
		// file handling change without touching this header.
		struct impl_t;

		std::unique_ptr< impl_t > m_impl;
	};

}
