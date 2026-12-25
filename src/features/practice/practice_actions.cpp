#include "practice.h"

#include "console.h"
#include "find_or_add.h"
#include "text.h"

#include <cstdio>
#include <cstring>

// the practice tools' settings, and the actions the keys on the Keys & mouse page run.
namespace p2sr::practice {
	namespace {
		setting_info_t practice_setting( const char* name, const char* label, const char* description ) {
			setting_info_t info{ };
			info.m_name        = name;
			info.m_owner       = "client";
			info.m_section     = "Practice";
			info.m_label       = label;
			info.m_description = description;

			return info;
		}

		setting_info_t toggle_setting( const char* name, const char* label, const char* description ) {
			setting_info_t info = practice_setting( name, label, description );
			info.m_type         = setting_type_t::toggle;
			info.m_maximum      = 1.0;

			return info;
		}

		// a bookmark or savestate slot, 1 to 9.
		setting_info_t slot_setting( const char* name, const char* label, const char* description ) {
			setting_info_t info = practice_setting( name, label, description );
			info.m_type         = setting_type_t::integer;
			info.m_default      = 1.0;
			info.m_minimum      = 1.0;
			info.m_maximum      = static_cast< double >( bookmark_slots );

			return info;
		}

		// the slot a setting holds; the first one when it holds none.
		std::size_t slot_of( const Config& config, setting_id_t setting ) noexcept {
			if( setting == invalid_setting )
				return 1;

			const std::int32_t slot = config.integer( setting );
			if( slot < 1 || slot > static_cast< std::int32_t >( bookmark_slots ) )
				return 1;

			return static_cast< std::size_t >( slot );
		}

		// what a toast shows of a line: without the console's "[p2sr] ".
		const char* shown( const char* line ) noexcept {
			constexpr char        prefix[]{ "[p2sr] " };
			constexpr std::size_t length = sizeof( prefix ) - 1;

			return std::strncmp( line, prefix, length ) == 0 ? line + length : line;
		}

		bool normal_speed( float timescale ) noexcept {
			return timescale > 0.999f && timescale < 1.001f;
		}
	}

	// ---- settings -----------------------------------------------------------------

	// in the order Settings lists them.
	bool Practice::add_settings( Config& config ) {
		add_tool_settings( config );
		add_server_settings( config );

		const setting_id_t settings[]{ m_slot_setting, m_savestate_slot_setting, m_timescale_setting,
		                               m_noclip_row, m_timescale_row, m_ehm_slot_setting,
		                               m_ehm_serial_setting, m_guest_bookmarks_setting, m_guest_savestates_setting };

		for( const setting_id_t setting : settings ) {
			if( setting == invalid_setting )
				return false;
		}

		return true;
	}

	// the slots, and the tools' rows on the Session settings panel.
	void Practice::add_tool_settings( Config& config ) {
		m_slot_setting = find_or_add(
		    config, slot_setting( bookmark_slot_setting, "Bookmark slot", "The one your bookmark keys use." ) );

		m_savestate_slot_setting = find_or_add(
		    config, slot_setting( savestate_slot_setting, "Savestate slot", "The one your savestate keys use." ) );

		m_noclip_row = find_or_add( config,
		                            toggle_setting( noclip_row_setting, "Noclip", "Fly through walls and floors." ) );

		m_timescale_row = find_or_add(
		    config, toggle_setting( timescale_row_setting, "Timescale", "Plays at the Practice timescale." ) );

		// the speed the Timescale row and bind switch to.
		setting_info_t timescale = practice_setting( timescale_setting, "Practice timescale",
		                                             "The game's speed while Timescale is on." );
		timescale.m_type         = setting_type_t::decimal;
		timescale.m_default      = 0.5;
		timescale.m_minimum      = 0.1;
		timescale.m_maximum      = 10.0;
		m_timescale_setting      = find_or_add( config, timescale );
	}

	void Practice::add_server_settings( Config& config ) {
		// custom EHM's slot: the server has 8192 of them.
		setting_info_t slot = practice_setting( ehm_slot_setting, "Entity slot",
		                                        "The slot whose serial Set slot serial changes." );
		slot.m_type         = setting_type_t::integer;
		slot.m_maximum      = 8191.0;
		m_ehm_slot_setting  = find_or_add( config, slot );

		// and the serial it gets, 15 bits; 16384 is the one that misreads a handle.
		setting_info_t serial = practice_setting( ehm_serial_setting, "Serial",
		                                          "What the slot gets once its entity is removed. 16384 causes EHM." );
		serial.m_type         = setting_type_t::integer;
		serial.m_default      = 16384.0;
		serial.m_maximum      = 32767.0;
		m_ehm_serial_setting  = find_or_add( config, serial );

		// the host's say over its coop guest's bookmarks and savestates.
		constexpr const char* guest_description = "Your guest can load its bookmarks in your game.";

		setting_info_t guest      = toggle_setting( guest_bookmarks_setting, "Guest bookmarks", guest_description );
		guest.m_default           = 1.0;
		m_guest_bookmarks_setting = find_or_add( config, guest );

		constexpr const char* savestates_description =
		    "Your guest can save and load savestates in your slots. A load takes both of you back.";

		setting_info_t savestates  = toggle_setting( guest_savestates_setting, "Guest savestates",
		                                             savestates_description );
		savestates.m_default       = 1.0;
		m_guest_savestates_setting = find_or_add( config, savestates );
	}

