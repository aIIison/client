#include "update_check.h"

#include "events.h"
#include "leaderboard.h"
#include "settings/about_page.h"
#include "text.h"
#include "ui.h"
#include "version.h"

#include <cstdio>
#include <cstring>

namespace p2sr::update_check {
	UpdateCheck::~UpdateCheck( ) {
		remove( );
	}

	bool UpdateCheck::install( const sources_t& sources ) {
		remove( );
		m_sources   = sources;
		m_user_data = sources.m_user_data ? sources.m_user_data : "";
		m_version   = sources.m_version ? sources.m_version : "";
		m_done      = false;
		m_shown     = { };
		m_ready.store( false, std::memory_order_relaxed );

		Config* config = sources.m_config;
		if( !config )
			return false;

		// the three Updates rows, all on by default. pre-releases count
		// until the first full release is out (#1028).
		const setting_info_t rows[]{
		    { setting_name, "client", "Updates", "Check for updates", "Once a day, ask whether a newer P2SR Client is out and say so.", setting_type_t::toggle, 1.0, 0.0, 1.0, nullptr },
		    { prereleases_setting, "client", "Updates", "Include pre-releases",
		      "Test versions that come out before a full release count as updates too. Turn it off to wait for full releases.", setting_type_t::toggle, 1.0, 0.0, 1.0, nullptr },
		    { install_setting, "client", "Updates", "Install updates automatically",
		      "Download a newer version in the background and install it the next time you start the game. When it is off, you're only told a new version is out.", setting_type_t::toggle, 1.0,
		      0.0, 1.0, nullptr },
		};
		setting_id_t ids[ 3 ]{ };
		for( std::size_t index = 0; index < 3; ++index ) {
			ids[ index ] = config->find( rows[ index ].m_name );
			if( ids[ index ] == invalid_setting )
				ids[ index ] = config->add( rows[ index ] );
			if( ids[ index ] == invalid_setting )
				return false;
		}
		const setting_id_t setting = ids[ 0 ];
		m_prereleases              = config->toggle( ids[ 1 ] );
		m_install                  = config->toggle( ids[ 2 ] ) && sources.m_client_folder && sources.m_package;
		m_client_folder            = sources.m_client_folder ? sources.m_client_folder : "";

		// the stub address and its key only count in a scripted test, and
		// its assets only from 127.0.0.1.
		m_url = releases_url;
		m_test_origin.clear( );
		m_has_test_key = false;
		if( sources.m_test_mode ) {
			setting_info_t test{ };
			test.m_owner        = "client";
			test.m_section      = "Updates";
			test.m_type         = setting_type_t::text;
			test.m_default_text = "";
			test.m_name         = test_url_setting;
			test.m_label        = "Releases address (tests)";
			test.m_description  = "Where a game test's update check reads the releases.";
			setting_id_t url    = config->find( test_url_setting );
			if( url == invalid_setting )
				url = config->add( test );
			if( url != invalid_setting && config->text( url )[ 0 ] ) {
				m_url         = config->text( url );
				m_test_origin = test_origin( m_url );
			}
			test.m_name        = test_key_setting;
			test.m_label       = "Release key (tests)";
			test.m_description = "The public key a game test's package is signed with.";
			setting_id_t key   = config->find( test_key_setting );
			if( key == invalid_setting )
				key = config->add( test );
			const char* hex = key != invalid_setting ? config->text( key ) : "";
			m_has_test_key  = parse_hex( hex, std::strlen( hex ), m_test_key.data( ), m_test_key.size( ) );
		}

		m_enabled = config->toggle( setting );
		if( !m_enabled || is_dev_build( m_version.c_str( ) ) ) {
			m_done = true;
			show_about( );
			return true;
		}

		if( !sources.m_leaderboard || !sources.m_events || !sources.m_events->add_listener< frame_event_t >( &on_frame, this ) )
			return false;
		m_listening = true;
		if( !sources.m_leaderboard->run_task( &work, this ) ) {
			sources.m_events->remove_listener< frame_event_t >( &on_frame, this );
			m_listening = false;
			return false;
		}
		show_about( );

		return true;
	}

	void UpdateCheck::remove( ) {
		if( m_listening && m_sources.m_events )
			m_sources.m_events->remove_listener< frame_event_t >( &on_frame, this );
		m_listening = false;
	}

