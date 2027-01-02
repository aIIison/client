#include "update_check.h"

#include "boot_update.h"
#include "callback.h"
#include "client.h"
#include "clock.h"
#include "console.h"
#include "find_or_add.h"
#include "leaderboard.h"
#include "os.h"
#include "semver.h"
#include "settings/about_rows.h"
#include "settings/open_settings.h"
#include "text.h"
#include "ui.h"
#include "version.h"

#include <cstring>
#include <iterator>
#include <utility>

namespace p2sr::update_check {
	namespace {
		// a row of the Updates section.
		setting_info_t setting_row( const char* name, const char* label, const char* description, bool on ) {
			setting_info_t row{ };

			// the row's texts.
			row.m_name        = name;
			row.m_owner       = "client";
			row.m_section     = UpdateCheck::section;
			row.m_label       = label;
			row.m_description = description;
			row.m_type        = setting_type_t::toggle;

			// a toggle goes from 0 to 1.
			row.m_default = on ? 1.0 : 0.0;
			row.m_maximum = 1.0;

			return row;
		}

		// a scripted test's setting: a text, empty by default.
		setting_info_t test_row( const char* name, const char* label, const char* description ) {
			setting_info_t row = setting_row( name, label, description, false );
			row.m_type         = setting_type_t::text;
			row.m_maximum      = 0.0;
			row.m_default_text = "";

			return row;
		}

		// the package of the OS this library was built for.
		const package_kind_t& own_package( ) {
			const auto library = os::module_containing( reinterpret_cast< const void* >( &Client::core_folder ) );
			return package_for( os::module_path( library ) );
		}

		// the boot couldn't install the version at this start.
		std::string apply_failure( const std::string& version, const std::string& problem ) {
			return "Version " + version + " couldn't be installed: " + problem +
			       ". It tries again the next time you start.";
		}
	}

	UpdateCheck::UpdateCheck( )
	    : SelfAdding{ "update_check", stage_t::menus }, m_version( version( ) ),
	      m_client_folder( Client::core_folder( ) ), m_package( &own_package( ) ) {
		after< Leaderboard >( );
		after< settings::AboutRows >( );
	}

	void UpdateCheck::set_transport( fetch_fn_t fetch, void* context ) noexcept {
		m_fetch         = fetch;
		m_fetch_context = context;
	}

	// it asks at every start on the leaderboard's worker, and answers with a toast and About's line.
	void UpdateCheck::install( ) {
		reset( );

		if( !read_settings( ) || !ask( ) )
			fail( "the board worker isn't running or its setting couldn't be added" );
	}

	bool UpdateCheck::ask( ) {
		if( m_enabled && !dev_build( m_version.c_str( ) ) ) {
			if( !queue( job_t::check ) )
				return false;

			show_about( );
			return true;
		}

		// the check is off, or this is a development build: nothing is asked.
		m_done = true;
		show_about( );

		if( !m_enabled || !get< settings::OpenSettings >( ).works( ) )
			return true;

		// a development build with the check on reads what it could install instead, for the Updates heading: once,
		// nothing cached or staged.
		m_offer_pre = m_prereleases;
		m_watching  = config( ).add_listener( member_callback< &UpdateCheck::on_setting >, this );

		return queue( job_t::offers );
	}

	void UpdateCheck::reset( ) {
		m_done  = false;
		m_shown = { };
		m_ready.store( false, std::memory_order_relaxed );

		// a development build's side.
		m_has_offers = false;
		m_offers     = { };
		m_step       = dev_install_t::idle;
		m_choice.clear( );
		m_staged.clear( );
		m_dev_problem.clear( );
		m_apply_problem.clear( );
	}

	bool UpdateCheck::read_settings( ) {
		// the three Updates rows. pre-releases only count for a player who turns them on.
		const setting_info_t rows[]{
		    setting_row( check_setting, "Check for updates", "Each time the client starts.", true ),
		    setting_row( prereleases_setting, "Test versions too", "Releases that come out before a full one.", false ),
		    setting_row( install_setting, "Install by itself",
		                 "As the game starts. A slow download goes on while you play.", true ),
		};

		// add them, or find them from an earlier install.
		setting_id_t ids[ std::size( rows ) ]{ };

		for( std::size_t index = 0; index < std::size( rows ); ++index ) {
			ids[ index ] = find_or_add( config( ), rows[ index ] );
			if( ids[ index ] == invalid_setting )
				return false;
		}

		// what the player chose.
		m_enabled        = config( ).toggle( ids[ 0 ] );
		m_prereleases_id = ids[ 1 ];
		m_prereleases    = config( ).toggle( ids[ 1 ] );
		m_install        = config( ).toggle( ids[ 2 ] );

		read_test_address( );

		return true;
	}

	void UpdateCheck::read_test_address( ) {
		m_url = releases_url;
		m_test_origin.clear( );
		m_has_test_key = false;

		// the stub address and its key only count in a scripted test, and its assets only from 127.0.0.1.
		if( !client( ).test_mode( ) )
			return;

		// where the test's releases are.
		const setting_id_t url = find_or_add( config( ),
		                                      test_row( test_url_setting, "Releases address (tests)",
		                                                "Where a game test's update check reads the releases." ) );
		if( url != invalid_setting && config( ).text( url )[ 0 ] ) {
			m_url         = config( ).text( url );
			m_test_origin = test_origin( m_url );
		}

		// the key its package is signed with.
		const setting_id_t key = find_or_add( config( ),
		                                      test_row( test_key_setting, "Release key (tests)",
		                                                "The public key a game test's package is signed with." ) );
		const char*        hex = key != invalid_setting ? config( ).text( key ) : "";
		m_has_test_key         = parse_hex( hex, std::strlen( hex ), m_test_key.data( ), m_test_key.size( ) );
	}

