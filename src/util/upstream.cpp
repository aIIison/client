#include "upstream.h"

#include "clock.h"
#include "files.h"
#include "http_body.h"
#include "json.h"
#include "text.h"

#include <algorithm>
#include <filesystem>
#include <system_error>
#include <utility>
#include <vector>

// keeping a data set up to date with its GitHub repository: asking for the latest commit, downloading and
// replacing the set, and the worker that does it.

namespace p2sr::upstream {
	namespace {
		namespace fs = std::filesystem;

		constexpr const char* api_root{ "https://api.github.com/repos/" };
		constexpr const char* raw_root{ "https://raw.githubusercontent.com/" };

		// far more than an upstream file, the commit or a tree answer needs.
		constexpr std::size_t max_body{ 4 * 1024 * 1024 };

		// when GitHub was asked last; 0 for never.
		std::int64_t last_check( const fs::path& state ) {
			std::string   text;
			json::value_t root;

			if( !read_file( state.u8string( ), text ) || !json::parse( text.data( ), text.size( ), root ) )
				return 0;

			return json::integer( root, "checked_at" );
		}

		// asks GitHub for the repository's latest commit; false with the reason.
		bool latest_commit( const options_t& options, const char* repo, commit_t& latest, std::string& problem ) {
			std::string text;
			if( !fetch( options, api_url( repo, "commits/HEAD" ), text, problem ) )
				return false;

			// the date is at commit.committer.date; whatever is missing makes the commit unreadable below.
			json::value_t        answer;
			const bool           parsed    = json::parse( text.data( ), text.size( ), answer );
			const json::value_t* details   = parsed ? json::member( answer, "commit" ) : nullptr;
			const json::value_t* committer = details ? json::member( *details, "committer" ) : nullptr;

			// GitHub's dates are UTC and say so.
			const std::string date = committer ? json::text( *committer, "date" ) : std::string{ };

			latest.m_commit       = json::text( answer, "sha" );
			latest.m_committed_at = ends_with( date, "Z" ) ? parse_utc( date ) : 0;

			if( !valid_commit( latest.m_commit ) || latest.m_committed_at <= 0 ) {
				problem = "GitHub's answer about the latest upstream commit is unreadable";
				return false;
			}

			return true;
		}

		void remove_folder( const fs::path& folder ) {
			std::error_code error_code;
			fs::remove_all( folder, error_code );
		}

		// the names of what is in a folder, listed before anything in it moves.
		std::vector< fs::path > names_in( const fs::path& folder, std::error_code& error_code ) {
			std::vector< fs::path > names;

			for( fs::directory_iterator it{ folder, error_code }, end; !error_code && it != end;
			     it.increment( error_code ) )
				names.push_back( it->path( ).filename( ) );

			return names;
		}

		// one file over another. Windows refuses that while a program has the old one open, but lets it be deleted.
		bool move_over( const fs::path& from, const fs::path& to, std::error_code& error_code ) {
			fs::rename( from, to, error_code );
			if( !error_code )
				return true;

			fs::remove( to, error_code );
			fs::rename( from, to, error_code );

			return !error_code;
		}

		// from's files into to, each over the old one of its name, and then to's others go. the manifest comes last:
		// without it a set counts as none, so half of one is never taken for whole.
		bool move_set( const fs::path& from, const fs::path& to, std::error_code& error_code ) {
			const std::vector< fs::path > names = names_in( from, error_code );
			if( error_code )
				return false;

			fs::remove( to / manifest_file, error_code );
			if( error_code )
				return false;

			// the new files.
			for( const fs::path& name : names ) {
				if( name != manifest_file && !move_over( from / name, to / name, error_code ) )
					return false;
			}

			// the old ones it doesn't have.
			const std::vector< fs::path > installed = names_in( to, error_code );
			if( error_code )
				return false;

			for( const fs::path& name : installed ) {
				if( std::find( names.begin( ), names.end( ), name ) != names.end( ) )
					continue;

				fs::remove_all( to / name, error_code );
				if( error_code )
					return false;
			}

			return move_over( from / manifest_file, to / manifest_file, error_code );
		}
	}

	// -- the manifest --

	bool valid_commit( const std::string& text ) noexcept {
		return text.size( ) == 40 && text.find_first_not_of( "0123456789abcdef" ) == std::string::npos;
	}