	// ---- actions ------------------------------------------------------------------

	const print_fn_t Practice::action_print = member_callback< &Practice::action_say >;

	void Practice::action_say( const char* line ) {
		console_print_line( nullptr, line );

		if( m_sources.m_toast )
			m_sources.m_toast( m_sources.m_context, shown( line ) );
	}

	bool Practice::action( const char* name, const char* value ) {
		struct named_action_t {
			const char* m_name;
			void ( Practice::*m_run )( const char* value );
		};

		static constexpr named_action_t actions[]{
		    { "save_bookmark", &Practice::save_bookmark_action },
		    { "load_bookmark", &Practice::load_bookmark_action },
		    { "save_savestate", &Practice::save_savestate_action },
		    { "load_savestate", &Practice::load_savestate_action },
		    { "noclip", &Practice::noclip_action },
		    { "timescale", &Practice::timescale_action },
		    { "slot_serial", &Practice::slot_serial_action },
		};

		if( !name )
			return false;

		for( const named_action_t& entry : actions ) {
			if( std::strcmp( name, entry.m_name ) != 0 )
				continue;

			// a bind can run before the tools are installed, or after they failed to.
			if( m_installed )
				( this->*entry.m_run )( value );
			else
				console_print_line( nullptr, "[p2sr] the practice tools are unavailable: p2sr_status says why" );

			return true;
		}

		return false;
	}

	std::size_t Practice::chosen_slot( const char* value, setting_id_t setting ) {
		if( !value[ 0 ] )
			return slot_of( *m_sources.m_config, setting );

		std::size_t slot{ };
		if( !parse_slot( value, slot ) )
			action_say( "[p2sr] the slot is a number from 1 to 9" );

		return slot;
	}

	void Practice::save_bookmark_action( const char* value ) {
		if( const std::size_t slot = chosen_slot( value, m_slot_setting ) )
			save_bookmark( slot, action_print, this );
	}

	void Practice::load_bookmark_action( const char* value ) {
		if( const std::size_t slot = chosen_slot( value, m_slot_setting ) )
			load_bookmark( slot, action_print, this );
	}

	void Practice::save_savestate_action( const char* value ) {
		if( const std::size_t slot = chosen_slot( value, m_savestate_slot_setting ) )
			use_savestate( false, slot, action_print, this );
	}

	void Practice::load_savestate_action( const char* value ) {
		if( const std::size_t slot = chosen_slot( value, m_savestate_slot_setting ) )
			use_savestate( true, slot, action_print, this );
	}

	void Practice::noclip_action( const char* ) {
		const char* arguments[]{ "p2sr_noclip" };
		noclip( 1, arguments, action_print, this );
	}

	bool Practice::timescaled( ) const {
		float current = 1.0f;

		return m_installed && m_sources.m_cvar( m_sources.m_context, "host_timescale", current ) &&
		       !normal_speed( current );
	}

	// the speed given; else normal speed when the game runs at another, or the practice timescale.
	void Practice::timescale_action( const char* value ) {
		if( value[ 0 ] ) {
			const char* given[]{ "p2sr_timescale", value };
			timescale( 2, given, action_print, this );

			return;
		}

		float current = 1.0f;
		m_sources.m_cvar( m_sources.m_context, "host_timescale", current );

		float wanted = 1.0f;
		if( normal_speed( current ) )
			wanted = m_timescale_setting != invalid_setting ? m_sources.m_config->decimal( m_timescale_setting ) : 0.5f;

		char text[ 24 ];
		format_fixed( text, sizeof( text ), wanted, 3 );

		const char* arguments[]{ "p2sr_timescale", text };
		timescale( 2, arguments, action_print, this );
	}

	// custom EHM. the fixes own the server's entity removal, so the key asks them
	// through their command, which prints what it did; the player sees a toast.
	void Practice::slot_serial_action( const char* ) {
		if( !allowed( feature_t::custom_ehm, "custom EHM", action_print, this ) )
			return;

		const Config& config = *m_sources.m_config;
		const int     slot   = config.integer( m_ehm_slot_setting );
		const int     serial = config.integer( m_ehm_serial_setting );

		// ask the fixes for the serial.
		char command[ 48 ];
		std::snprintf( command, sizeof( command ), "p2sr_slot_serial %d %d", slot, serial );

		if( !m_sources.m_run( m_sources.m_context, command ) ) {
			action_say( "[p2sr] custom EHM: the console command couldn't run" );
			return;
		}

		// tell the player what will happen.
		char line[ 96 ];
		std::snprintf( line, sizeof( line ), "Entity slot %d gets serial %d when its entity is removed", slot, serial );

		if( m_sources.m_toast )
			m_sources.m_toast( m_sources.m_context, line );
	}
}
