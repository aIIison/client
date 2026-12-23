#include "update_check.h"

#include "boot_update.h"
#include "callback.h"
#include "events.h"
#include "find_or_add.h"
#include "leaderboard.h"
#include "settings/about_page.h"
#include "settings/settings_screen.h"
#include "text.h"
#include "ui.h"
#include "version.h"

#include <cstring>
#include <iterator>
#include <utility>

namespace p2sr::update_check {
	namespace {
		// a row of the Updates section, on by default.
		setting_info_t setting_row( const char* name, const char* label, const char* description ) {
			setting_info_t row{ };

			// the row's texts.
			row.m_name        = name;
			row.m_owner       = "client";
			row.m_section     = UpdateCheck::section;
			row.m_label       = label;
			row.m_description = description;
			row.m_type        = setting_type_t::toggle;

			// on; a toggle goes from 0 to 1.
			row.m_default = 1.0;
			row.m_maximum = 1.0;

			return row;
		}

		// a scripted test's setting: a text, empty by default.
		setting_info_t test_row( const char* name, const char* label, const char* description ) {
			setting_info_t row = setting_row( name, label, description );
			row.m_type         = setting_type_t::text;
			row.m_default      = 0.0;
			row.m_maximum      = 0.0;
			row.m_default_text = "";

			return row;
		}

		const char* or_empty( const char* text ) {
			return text ? text : "";
		}

		// the boot couldn't install the version at this start.
		std::string apply_failure( const std::string& version, const std::string& problem ) {
			return "Version " + version + " couldn't be installed: " + problem +
			       ". It tries again the next time you start.";
		}
	}

	UpdateCheck::~UpdateCheck( ) {
		remove( );
	}

	bool UpdateCheck::install( const sources_t& sources ) {
		remove( );
		reset( sources );

		Config* config = sources.m_config;
		if( !config || !read_settings( *config ) )
			return false;

		// a development build, or the check is off: nothing is asked.
		if( !m_enabled || dev_build( m_version.c_str( ) ) ) {
			m_done = true;
			show_about( );

			// a development build with the check on reads what it could install instead: once, nothing cached or
			// staged.
			const bool may_install = !m_client_folder.empty( ) && sources.m_package;
			if( !m_enabled || !sources.m_settings || !may_install )
				return true;

			m_offer_pre = m_prereleases;
			m_watching  = config->add_listener( member_callback< &UpdateCheck::on_setting >, this );

			return queue( job_t::offers );
		}

		if( !queue( job_t::check ) )
			return false;

		show_about( );

		return true;
	}

	void UpdateCheck::reset( const sources_t& sources ) {
		m_sources       = sources;
		m_user_data     = or_empty( sources.m_user_data );
		m_version       = or_empty( sources.m_version );
		m_client_folder = or_empty( sources.m_client_folder );

		// no answer yet.
		m_done  = false;
		m_shown = { };
		m_ready.store( false, std::memory_order_relaxed );

		// and nothing a development build could install.
		m_has_offers = false;
		m_offers     = { };
		m_step       = dev_install_t::idle;
		m_choice.clear( );
		m_staged.clear( );
		m_dev_problem.clear( );
		m_apply_problem.clear( );
	}

	bool UpdateCheck::read_settings( Config& config ) {
		// the three Updates rows. pre-releases count unless the player turns them off.
		const setting_info_t rows[]{
		    setting_row( setting_name, "Check for updates",
		                 "At every start, ask whether a newer P2SR Client is out and say so." ),
		    setting_row( prereleases_setting, "Include pre-releases",
		                 "Test versions that come out before a full release count as updates too. Turn it off to wait "
		                 "for full releases." ),
		    setting_row( install_setting, "Install updates automatically",
		                 "Download a newer version in the background and install it the next time you start the game. "
		                 "When it is off, you're only told a new version is out." ),
		};

		// add them, or find them from an earlier install.
		setting_id_t ids[ std::size( rows ) ]{ };

		for( std::size_t index = 0; index < std::size( rows ); ++index ) {
			ids[ index ] = find_or_add( config, rows[ index ] );
			if( ids[ index ] == invalid_setting )
				return false;
		}

		// what the player chose.
		m_enabled        = config.toggle( ids[ 0 ] );
		m_prereleases_id = ids[ 1 ];
		m_prereleases    = config.toggle( ids[ 1 ] );
		m_install        = config.toggle( ids[ 2 ] ) && m_sources.m_client_folder && m_sources.m_package;

		read_test_address( config );

		return true;
	}

