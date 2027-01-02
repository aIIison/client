#include "sample_mods.h"

#include "../../tests/private_member.h"

namespace p2sr::tests {
	namespace {
		std::vector< mods::mod_status_t > mods::ModLoader::* g_listed_mods{ };
	}

	template struct private_member_t< g_listed_mods, &mods::ModLoader::m_failed >;
}

namespace p2sr::sandbox {
	namespace {
		mods::mod_status_t sample( const char* id, const char* name, const char* version, const char* author,
		                           const char* description, bool native ) {
			mods::mod_status_t mod{ };
			mod.m_id               = id;
			mod.m_name             = name;
			mod.m_version          = version;
			mod.m_author           = author;
			mod.m_description      = description;
			mod.m_native           = native;
			mod.m_enabled_at_start = true;

			return mod;
		}

		const setting_info_t sample_settings[]{
		    { "livesplit_enabled", "livesplit", nullptr, "Send times to LiveSplit",
		      "Starts, splits and stops LiveSplit with the client's challenge mode and full game times.",
		      setting_type_t::toggle, 1.0, 0.0, 0.0, nullptr },
		    { "livesplit_one", "livesplit", nullptr, "Use LiveSplit One",
		      "Waits for LiveSplit One's server connection instead of connecting to LiveSplit's TCP server.",
		      setting_type_t::toggle, 0.0, 0.0, 0.0, nullptr },
		    { "livesplit_host", "livesplit", nullptr, "Host",
		      "The computer LiveSplit runs on; for LiveSplit One, the address it connects to.", setting_type_t::text,
		      0.0, 0.0, 0.0, "localhost" },
		    { "livesplit_port", "livesplit", nullptr, "Port",
		      "LiveSplit's server port (16834 unless you changed it); LiveSplit One connects to the same port.",
		      setting_type_t::integer, 16834.0, 1.0, 65535.0, nullptr },
		    { "jump_counter_shown", "jump_counter", "Display", "Show the count",
		      "The jumps of this attempt and in total, under the timer.", setting_type_t::toggle, 1.0, 0.0, 0.0,
		      nullptr },
		    { "jump_counter_scale", "jump_counter", "Display", "Size", "How big the count is drawn.",
		      setting_type_t::decimal, 1.0, 0.5, 2.0, nullptr },
		    { "jump_counter_reset", "jump_counter", "Binds", "Reset the total", "Starts the total count from zero.",
		      setting_type_t::key, 0.0, 0.0, 0.0, nullptr },
		};
	}

	SampleMods::SampleMods( Client& client )
	    : m_config( client.config( ) ), m_loader( client.get< mods::ModLoader >( ) ),
	      m_screen( client.get< mods::ModsScreen >( ) ), m_mods( m_loader.*tests::g_listed_mods ) {
	}

	bool SampleMods::start( const std::string& view ) {
		add_sample_mods( );
		add_sample_mod_settings( );

		// switched back on since the start: the page says it loads at the next one.
		m_config.set_toggle( m_mods[ 4 ].m_switch, true );

		// Settings, which it needs, is the sandbox's to put in.
		m_screen.install( );

		if( !m_screen.problem( ).empty( ) || !m_screen.open( ) )
			return false;

		if( view.empty( ) )
			return true;

		// a mod's id as the view opens its settings.
		const std::vector< mods::mod_status_t > listed = m_loader.mods( );
		for( std::size_t index = 0; index < listed.size( ); ++index ) {
			if( view == listed[ index ].m_id )
				return m_screen.open_settings( static_cast< std::int32_t >( index ) );
		}

		return false;
	}

	// what the loader would report after a start in Run mode.
	void SampleMods::add_sample_mods( ) {
		// one of each state the page shows: active, off, failed to load.
		m_mods.push_back( sample( "livesplit", "LiveSplit", "1.0.0", "P2SR Client",
		                          "Starts, splits and stops LiveSplit or LiveSplit One with the client's times.",
		                          true ) );
		m_mods.back( ).m_loaded = m_mods.back( ).m_active = m_mods.back( ).m_first_party = true;
		m_mods.push_back( sample( "big_timer", "Big timer", "1.0.0", "P2SR Client",
		                          "A large timer over the top of the screen, drawn from the client's own HUD values.",
		                          false ) );
		m_mods.back( ).m_loaded = m_mods.back( ).m_active = true;
		m_mods.push_back( sample( "jump_counter", "Jump counter", "1.2.0", "someone",
		                          "Counts your jumps in each attempt and in total.", true ) );
		m_mods.back( ).m_loaded = m_mods.back( ).m_active = true;
		m_mods.push_back( sample( "speed_practice", "Speed practice", "0.4.1", "a runner",
		                          "Counts how often you keep your speed.", true ) );
		m_mods.back( ).m_loaded = m_mods.back( ).m_practice_only = true;
		m_mods.push_back( sample( "old_theme", "Old theme", "2.0.0", "someone else", "", false ) );
		m_mods.back( ).m_off              = "switched off in Settings";
		m_mods.back( ).m_enabled_at_start = false;
		m_mods.push_back( sample( "future_mod", "Future mod", "1.0.0", "someone", "", true ) );
		m_mods.back( ).m_error = "made for mod API 1.4; this client offers 1.0";
		m_mods.push_back( sample( "broken", "", "", "", "", false ) );
		m_mods.back( ).m_error = "mod.json: expected '}' at line 7";

		// each named mod gets its switch.
		for( mods::mod_status_t& mod : m_mods ) {
			// nameless ones are broken.
			if( !mod.m_name.empty( ) )
				mod.m_switch = mods::add_switch( m_config, mod.m_id, mod.m_name );
		}
	}

	// two of them have settings, as the loader adds them: LiveSplit its own, in one section, and Jump counter two
	// sections with a bind. the others have none, so they offer no settings button.
	void SampleMods::add_sample_mod_settings( ) {
		for( const setting_info_t& setting : sample_settings )
			m_config.add( setting );
	}
}