	std::string UpdateCheck::about_line( const check_result_t& result, bool enabled ) {
		if( !enabled )
			return "Update check is off.";

		switch( result.m_state ) {
		case update_state_t::dev:
			return "A development build doesn't check for updates.";
		case update_state_t::current:
			return result.m_updated ? "Updated to this version. It is the latest." : "This is the latest version.";
		case update_state_t::newer:
			if( !result.m_install_problem.empty( ) )
				return "Version " + result.m_latest + " is out, but it can't install itself: " + result.m_install_problem + ". Get it from its release page.";
			return "Version " + result.m_latest + " is out.";
		case update_state_t::staged:
			if( !result.m_apply_problem.empty( ) )
				return "Version " + result.m_latest + " couldn't be installed: " + result.m_apply_problem + ". It tries again the next time you start.";
			return "Version " + result.m_latest + " is downloaded: it installs the next time you start.";
		case update_state_t::unreachable:
			return "The check couldn't reach the releases. It tries again tomorrow.";
		default:
			return { };
		}
	}

	// the leaderboard's worker.
	void UpdateCheck::work( void* context, const std::atomic_bool& cancel ) {
		auto&           self = *static_cast< UpdateCheck* >( context );
		check_options_t options;
		options.m_url           = self.m_url.c_str( );
		options.m_user_agent    = user_agent( );
		options.m_current       = self.m_version.c_str( );
		options.m_now           = self.m_sources.m_now;
		options.m_fetch         = self.m_sources.m_fetch;
		options.m_fetch_context = self.m_sources.m_fetch_context;
		options.m_cancel        = &cancel;
		options.m_prereleases   = self.m_prereleases;
		options.m_install       = self.m_install;
		options.m_client_folder = self.m_client_folder.c_str( );
		options.m_package       = self.m_sources.m_package;
		options.m_test_origin   = self.m_test_origin.c_str( );
		options.m_test_key      = self.m_has_test_key ? self.m_test_key.data( ) : nullptr;
		check_result_t result;
		if( !check( self.m_user_data.c_str( ), options, result ) && result.m_problem.empty( ) )
			result.m_problem = "update_check.json can't be written";
		{
			const std::lock_guard lock{ self.m_mutex };
			self.m_result = std::move( result );
		}
		self.m_ready.store( true, std::memory_order_release );
	}

	void UpdateCheck::on_frame( void* context, const frame_event_t& ) {
		auto& self = *static_cast< UpdateCheck* >( context );
		if( self.m_ready.load( std::memory_order_acquire ) )
			self.deliver( );
	}

	void UpdateCheck::deliver( ) {
		{
			const std::lock_guard lock{ m_mutex };
			m_shown = m_result;
		}
		m_done = true;
		// the answer is in: nothing of the check runs per frame any more.
		remove( );
		show_about( );

		char line[ 384 ];
		std::snprintf( line, sizeof( line ), "[p2sr] update check: %s%s%s", about_line( m_shown, true ).c_str( ), m_shown.m_problem.empty( ) ? "" : " ",
		               m_shown.m_problem.c_str( ) );
		if( m_sources.m_log )
			m_sources.m_log( nullptr, line );

		// one toast: the boot's outcome at this start comes first, then a
		// download that just finished, then a newer release.
		char toast[ 160 ];
		if( m_shown.m_updated )
			std::snprintf( toast, sizeof( toast ), "Updated to version %s.", m_version.c_str( ) );
		else if( !m_shown.m_apply_problem.empty( ) )
			std::snprintf( toast, sizeof( toast ), "Update %s couldn't be installed. Settings > About says why.", m_shown.m_latest.c_str( ) );
		else if( m_shown.m_staged_now )
			std::snprintf( toast, sizeof( toast ), "Update %s downloaded: it installs the next time you start.", m_shown.m_latest.c_str( ) );
		else if( m_shown.m_notify )
			std::snprintf( toast, sizeof( toast ), "Version %s is out. Settings > About links to it.", m_shown.m_latest.c_str( ) );
		else
			return;

		if( m_sources.m_ui )
			m_sources.m_ui->toast( toast, toast_t::info );
		std::snprintf( line, sizeof( line ), "[p2sr] update check: toast: %s", toast );
		if( m_sources.m_log )
			m_sources.m_log( nullptr, line );
	}

	void UpdateCheck::show_about( ) {
		if( !m_sources.m_about )
			return;

		// a development build is done at once with m_shown's dev state.
		const std::string line = m_enabled && !m_done ? std::string{ "Checking for updates." } : about_line( m_shown, m_enabled );
		m_sources.m_about->set_update( line.c_str( ), m_done && m_shown.m_state == update_state_t::newer ? m_shown.m_page.c_str( ) : "" );
	}
}
