#include "update_check.h"

#include "boot_update.h"
#include "events.h"
#include "find_or_add.h"
#include "leaderboard.h"
#include "settings/about_page.h"
#include "settings/settings_screen.h"
#include "text.h"
#include "ui.h"
#include "version.h"

#include <cstdio>
#include <cstring>

namespace p2sr::update_check {
	namespace {
		// the three Updates rows, all on by default. pre-releases count
		// until the first full release is out.
		const setting_info_t setting_rows[]{
		    { UpdateCheck::setting_name, "client", "Updates", "Check for updates",
		      "At every start, ask whether a newer P2SR Client is out and say so.", setting_type_t::toggle, 1.0, 0.0,
		      1.0, nullptr },
		    { UpdateCheck::prereleases_setting, "client", "Updates", "Include pre-releases",
		      "Test versions that come out before a full release count as updates too. Turn it off to wait for full "
		      "releases.",
		      setting_type_t::toggle, 1.0, 0.0, 1.0, nullptr },
		    { UpdateCheck::install_setting, "client", "Updates", "Install updates automatically",
		      "Download a newer version in the background and install it the next time you start the game. When it is "
		      "off, you're only told a new version is out.",
		      setting_type_t::toggle, 1.0, 0.0, 1.0, nullptr },
		};

		// the Updates heading's button.
		bool pressed( void* context ) {
			return static_cast< UpdateCheck* >( context )->press_install( );
		}
	}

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
		m_has_offers = false;
		m_offers     = { };
		m_step       = dev_install_t::idle;
		m_choice.clear( );
		m_staged.clear( );
		m_dev_problem.clear( );
		m_apply_problem.clear( );

		Config* config = sources.m_config;
		if( !config )
			return false;

		setting_id_t ids[ 3 ]{ };

		for( std::size_t index = 0; index < 3; ++index ) {
			ids[ index ] = find_or_add( *config, setting_rows[ index ] );

			if( ids[ index ] == invalid_setting )
				return false;
		}

		const setting_id_t setting = ids[ 0 ];
		m_prereleases              = config->toggle( ids[ 1 ] );
		m_install                  = config->toggle( ids[ 2 ] ) && sources.m_client_folder && sources.m_package;
		m_client_folder            = sources.m_client_folder ? sources.m_client_folder : "";

		read_test_address( *config );
		m_enabled = config->toggle( setting );
		if( !m_enabled || is_dev_build( m_version.c_str( ) ) ) {
			m_done = true;
			show_about( );

			// a development build with the check on reads what it could
			// install instead: once, nothing cached or staged.
			if( !m_enabled || !sources.m_settings || m_client_folder.empty( ) || !sources.m_package )
				return true;

			m_prereleases_id = ids[ 1 ];
			m_offer_pre      = m_prereleases;
			m_watching       = config->add_listener( &on_setting, this );

			return queue( job_t::offers );
		}

		if( !queue( job_t::check ) )
			return false;

		show_about( );

