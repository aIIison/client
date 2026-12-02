#include "update_check.h"

#include "events.h"
#include "leaderboard.h"
#include "settings/about_page.h"
#include "ui.h"
#include "version.h"

#include <cstdio>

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

		setting_id_t setting = config->find( setting_name );
		if( setting == invalid_setting )
			setting = config->add( { setting_name, "client", "Updates", "Check for updates",
			                         "Once a day, ask whether a newer P2SR Client is out and say so. Nothing is downloaded or installed.", setting_type_t::toggle, 1.0, 0.0,
			                         1.0, nullptr } );
		if( setting == invalid_setting )
			return false;

		// the stub address only counts in a scripted test.
		m_url = releases_url;
		if( sources.m_test_mode ) {
			setting_info_t test{ };
			test.m_name         = test_url_setting;
			test.m_owner        = "client";
			test.m_section      = "Updates";
			test.m_label        = "Releases address (tests)";
			test.m_description  = "Where a game test's update check reads the latest release.";
			test.m_type         = setting_type_t::text;
			test.m_default_text = "";
			setting_id_t url    = config->find( test_url_setting );
			if( url == invalid_setting )
				url = config->add( test );
			if( url != invalid_setting && config->text( url )[ 0 ] )
				m_url = config->text( url );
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
			return "This is the latest version.";
		case update_state_t::newer:
			return "Version " + result.m_latest + " is out.";
		case update_state_t::unreachable:
			return "The check couldn't reach the releases. It tries again tomorrow.";
		default:
			return { };
		}
	}

	// the leaderboard's worker.
	void UpdateCheck::work( void* context, const std::atomic_bool& cancel ) {
		auto&                 self = *static_cast< UpdateCheck* >( context );
		const check_options_t options{ self.m_url.c_str( ), user_agent( ), self.m_version.c_str( ), self.m_sources.m_now, self.m_sources.m_fetch, self.m_sources.m_fetch_context, &cancel };
		check_result_t        result;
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

		char line[ 256 ];
		std::snprintf( line, sizeof( line ), "[p2sr] update check: %s%s%s", about_line( m_shown, true ).c_str( ), m_shown.m_problem.empty( ) ? "" : " ",
		               m_shown.m_problem.c_str( ) );
		if( m_sources.m_log )
			m_sources.m_log( nullptr, line );
		if( !m_shown.m_notify )
			return;

		char toast[ 128 ];
		std::snprintf( toast, sizeof( toast ), "Version %s is out. Settings > About links to it.", m_shown.m_latest.c_str( ) );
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