	void UpdateCheck::remove( ) {
		stop_listening( );

		if( m_watching )
			config( ).remove_listener( member_callback< &UpdateCheck::on_setting >, this );

		m_watching = false;

		if( m_button )
			get< settings::OpenSettings >( ).screen( ).set_heading_button( section, "", nullptr, nullptr );

		m_button = false;
	}

	void UpdateCheck::stop_listening( ) {
		if( m_listening )
			events( ).remove_listener< frame_event_t >( member_callback< &UpdateCheck::on_frame >, this );

		m_listening = false;
	}

	bool UpdateCheck::queue( job_t job ) {
		if( m_listening )
			return false;

		// the frame listener lives while the job runs.
		m_listening = events( ).add_listener< frame_event_t >( member_callback< &UpdateCheck::on_frame >, this );
		if( !m_listening )
			return false;

		// the worker takes the job.
		m_job = job;
		m_ready.store( false, std::memory_order_relaxed );

		if( !get< Leaderboard >( ).run_task( member_callback< &UpdateCheck::work >, this ) ) {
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

			const std::string asks = "Version " + m_choice +
			                         " replaces this development build the next time you start. Press Confirm to "
			                         "download it.";
			ui( ).toast( asks.c_str( ), toast_t::info );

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
		if( setting != m_prereleases_id )
			return;

		// another offer: a pending confirm doesn't carry over to it.
		m_offer_pre = config( ).toggle( setting );

		if( m_step == dev_install_t::confirming )
			m_step = dev_install_t::idle;

		show_button( );
	}

	void UpdateCheck::show_button( ) {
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
		m_button = !label.empty( );

		const settings::SettingsScreen::open_fn_t press = member_callback< &UpdateCheck::press_install >;
		get< settings::OpenSettings >( ).screen( ).set_heading_button( section, label.c_str( ),
		                                                               m_button ? press : nullptr, this );
	}

	// -- the worker --

	check_options_t UpdateCheck::options( const std::atomic_bool& cancel ) const {
		check_options_t options;

		// the request.
		options.m_url           = m_url.c_str( );
		options.m_user_agent    = user_agent( );
		options.m_current       = m_version.c_str( );
		options.m_now           = unix_time( );
		options.m_fetch         = m_fetch;
		options.m_fetch_context = m_fetch_context;
		options.m_cancel        = &cancel;

		// what may be installed, and where.
		options.m_prereleases   = m_prereleases;
		options.m_install       = m_install;
		options.m_client_folder = m_client_folder.c_str( );
		options.m_package       = m_package;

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
		const bool     written = check( client( ).user_data( ).c_str( ), options, result );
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

		if( stage_release( options, m_chosen, problem, cancelled ) )
			result.m_staged = m_chosen.m_version;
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
		console_detail( "[p2sr] update check: %s\n", dev_line( m_staged, m_dev_problem, m_apply_problem ).c_str( ) );

		// a finished install gets a toast.
		if( !installed )
			return;

		if( !m_dev_problem.empty( ) ) {
			ui( ).toast( ( m_dev_problem + "." ).c_str( ), toast_t::warning );
			return;
		}

		const std::string downloaded = "Version " + m_staged +
		                               " downloaded: it replaces this development build the next time you start.";
		ui( ).toast( downloaded.c_str( ), toast_t::success );
	}

	void UpdateCheck::deliver( ) {
		{
			const std::lock_guard lock{ m_mutex };
			m_shown = m_result;
		}

		m_done = true;
		show_about( );

		// the log's line, with the problem behind it.
		std::string line = about_line( m_shown, true );
		if( !m_shown.m_problem.empty( ) )
			line += " " + m_shown.m_problem;

		console_detail( "[p2sr] update check: %s\n", line.c_str( ) );

		// and one toast.
		const std::string toast = toast_line( );
		if( toast.empty( ) )
			return;

		ui( ).toast( toast.c_str( ), toast_t::info );
		console_detail( "[p2sr] update check: toast: %s\n", toast.c_str( ) );
	}

	std::string UpdateCheck::toast_line( ) const {
		// the boot's outcome at this start comes first.
		if( m_shown.m_updated )
			return "Updated to version " + m_version + ".";

		if( !m_shown.m_apply_problem.empty( ) )
			return "Update " + m_shown.m_latest + " couldn't be installed. Settings > General says why.";

		// then a download that just finished, then a newer release.
		if( m_shown.m_staged_now )
			return "Update " + m_shown.m_latest + " downloaded: it installs the next time you start.";

		if( m_shown.m_notify )
			return "Version " + m_shown.m_latest + " is out. Settings > General links to it.";

		return { };
	}

	void UpdateCheck::show_about( ) {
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
		get< settings::AboutRows >( ).set_update( line.c_str( ), newer ? m_shown.m_page.c_str( ) : "" );
	}

	// a release that can't be read is only noted.
	std::string UpdateCheck::status( ) const {
		const std::string state = m_enabled && !m_done ? "checking" : about_line( m_shown, m_enabled );
		const std::string note  = m_shown.m_problem.empty( ) ? "" : " (" + m_shown.m_problem + ")";

		return "update check: " + state + note;
	}
}