		return true;
	}

	void UpdateCheck::read_test_address( Config& config ) {
		// the stub address and its key only count in a scripted test, and
		// its assets only from 127.0.0.1.
		m_url = releases_url;
		m_test_origin.clear( );
		m_has_test_key = false;

		if( !m_sources.m_test_mode )
			return;

		setting_info_t test{ };
		test.m_owner        = "client";
		test.m_section      = "Updates";
		test.m_type         = setting_type_t::text;
		test.m_default_text = "";
		test.m_name         = test_url_setting;
		test.m_label        = "Releases address (tests)";
		test.m_description  = "Where a game test's update check reads the releases.";

		const setting_id_t url = find_or_add( config, test );
		if( url != invalid_setting && config.text( url )[ 0 ] ) {
			m_url         = config.text( url );
			m_test_origin = test_origin( m_url );
		}

		test.m_name            = test_key_setting;
		test.m_label           = "Release key (tests)";
		test.m_description     = "The public key a game test's package is signed with.";
		const setting_id_t key = find_or_add( config, test );
		const char*        hex = key != invalid_setting ? config.text( key ) : "";
		m_has_test_key         = parse_hex( hex, std::strlen( hex ), m_test_key.data( ), m_test_key.size( ) );
	}

	void UpdateCheck::remove( ) {
		if( m_listening && m_sources.m_events )
			m_sources.m_events->remove_listener< frame_event_t >( &on_frame, this );

		m_listening = false;

		if( m_watching && m_sources.m_config )
			m_sources.m_config->remove_listener( &on_setting, this );

		m_watching = false;

		if( m_button && m_sources.m_settings )
			m_sources.m_settings->set_heading_button( section, "", nullptr, nullptr );

		m_button = false;
	}

	// the frame listener lives while the job runs; the worker takes it.
	bool UpdateCheck::queue( job_t job ) {
		if( m_listening || !m_sources.m_leaderboard || !m_sources.m_events ||
		    !m_sources.m_events->add_listener< frame_event_t >( &on_frame, this ) )
			return false;

		m_listening = true;
		m_job       = job;
		m_ready.store( false, std::memory_order_relaxed );

		if( !m_sources.m_leaderboard->run_task( &work, this ) ) {
			m_sources.m_events->remove_listener< frame_event_t >( &on_frame, this );
			m_listening = false;

			return false;
		}

		return true;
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
				return "Version " + result.m_latest +
				       " is out, but it can't install itself: " + result.m_install_problem +
				       ". Get it from its release page.";

			return "Version " + result.m_latest + " is out.";
		case update_state_t::staged:
			if( !result.m_apply_problem.empty( ) )
				return "Version " + result.m_latest + " couldn't be installed: " + result.m_apply_problem +
				       ". It tries again the next time you start.";

			return "Version " + result.m_latest + " is downloaded: it installs the next time you start.";
		case update_state_t::unreachable:
			return "The check couldn't reach the releases. It tries again tomorrow.";
		default:
			return { };
		}
	}

	std::string UpdateCheck::dev_line( const std::string& staged, const std::string& problem,
	                                   const std::string& apply_problem ) {
		if( !apply_problem.empty( ) )
			return "Version " + staged + " couldn't be installed: " + apply_problem +
			       ". It tries again the next time you start.";

		if( !problem.empty( ) )
			return problem + ".";

		if( !staged.empty( ) )
			return "Version " + staged + " is downloaded: it replaces this development build the next time you start.";

		return "A development build doesn't check for updates.";
	}

	std::string UpdateCheck::install_label( dev_install_t step, const std::string& version ) {
		if( version.empty( ) )
			return { };

		switch( step ) {
		case dev_install_t::idle:
			return "Install " + version;
		case dev_install_t::confirming:
			return "Confirm install " + version;
		case dev_install_t::installing:
			return "Downloading " + version;
		default:
			return { };
		}
	}

	bool UpdateCheck::press_install( ) {
		const release_t* release = m_has_offers ? offer( m_offers, m_offer_pre ) : nullptr;
		if( !release || m_step == dev_install_t::installing || release->m_version == m_staged )
			return false;

		if( m_step == dev_install_t::idle ) {
			m_step   = dev_install_t::confirming;
			m_choice = release->m_version;
			show_button( );

			if( m_sources.m_ui ) {
				const std::string toast =
				    "Version " + m_choice +
				    " replaces this development build the next time you start. Press Confirm to download it.";
				m_sources.m_ui->toast( toast.c_str( ), toast_t::info );
			}

			return true;
		}

		// confirmed: downloaded and checked like any update, on the worker.
		m_chosen = *release;
		m_dev_problem.clear( );

		if( !queue( job_t::install ) )
			return false;

		m_step = dev_install_t::installing;
		show_button( );
		show_about( );

		return true;
	}

	void UpdateCheck::on_setting( void* context, setting_id_t setting ) {
		auto& self = *static_cast< UpdateCheck* >( context );
		if( setting != self.m_prereleases_id || !self.m_sources.m_config )
			return;

		// another offer: a pending confirm doesn't carry over to it.
		self.m_offer_pre = self.m_sources.m_config->toggle( setting );

		if( self.m_step == dev_install_t::confirming )
			self.m_step = dev_install_t::idle;

		self.show_button( );
	}

	void UpdateCheck::show_button( ) {
		if( !m_sources.m_settings )
			return;

		const release_t*  release = m_has_offers ? offer( m_offers, m_offer_pre ) : nullptr;
		const std::string version = m_step != dev_install_t::idle               ? m_choice
		                            : release && release->m_version != m_staged ? release->m_version
		                                                                        : std::string{ };

		const std::string label = install_label( m_step, version );
		if( label.empty( ) && !m_button )
			return;

		m_button = !label.empty( );
		m_sources.m_settings->set_heading_button( section, label.c_str( ), m_button ? &pressed : nullptr, this );
	}

	check_options_t UpdateCheck::options( const std::atomic_bool& cancel ) const {
		check_options_t options;
		options.m_url           = m_url.c_str( );
		options.m_user_agent    = user_agent( );
		options.m_current       = m_version.c_str( );
		options.m_now           = m_sources.m_now;
		options.m_fetch         = m_sources.m_fetch;
		options.m_fetch_context = m_sources.m_fetch_context;
		options.m_cancel        = &cancel;
		options.m_prereleases   = m_prereleases;
		options.m_install       = m_install;
		options.m_client_folder = m_client_folder.c_str( );
		options.m_package       = m_sources.m_package;
		options.m_test_origin   = m_test_origin.c_str( );
		options.m_test_key      = m_has_test_key ? m_test_key.data( ) : nullptr;

		return options;
	}

	// the leaderboard's worker.
	void UpdateCheck::work( void* context, const std::atomic_bool& cancel ) {
		auto&           self    = *static_cast< UpdateCheck* >( context );
		check_options_t options = self.options( cancel );

		if( self.m_job == job_t::check ) {
			check_result_t result;

			if( !check( self.m_user_data.c_str( ), options, result ) && result.m_problem.empty( ) )
				result.m_problem = "cache/update_check.json can't be written";

			const std::lock_guard lock{ self.m_mutex };
			self.m_result = std::move( result );
		}
		else {
			// a development build: what it can install, and what the boot
			// made of a chosen one at this start; or the chosen one staged.
			dev_result_t      result;
			const std::string folder = self.m_client_folder;

			if( self.m_job == job_t::offers ) {
				std::string problem;
				result.m_read = read_offers( options, result.m_offers, problem );
				boot::update_result_t last;

				if( boot::take_update_result( folder, last ) && !last.m_applied )
					result.m_apply_problem = last.m_problem.empty( ) ? std::string{ "the files couldn't be swapped" }
					                                                 : last.m_problem;

				if( !boot::staged_version( folder, result.m_staged ) || !boot::staged_chosen( folder ) ) {
					result.m_staged.clear( );
					result.m_apply_problem.clear( );
				}
			}
			else {
				options.m_chosen      = true;
				bool        cancelled = false;
				std::string problem;

				if( stage_release( options, self.m_chosen, problem, cancelled ) )
					result.m_staged = self.m_chosen.m_version;
				else
					result.m_problem = "Version " + self.m_chosen.m_version + " couldn't be installed: " +
					                   ( cancelled ? std::string{ "the download stopped" } : problem );
			}

			const std::lock_guard lock{ self.m_mutex };
			self.m_dev = std::move( result );
		}

		self.m_ready.store( true, std::memory_order_release );
	}

	void UpdateCheck::on_frame( void* context, const frame_event_t& ) {
		auto& self = *static_cast< UpdateCheck* >( context );
		if( !self.m_ready.load( std::memory_order_acquire ) )
			return;

		if( self.m_job == job_t::check )
			self.deliver( );
		else
			self.deliver_dev( );
	}

	// a development build's answer: the offers on the heading, or how the
	// chosen install went.
	void UpdateCheck::deliver_dev( ) {
		dev_result_t result;
		{
			const std::lock_guard lock{ m_mutex };
			result = std::move( m_dev );
		}

		m_sources.m_events->remove_listener< frame_event_t >( &on_frame, this );
		m_listening = false;

		const bool installed = m_job == job_t::install;
		if( installed ) {
			m_step        = dev_install_t::idle;
			m_dev_problem = result.m_problem;

			if( !result.m_staged.empty( ) ) {
				m_staged = result.m_staged;
				m_apply_problem.clear( );
			}
		}
		else {
			m_has_offers    = result.m_read;
			m_offers        = std::move( result.m_offers );
			m_staged        = result.m_staged;
			m_apply_problem = result.m_apply_problem;
		}

		show_button( );
		show_about( );

		const std::string line = "[p2sr] update check: " + dev_line( m_staged, m_dev_problem, m_apply_problem );

		if( m_sources.m_log )
			m_sources.m_log( nullptr, line.c_str( ) );

		if( !installed || !m_sources.m_ui )
			return;

		if( m_dev_problem.empty( ) ) {
			const std::string toast = "Version " + m_staged +
			                          " downloaded: it replaces this development build the next time you start.";
			m_sources.m_ui->toast( toast.c_str( ), toast_t::success );
		}
		else {
			m_sources.m_ui->toast( ( m_dev_problem + "." ).c_str( ), toast_t::warning );
		}
	}

	void UpdateCheck::deliver( ) {
		{
			const std::lock_guard lock{ m_mutex };
			m_shown = m_result;
		}

		m_done = true;

		// the answer is in: nothing of the check runs per frame any more.
		m_sources.m_events->remove_listener< frame_event_t >( &on_frame, this );
		m_listening = false;
		show_about( );

		char line[ 384 ];
		std::snprintf( line, sizeof( line ), "[p2sr] update check: %s%s%s", about_line( m_shown, true ).c_str( ),
		               m_shown.m_problem.empty( ) ? "" : " ", m_shown.m_problem.c_str( ) );

		if( m_sources.m_log )
			m_sources.m_log( nullptr, line );

		// one toast: the boot's outcome at this start comes first, then a
		// download that just finished, then a newer release.
		char toast[ 160 ];

		if( m_shown.m_updated )
			std::snprintf( toast, sizeof( toast ), "Updated to version %s.", m_version.c_str( ) );
		else if( !m_shown.m_apply_problem.empty( ) )
			std::snprintf( toast, sizeof( toast ), "Update %s couldn't be installed. Settings > About says why.",
			               m_shown.m_latest.c_str( ) );
		else if( m_shown.m_staged_now )
			std::snprintf( toast, sizeof( toast ), "Update %s downloaded: it installs the next time you start.",
			               m_shown.m_latest.c_str( ) );
		else if( m_shown.m_notify )
			std::snprintf( toast, sizeof( toast ), "Version %s is out. Settings > About links to it.",
			               m_shown.m_latest.c_str( ) );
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
		const bool        dev  = m_enabled && m_shown.m_state == update_state_t::dev;
		const std::string line = m_enabled && !m_done ? std::string{ "Checking for updates." }
		                         : dev                ? dev_line( m_staged, m_dev_problem, m_apply_problem )
		                                              : about_line( m_shown, m_enabled );
		m_sources.m_about->set_update(
		    line.c_str( ), m_done && m_shown.m_state == update_state_t::newer ? m_shown.m_page.c_str( ) : "" );
	}
}