	bool read_manifest( const std::string& folder, const char* repo, commit_t& out ) {
		out = { };
		std::string    text;
		json::value_t  root;
		const fs::path file = fs::u8path( folder ) / manifest_file;

		if( !read_file( file.u8string( ), text ) || !json::parse( text.data( ), text.size( ), root ) )
			return false;

		// is it this repository's?
		if( json::text( root, "upstream" ) != ( repo ? repo : "" ) )
			return false;

		// a commit without its date can't be compared, so it needs both.
		commit_t read;
		read.m_commit       = json::text( root, "commit" );
		read.m_committed_at = json::integer( root, "committed_at" );

		if( !valid_commit( read.m_commit ) || read.m_committed_at <= 0 )
			return false;

		out = std::move( read );
		return true;
	}

	std::string write_manifest( const char* repo, const commit_t& commit ) {
		// a repo is owner/name and a commit 40 hex digits, so nothing here needs escaping.
		return std::string{ "{\n  \"version\": 1,\n  \"upstream\": \"" } + ( repo ? repo : "" ) +
		       "\",\n  \"commit\": \"" + commit.m_commit +
		       "\",\n  \"committed_at\": " + std::to_string( commit.m_committed_at ) + "\n}\n";
	}

	// -- downloading --

	bool cancelled( const options_t& options ) noexcept {
		return options.m_cancel && options.m_cancel->load( std::memory_order_relaxed );
	}

	bool fetch( const options_t& options, const std::string& url, std::string& body, std::string& problem ) {
		http_body_t        received{ max_body };
		os::http_request_t request{ };
		request.m_url          = url.c_str( );
		request.m_user_agent   = options.m_user_agent ? options.m_user_agent : "";
		request.m_timeout_ms   = http_timeout_ms;
		request.m_sink         = http_body_sink;
		request.m_sink_context = &received;
		request.m_cancel       = options.m_cancel;

		// tests answer for themselves.
		const os::http_response_t response = options.m_fetch ? options.m_fetch( options.m_fetch_context, request )
		                                                     : os::http_get( request );

		// the limit first: it stops the transfer, which then looks like a failed one.
		if( received.m_too_big ) {
			problem = url + ": the answer is too large";
			return false;
		}

		if( response.m_status != os::http_status_t::ok ) {
			problem = url + ": " + os::http_status_name( response.m_status ) +
			          ( response.m_code ? " " + std::to_string( response.m_code ) : std::string{ } );

			return false;
		}

		body = std::move( received.m_text );
		return true;
	}

	std::string api_url( const char* repo, const std::string& path ) {
		return std::string{ api_root } + ( repo ? repo : "" ) + "/" + path;
	}

	std::string raw_url( const char* repo, const std::string& commit, const std::string& path ) {
		return std::string{ raw_root } + ( repo ? repo : "" ) + "/" + commit + "/" + path;
	}

	bool safe_path( const std::string& path ) {
		if( path.empty( ) || path.front( ) == '/' || path.find( ".." ) != std::string::npos )
			return false;

		for( const char character : path )
			if( !letter_or_digit( character ) && std::string{ "_-./" }.find( character ) == std::string::npos )
				return false;

		return true;
	}

	// -- updating --

	bool replace_set( const std::string& target, const std::string& fresh, std::string& problem ) {
		const fs::path  to = fs::u8path( target );
		std::error_code error_code;
		fs::create_directories( to, error_code );

		if( !error_code && move_set( fs::u8path( fresh ), to, error_code ) )
			return true;

		problem = "can't replace the set in " + target + ": " + error_code.message( );
		return false;
	}

	void fail( install_t& result, const std::string& problem ) {
		++result.m_failed;

		if( result.m_problem.empty( ) )
			result.m_problem = problem;
	}

