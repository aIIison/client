#include "boot_film.h"

#include "boot_log.h"
#include "boot_update.h"
#include "config_file.h"
#include "files.h"
#include "loading/startup_film.h"
#include "splash.h"
#include "text.h"
#include "update_check/semver.h"
#include "version.h"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <functional>
#include <future>

namespace p2sr::boot {
	namespace {
		using update_check::check_options_t;
		using update_check::release_t;

		// every start waits for the answer, so not for long.
		constexpr std::chrono::milliseconds answer_time{ 1000 };

		// after that the player gets the version that is here.
		constexpr std::chrono::seconds download_time{ 30 };

		// how often the film is told again what it says: it may have no window yet.
		constexpr std::chrono::milliseconds look_time{ 50 };

		std::string read_settings( const std::string& data_folder ) {
			std::string settings;
			read_file( data_folder + "/" + settings_file_name, settings );

			return settings;
		}

		// downloads, checks and unpacks it, while the film says so.
		bool stage( const release_t& release, const check_options_t& options, std::atomic_bool& cancel,
		            std::string& problem ) {
			bool                cancelled = false;
			std::future< bool > staged    = std::async( std::launch::async, &update_check::stage_release,
			                                            std::cref( options ), std::cref( release ), std::ref( problem ),
			                                            std::ref( cancelled ) );

			const std::string line = "Updating to version " + release.m_version + "\xE2\x80\xA6";
			const auto        end  = std::chrono::steady_clock::now( ) + download_time;
			bool              said = false;

			while( staged.wait_for( look_time ) != std::future_status::ready ) {
				said = said || os::say_on_splash( line );

				if( std::chrono::steady_clock::now( ) > end )
					cancel = true;
			}

			const bool whole = staged.get( );
			if( cancelled )
				problem = "the download takes too long";

			return whole;
		}

		// the update this start can still have: newer than this version, and not one that has just failed to go in.
		bool wanted( const std::string& client_folder, const release_t& release ) {
			std::string waiting;
			const bool  tried = staged_version( client_folder, waiting ) && waiting == release.m_version;

			return !tried && update_check::newer_version( release.m_version.c_str( ), p2sr::version( ) );
		}
	}

	// a restart brought one along, or an update went in behind it. without a data folder the client doesn't start, and
	// nobody would end the film.
	bool film_starts( const folders_t& folders, bool test_mode ) {
		if( folders.m_data.empty( ) || os::splash_plays( ) || !startup_film::plays( test_mode ) )
			return false;

		return os::splash_installed( folders.m_client );
	}

	bool start_film( const folders_t& folders, bool test_mode, bool asks ) {
		if( !film_starts( folders, test_mode ) )
			return false;

		// without the files the volume is at its default.
		std::string game_config;
		read_file( folders.m_game + "/portal2/cfg/config.cfg", game_config );

		const std::string           settings = read_settings( folders.m_data );
		const std::int32_t          volume   = startup_film::read_volume( settings, game_config );
		const os::splash_question_t question{ folders.m_game, startup_film::read_menu_volume( settings, game_config ) };
		if( !os::start_splash( folders.m_client, folders.m_data, volume, { }, asks ? &question : nullptr ) )
			return false;

		write_log( "[p2sr] the startup film plays%s", asks ? " and asks about instant savestates" : "" );
		return true;
	}

	bool install_staged( const std::string& client_folder, const update_check::package_kind_t& package,
	                     std::string& version ) {
		std::string   problem;
		const apply_t update = apply_update( client_folder, p2sr::version( ), package.m_boot, package.m_core, version,
		                                     problem );
		if( update == apply_t::failed )
			write_log( "[p2sr] update %s couldn't be installed, the old files are back: %s", version.c_str( ),
			           problem.c_str( ) );

		if( update != apply_t::applied )
			return false;

		write_log( "[p2sr] update %s installed; starting it", version.c_str( ) );
		return true;
	}

	// -- behind the film --

	FilmUpdate::FilmUpdate( const folders_t& folders, const update_check::package_kind_t& package, bool test_mode,
	                        bool film )
	    : m_folders( folders ), m_package( package ) {
		if( !film )
			return;

		m_choices = update_check::read_choices( read_settings( m_folders.m_data ) );
		if( update_check::dev_build( p2sr::version( ) ) || !m_choices.m_check || !m_choices.m_install )
			return;

		// what the core's check asks for, too.
		m_options.m_user_agent    = user_agent( );
		m_options.m_current       = p2sr::version( );
		m_options.m_cancel        = &m_cancel;
		m_options.m_prereleases   = m_choices.m_prereleases;
		m_options.m_client_folder = m_folders.m_client.c_str( );
		m_options.m_package       = &m_package;

		// a scripted test has releases of its own.
		m_test_origin = update_check::test_origin( m_choices.m_test_url );
		if( test_mode && !m_test_origin.empty( ) ) {
			const std::string& hex = m_choices.m_test_key;
			const bool         key = parse_hex( hex.data( ), hex.size( ), m_test_key.data( ), m_test_key.size( ) );

			m_options.m_url         = m_choices.m_test_url.c_str( );
			m_options.m_test_origin = m_test_origin.c_str( );
			m_options.m_test_key    = key ? m_test_key.data( ) : nullptr;
		}

		// the start goes on meanwhile.
		m_deadline = std::chrono::steady_clock::now( ) + answer_time;
		m_answer   = std::async( std::launch::async, &update_check::newest_release, m_folders.m_data.c_str( ),
		                         std::cref( m_options ), std::ref( m_release ), std::ref( m_problem ) );
	}

	FilmUpdate::~FilmUpdate( ) {
		m_cancel = true;
	}

	bool FilmUpdate::install( bool film, std::string& version ) {
		// was anybody asked?
		if( !m_answer.valid( ) )
			return false;

		// nobody waits for it without a film, and not for long with one.
		if( !film || m_answer.wait_until( m_deadline ) != std::future_status::ready )
			m_cancel = true;

		const bool answered = m_answer.get( );
		if( !film )
			return false;

		if( !answered ) {
			write_log( "[p2sr] no word on updates in time: %s", m_problem.c_str( ) );
			return false;
		}

		write_log( "[p2sr] the newest version is %s", m_release.m_version.c_str( ) );
		if( !wanted( m_folders.m_client, m_release ) )
			return false;

		if( !stage( m_release, m_options, m_cancel, m_problem ) )
			write_log( "[p2sr] it doesn't go in at this start: %s", m_problem.c_str( ) );
		else if( !keeps_film( m_folders.m_client ) )
			write_log( "[p2sr] it has another startup film than the one that plays, so it goes in at the next start" );
		else if( install_staged( m_folders.m_client, m_package, version ) )
			return true;

		os::say_on_splash( { } );
		return false;
	}
}