	void UpdateCheck::read_test_address( Config& config ) {
		m_url = releases_url;
		m_test_origin.clear( );
		m_has_test_key = false;

		// the stub address and its key only count in a scripted test, and its assets only from 127.0.0.1.
		if( !m_sources.m_test_mode )
			return;

		// where the test's releases are.
		const setting_id_t url = find_or_add( config,
		                                      test_row( test_url_setting, "Releases address (tests)",
		                                                "Where a game test's update check reads the releases." ) );
		if( url != invalid_setting && config.text( url )[ 0 ] ) {
			m_url         = config.text( url );
			m_test_origin = test_origin( m_url );
		}

		// the key its package is signed with.
		const setting_id_t key = find_or_add( config,
		                                      test_row( test_key_setting, "Release key (tests)",
		                                                "The public key a game test's package is signed with." ) );
		const char*        hex = key != invalid_setting ? config.text( key ) : "";
		m_has_test_key         = parse_hex( hex, std::strlen( hex ), m_test_key.data( ), m_test_key.size( ) );
	}

	void UpdateCheck::remove( ) {
		stop_listening( );

		if( m_watching && m_sources.m_config )
			m_sources.m_config->remove_listener( member_callback< &UpdateCheck::on_setting >, this );

		m_watching = false;

		if( m_button && m_sources.m_settings )
			m_sources.m_settings->set_heading_button( section, "", nullptr, nullptr );

		m_button = false;
	}

	void UpdateCheck::stop_listening( ) {
		if( m_listening && m_sources.m_events )
			m_sources.m_events->remove_listener< frame_event_t >( member_callback< &UpdateCheck::on_frame >, this );

		m_listening = false;
	}

	bool UpdateCheck::queue( job_t job ) {
		if( m_listening || !m_sources.m_leaderboard || !m_sources.m_events )
			return false;

		// the frame listener lives while the job runs.
		m_listening = m_sources.m_events->add_listener< frame_event_t >( member_callback< &UpdateCheck::on_frame >,
		                                                                 this );
		if( !m_listening )
			return false;

		// the worker takes the job.
		m_job = job;
		m_ready.store( false, std::memory_order_relaxed );

		if( !m_sources.m_leaderboard->run_task( member_callback< &UpdateCheck::work >, this ) ) {
			stop_listening( );
			return false;
		}

		return true;
	}

	// -- what the player reads --

	std::string UpdateCheck::about_line( const check_result_t& result, bool enabled ) {
		// the player's own choice.
		if( !enabled )
			return "Update check is off.";

		// what the last check found.
		switch( result.m_state ) {
		case update_state_t::dev:
			return "A development build doesn't check for updates.";
		case update_state_t::current:
			return result.m_updated ? "Updated to this version. It is the latest." : "This is the latest version.";
		case update_state_t::newer:
			// why it doesn't install itself.
			if( !result.m_install_problem.empty( ) )
				return "Version " + result.m_latest +
				       " is out, but it can't install itself: " + result.m_install_problem +
				       ". Get it from its release page.";

			return "Version " + result.m_latest + " is out.";
		case update_state_t::staged:
			// the boot tried it once.
			if( !result.m_apply_problem.empty( ) )
				return apply_failure( result.m_latest, result.m_apply_problem );

			return "Version " + result.m_latest + " is downloaded: it installs the next time you start.";
		case update_state_t::unreachable:
			return "The check couldn't reach the releases. It tries again at the next start.";
		default:
			return { };
		}
	}

	std::string UpdateCheck::dev_line( const std::string& staged, const std::string& problem,
	                                   const std::string& apply_problem ) {
		if( !apply_problem.empty( ) )
			return apply_failure( staged, apply_problem );

		if( !problem.empty( ) )
			return problem + ".";

		if( !staged.empty( ) )
			return "Version " + staged + " is downloaded: it replaces this development build the next time you start.";

		return "A development build doesn't check for updates.";
	}