	bool update( const std::string& folder, const char* repo, convert_fn_t convert, const options_t& options,
	             result_t& result ) {
		result               = { };
		const fs::path root  = fs::u8path( folder );
		const fs::path base  = root / "base";
		const fs::path state = root / "update.json";

		// what is installed now.
		commit_t installed;
		read_manifest( base.u8string( ), repo, installed );
		result.m_commit = installed.m_commit;

		// at most once a day; a clock set back counts as due.
		const std::int64_t checked_at = last_check( state );
		if( checked_at > 0 && checked_at <= options.m_now && options.m_now - checked_at < update_interval )
			return true;

		// the attempt counts as the day's check even when it fails, so a network that's down isn't asked again
		// at every start.
		std::error_code error_code;
		fs::create_directories( root, error_code );

		if( !write_file( state.u8string( ), "{ \"checked_at\": " + std::to_string( options.m_now ) + " }\n" ) ) {
			result.m_problem = "can't write " + state.u8string( );
			return false;
		}

		result.m_checked = true;

		// is there a newer commit?
		commit_t latest;
		if( !latest_commit( options, repo, latest, result.m_problem ) )
			return false;

		if( latest.m_commit == installed.m_commit || latest.m_committed_at <= installed.m_committed_at )
			return true;

		// downloaded and converted beside base/, so a download that fails leaves base/ whole.
		const fs::path staging = root / "base.download";
		const fs::path fresh   = root / "base.new";
		remove_folder( staging );
		remove_folder( fresh );
		fs::create_directories( staging, error_code );

		const bool replaced = convert( options, latest, staging.u8string( ), fresh.u8string( ), result.m_problem ) &&
		                      replace_set( base.u8string( ), fresh.u8string( ), result.m_problem );

		// whatever happened, leave nothing half-done.
		remove_folder( staging );
		remove_folder( fresh );

		if( !replaced )
			return false;

		result.m_updated = true;
		result.m_commit  = latest.m_commit;

		return true;
	}

	// -- the worker --

	Installer::~Installer( ) {
		stop( );
	}

	bool Installer::start( install_fn_t install, update_fn_t update_fn, const char* shipped, const char* user_data,
	                       const options_t* update ) {
		if( m_thread.joinable( ) )
			return false;

		m_done.store( false, std::memory_order_relaxed );
		m_cancel.store( false, std::memory_order_relaxed );
		m_shipped       = shipped ? shipped : "";
		m_user_data     = user_data ? user_data : "";
		m_update_result = { };

		// the worker keeps its own copy of the options.
		m_update_asked = update != nullptr && update_fn != nullptr;
		if( m_update_asked ) {
			m_update              = *update;
			m_user_agent          = update->m_user_agent ? update->m_user_agent : "";
			m_update.m_user_agent = m_user_agent.c_str( );
			m_update.m_cancel     = &m_cancel;
		}

		try {
			m_thread = std::thread( &Installer::run, this, install, update_fn );
		} catch( const std::system_error& ) {
			m_result           = { };
			m_result.m_problem = "the base set couldn't be installed: no worker thread";
			m_done.store( true, std::memory_order_release );

			return false;
		}

		return true;
	}

	void Installer::run( install_fn_t install, update_fn_t update_fn ) {
		install( m_shipped.c_str( ), m_user_data.c_str( ), m_result );

		if( m_update_asked )
			update_fn( m_user_data.c_str( ), m_update, m_update_result );

		m_done.store( true, std::memory_order_release );
	}

	void Installer::stop( ) {
		m_cancel.store( true, std::memory_order_relaxed );

		if( m_thread.joinable( ) )
			m_thread.join( );
	}

	// -- p2sr_status --

	std::string Installer::status( const set_names_t& names, bool started ) const {
		return install_status( names, started ) + "\n" + update_status( names );
	}

	std::string Installer::install_status( const set_names_t& names, bool started ) const {
		const std::string line = std::string{ names.m_name } + " base: ";

		// still on its way, or it went wrong.
		if( !done( ) )
			return line + ( started ? "installing" : "not installed" );

		if( !m_result.m_problem.empty( ) )
			return line + m_result.m_problem + "; " + names.m_own + " still load";

		return line + std::to_string( m_result.m_sets ) + " " + names.m_sets + " at " + m_result.m_commit.substr( 0, 7 ) +
		       ( m_result.m_kept_newer ? " (downloaded)" : "" ) + ", " + std::to_string( m_result.m_updated ) +
		       " updated this start";
	}

	std::string Installer::update_status( const set_names_t& names ) const {
		const std::string line = std::string{ names.m_name } + " update: ";

		if( !m_update_asked )
			return line + "off";

		if( !done( ) )
			return line + "checking";

		// a failed one leaves the sets as they were.
		if( !m_update_result.m_problem.empty( ) )
			return line + "failed, the installed " + names.m_sets + " stay: " + m_update_result.m_problem;

		if( m_update_result.m_updated )
			return line + "updated to " + m_update_result.m_commit.substr( 0, 7 );

		return line + ( m_update_result.m_checked ? "up to date" : "checked within the last day" );
	}
}
