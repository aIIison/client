#include "sample_mods.h"

namespace p2sr::sandbox {
	namespace {
		mods::mod_status_t sample( const char* id, const char* name, const char* version, const char* author, const char* description, bool native ) {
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
	}

	SampleMods::SampleMods( Ui& ui, Config& config, settings::SettingsScreen& settings )
	    : m_ui( ui ), m_config( config ), m_settings( settings ) {
	}

	std::vector< mods::mod_status_t > SampleMods::status( void* context ) {
		auto*                             mods = static_cast< SampleMods* >( context );
		std::vector< mods::mod_status_t > all  = mods->m_mods;
		for( mods::mod_status_t& mod : all ) {
			if( mod.m_switch != invalid_setting )
				mod.m_enabled = mods->m_config.toggle( mod.m_switch );
		}
		return all;
	}

	bool SampleMods::start( ) {
		// what the loader would report after a start in Run mode.
		m_mods.push_back( sample( "livesplit", "LiveSplit", "1.0.0", "P2SR Client", "Starts, splits and stops LiveSplit or LiveSplit One with the client's times.", true ) );
		m_mods.back( ).m_loaded = m_mods.back( ).m_active = m_mods.back( ).m_first_party = true;
		m_mods.push_back( sample( "big_timer", "Big timer", "1.0.0", "P2SR Client", "A large timer over the top of the screen, drawn from the client's own HUD values.", false ) );
		m_mods.back( ).m_loaded = m_mods.back( ).m_active = true;
		m_mods.push_back( sample( "jump_counter", "Jump counter", "1.2.0", "someone", "Counts your jumps in each attempt and in total.", true ) );
		m_mods.back( ).m_loaded = m_mods.back( ).m_active = true;
		m_mods.push_back( sample( "segment_practice", "Segment practice", "0.4.1", "a runner", "Loops a segment of a chamber.", true ) );
		m_mods.back( ).m_loaded = m_mods.back( ).m_practice_only = true;
		m_mods.push_back( sample( "old_theme", "Old theme", "2.0.0", "someone else", "", false ) );
		m_mods.back( ).m_off              = "switched off on the Mods page";
		m_mods.back( ).m_enabled_at_start = false;
		m_mods.push_back( sample( "future_mod", "Future mod", "1.0.0", "someone", "", true ) );
		m_mods.back( ).m_error = "made for mod API 1.4; this client offers 1.0";
		m_mods.push_back( sample( "broken", "", "", "", "", false ) );
		m_mods.back( ).m_error = "mod.json: expected '}' at line 7";
		for( mods::mod_status_t& mod : m_mods ) {
			if( !mod.m_name.empty( ) )
				mod.m_switch = mods::add_switch( m_config, mod.m_id, mod.m_name );
		}
		// switched back on since the start: the page says it loads at the next one.
		m_config.set_toggle( m_mods[ 4 ].m_switch, true );

		mods::mods_sources_t sources{ };
		sources.m_ui       = &m_ui;
		sources.m_config   = &m_config;
		sources.m_events   = &m_events;
		sources.m_settings = &m_settings;
		sources.m_folder   = "<user data>/mods";
		sources.m_status   = &status;
		sources.m_context  = this;
		// "Quit to apply" only says what the game would do.
		sources.m_quit = []( void* context ) {
			static_cast< SampleMods* >( context )->m_ui.toast( "The game would quit now", toast_t::info );
			return true;
		};
		sources.m_quit_context = this;

		return m_screen.install( sources ) && m_screen.open( );
	}
}