	std::string UpdateCheck::install_label( dev_install_t step, const std::string& version ) {
		// nothing on offer.
		if( version.empty( ) )
			return { };

		// what a press does, or what is going on.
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

	// -- a development build's install button --

	const release_t* UpdateCheck::current_offer( ) const {
		return m_has_offers ? offer( m_offers, m_offer_pre ) : nullptr;
	}

	bool UpdateCheck::press_install( ) {
		const release_t* release = current_offer( );
		if( !release || m_step == dev_install_t::installing || release->m_version == m_staged )
			return false;

		// the first press asks.
		if( m_step == dev_install_t::idle ) {
			m_step   = dev_install_t::confirming;
			m_choice = release->m_version;
			show_button( );
			show_toast( "Version " + m_choice +
			                " replaces this development build the next time you start. Press Confirm to download it.",
			            toast_t::info );

			return true;
		}

		// confirmed: downloaded and checked like any update, on the worker.
		m_chosen = *release;
		m_dev_problem.clear( );

		if( !queue( job_t::install ) )
			return false;

		// the worker is on it.
		m_step = dev_install_t::installing;
		show_button( );
		show_about( );

		return true;
	}

	void UpdateCheck::on_setting( setting_id_t setting ) {
		if( setting != m_prereleases_id || !m_sources.m_config )
			return;

		// another offer: a pending confirm doesn't carry over to it.
		m_offer_pre = m_sources.m_config->toggle( setting );

		if( m_step == dev_install_t::confirming )
			m_step = dev_install_t::idle;

		show_button( );
	}

	void UpdateCheck::show_button( ) {
		if( !m_sources.m_settings )
			return;

		// the version being installed, else the one on offer unless it is already waiting.
		const release_t* release = current_offer( );
		std::string      version;

		if( m_step != dev_install_t::idle )
			version = m_choice;
		else if( release && release->m_version != m_staged )
			version = release->m_version;

		const std::string label = install_label( m_step, version );
		if( label.empty( ) && !m_button )
			return;

		// no label takes the button away.
		m_button                                        = !label.empty( );
		const settings::SettingsScreen::open_fn_t press = member_callback< &UpdateCheck::press_install >;
		m_sources.m_settings->set_heading_button( section, label.c_str( ), m_button ? press : nullptr, this );
	}

	// -- the worker --

	check_options_t UpdateCheck::options( const std::atomic_bool& cancel ) const {
		check_options_t options;

		// the request.
		options.m_url           = m_url.c_str( );
		options.m_user_agent    = user_agent( );
		options.m_current       = m_version.c_str( );
		options.m_now           = m_sources.m_now;
		options.m_fetch         = m_sources.m_fetch;
		options.m_fetch_context = m_sources.m_fetch_context;
		options.m_cancel        = &cancel;

		// what may be installed, and where.
		options.m_prereleases   = m_prereleases;
		options.m_install       = m_install;
		options.m_client_folder = m_client_folder.c_str( );
		options.m_package       = m_sources.m_package;

		// a scripted test's own.
		options.m_test_origin = m_test_origin.c_str( );
		options.m_test_key    = m_has_test_key ? m_test_key.data( ) : nullptr;

		return options;
	}

	void UpdateCheck::work( const std::atomic_bool& cancel ) {
		const check_options_t asked = options( cancel );

		// what was queued.
		switch( m_job ) {
		case job_t::check:
			work_check( asked );
			break;
		case job_t::offers:
			work_offers( asked );
			break;
		case job_t::install:
			work_install( asked );
			break;
		}

		// the frame listener takes the answer.
		m_ready.store( true, std::memory_order_release );
	}

	void UpdateCheck::work_check( const check_options_t& options ) {
		check_result_t result;
		const bool     written = check( m_user_data.c_str( ), options, result );
		if( !written && result.m_problem.empty( ) )
			result.m_problem = "cache/update_check.json can't be written";

		const std::lock_guard lock{ m_mutex };
		m_result = std::move( result );
	}

	void UpdateCheck::work_offers( const check_options_t& options ) {
		dev_result_t result;
		std::string  problem;
		result.m_read = read_offers( options, result.m_offers, problem );

		// what the boot made of a chosen one at this start.
		boot::update_result_t last;
		if( boot::take_update_result( m_client_folder, last ) && !last.m_applied )
			result.m_apply_problem = boot_problem( last );

		// only the player's own choice is shown as waiting.
		if( !boot::staged_version( m_client_folder, result.m_staged ) || !boot::staged_chosen( m_client_folder ) ) {
			result.m_staged.clear( );
			result.m_apply_problem.clear( );
		}

		const std::lock_guard lock{ m_mutex };
		m_dev = std::move( result );
	}

	void UpdateCheck::work_install( check_options_t options ) {
		// the boot installs it over a development build.
		options.m_chosen = true;

		dev_result_t result;
		std::string  problem;
		bool         cancelled = false;

		if( stage_release( options, m_chosen, problem, cancelled ) ) {
			result.m_staged = m_chosen.m_version;
		}
		else {
			const std::string reason = cancelled ? "the download stopped" : problem;
			result.m_problem         = "Version " + m_chosen.m_version + " couldn't be installed: " + reason;
		}

		// how it went.
		const std::lock_guard lock{ m_mutex };
		m_dev = std::move( result );
	}

	// -- the answer, on the game thread --

	void UpdateCheck::on_frame( const frame_event_t& ) {
		if( !m_ready.load( std::memory_order_acquire ) )
			return;

		// nothing of the check runs per frame any more.
		stop_listening( );

		if( m_job == job_t::check )
			deliver( );
		else
			deliver_dev( );
	}

	void UpdateCheck::deliver_dev( ) {
		dev_result_t result;

		{
			const std::lock_guard lock{ m_mutex };
			result = std::move( m_dev );
		}

		const bool installed = m_job == job_t::install;
		if( installed ) {
			// how the chosen install went.
			m_step        = dev_install_t::idle;
			m_dev_problem = result.m_problem;

			if( !result.m_staged.empty( ) ) {
				m_staged = result.m_staged;
				m_apply_problem.clear( );
			}
		}
		else {
			// what there is to install.
			m_has_offers    = result.m_read;
			m_offers        = std::move( result.m_offers );
			m_staged        = result.m_staged;
			m_apply_problem = result.m_apply_problem;
		}

		// say so.
		show_button( );
		show_about( );
		log( "[p2sr] update check: " + dev_line( m_staged, m_dev_problem, m_apply_problem ) );

		// a finished install gets a toast.
		if( !installed )
			return;

		if( m_dev_problem.empty( ) )
			show_toast( "Version " + m_staged +
			                " downloaded: it replaces this development build the next time you start.",
			            toast_t::success );
		else
			show_toast( m_dev_problem + ".", toast_t::warning );
	}

	void UpdateCheck::deliver( ) {
		{
			const std::lock_guard lock{ m_mutex };
			m_shown = m_result;
		}

		m_done = true;
		show_about( );

		// the log's line, with the problem behind it.
		std::string line = "[p2sr] update check: " + about_line( m_shown, true );
		if( !m_shown.m_problem.empty( ) )
			line += " " + m_shown.m_problem;

		log( line );

		// and one toast.
		const std::string toast = toast_line( );
		if( toast.empty( ) )
			return;

		show_toast( toast, toast_t::info );
		log( "[p2sr] update check: toast: " + toast );
	}

	std::string UpdateCheck::toast_line( ) const {
		// the boot's outcome at this start comes first.
		if( m_shown.m_updated )
			return "Updated to version " + m_version + ".";

		if( !m_shown.m_apply_problem.empty( ) )
			return "Update " + m_shown.m_latest + " couldn't be installed. Settings > About says why.";

		// then a download that just finished, then a newer release.
		if( m_shown.m_staged_now )
			return "Update " + m_shown.m_latest + " downloaded: it installs the next time you start.";

		if( m_shown.m_notify )
			return "Version " + m_shown.m_latest + " is out. Settings > About links to it.";

		return { };
	}

	void UpdateCheck::log( const std::string& line ) const {
		if( m_sources.m_log )
			m_sources.m_log( nullptr, line.c_str( ) );
	}

	void UpdateCheck::show_toast( const std::string& text, toast_t kind ) const {
		if( m_sources.m_ui )
			m_sources.m_ui->toast( text.c_str( ), kind );
	}

	void UpdateCheck::show_about( ) {
		if( !m_sources.m_about )
			return;

		// a development build is done at once with m_shown's dev state.
		std::string line;

		if( m_enabled && !m_done )
			line = "Checking for updates.";
		else if( m_enabled && m_shown.m_state == update_state_t::dev )
			line = dev_line( m_staged, m_dev_problem, m_apply_problem );
		else
			line = about_line( m_shown, m_enabled );

		// a newer version comes with a button to its page.
		const bool newer = m_done && m_shown.m_state == update_state_t::newer;
		m_sources.m_about->set_update( line.c_str( ), newer ? m_shown.m_page.c_str( ) : "" );
	}
}
