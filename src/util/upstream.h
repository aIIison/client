#pragma once

#include "http.h"

#include <atomic>
#include <cstdint>
#include <string>
#include <thread>

// a community data set kept in user data and updated from its GitHub upstream: the trigger sets from portal2-mtriggers,
// the viewsnap routes from srconfigs. each feature converts the upstream files its own way. <folder>/base/ holds the
// converted set and its manifest_file, <folder>/update.json the last check.
namespace p2sr::upstream {
	// an upstream commit. commits are ordered by their date, so an older shipped set never replaces a newer
	// download.
	struct commit_t {
		std::string  m_commit;           // 40 hex digits
		std::int64_t m_committed_at{ };  // the committer date, unix seconds
	};

	// the commit a base folder holds, kept next to its files.
	inline constexpr const char* manifest_file{ "upstream.json" };

	// 40 lowercase hex digits, as git names a commit.
	bool valid_commit( const std::string& text ) noexcept;

	// <folder>/manifest_file for repo; false, with out empty, when it is
	// missing, damaged or names another repo.
	bool        read_manifest( const std::string& folder, const char* repo, commit_t& out );
	std::string write_manifest( const char* repo, const commit_t& commit );

	// one GET; the same shape as os::http_get, so tests can answer instead.
	using fetch_fn_t = os::http_response_t ( * )( void* context, const os::http_request_t& request );

	// how often update goes online at most.
	inline constexpr std::int64_t update_interval{ 24 * 60 * 60 };

	struct options_t {
		fetch_fn_t              m_fetch;  // null: os::http_get
		void*                   m_fetch_context;
		const char*             m_user_agent;
		std::int64_t            m_now;     // unix seconds
		const std::atomic_bool* m_cancel;  // optional; set to give up between and during requests
	};

	bool cancelled( const options_t& options ) noexcept;

	// one GET into body; false with the reason when it didn't end in a 2xx
	// or the answer is larger than any upstream file should be.
	bool fetch( const options_t& options, const std::string& url, std::string& body, std::string& problem );

	// https://api.github.com/repos/<repo>/<path> and
	// https://raw.githubusercontent.com/<repo>/<commit>/<path>.
	std::string api_url( const char* repo, const std::string& path );
	std::string raw_url( const char* repo, const std::string& commit, const std::string& path );

	// a path from upstream the client will write under a folder of its own:
	// plain names only, so nothing lands outside it.
	bool safe_path( const std::string& path );

	// fresh's files replace the set in target, one by one: Windows refuses to rename a folder while any program has
	// something in it open, as an antivirus often does right after it was written. false with the reason: a set that
	// isn't whole has no manifest, so the next start installs the shipped one.
	bool replace_set( const std::string& target, const std::string& fresh, std::string& problem );

	// what install did.
	struct install_t {
		std::size_t m_sets{ };        // shipped map files found
		std::size_t m_updated{ };     // written into user data this time
		std::size_t m_failed{ };      // shipped files that couldn't be read or written
		std::string m_commit;         // the installed set's upstream commit
		bool        m_kept_newer{ };  // a newer online update is installed, so the shipped set was left out
		std::string m_problem;        // the first failure; empty when every set is current
	};

	// one more that failed. the first one's problem is the one told.
	void fail( install_t& result, const std::string& problem );

	// what update did.
	struct result_t {
		bool        m_checked{ };  // went online this time; false when it did within update_interval
		bool        m_updated{ };  // a newer commit was installed
		std::string m_commit;      // the upstream commit installed after the check
		std::string m_problem;     // why the check or the update failed
	};

	// a feature's half of update: latest's files fetched (staging is an empty folder for them) and converted into
	// fresh, a folder that doesn't exist yet, manifest included. false with the reason.
	using convert_fn_t = bool ( * )( const options_t& options, const commit_t& latest, const std::string& staging,
	                                 const std::string& fresh, std::string& problem );

	// at most once per update_interval, failed checks included, asks GitHub for repo's latest commit. one later than
	// <folder>/base's is converted beside it and then replaces it (replace_set); a download that fails leaves the
	// installed set as it was. blocking: call it on a worker.
	bool update( const std::string& folder, const char* repo, convert_fn_t convert, const options_t& options,
	             result_t& result );

	// what p2sr_status calls a feature's base set.
	struct set_names_t {
		const char* m_name;  // "triggers"
		const char* m_sets;  // what its files are called
		const char* m_own;   // the player's own, which a folder that can't be written leaves working
	};

	// runs a feature's install once on a worker, then its update when given
	// options, so startup never waits on disk or the network.
	class Installer {
	public:
		using install_fn_t = bool ( * )( const char* shipped, const char* user_data, install_t& result );
		using update_fn_t  = bool ( * )( const char* user_data, const options_t& options, result_t& result );

		Installer( ) = default;
		~Installer( );
		Installer( const Installer& )            = delete;
		Installer& operator=( const Installer& ) = delete;

		// false when the worker couldn't start (result( ) says why) or one
		// still runs. update is copied; null makes no network request.
		bool start( install_fn_t install, update_fn_t update_fn, const char* shipped, const char* user_data,
		            const options_t* update );

		// cancels a download and waits for the worker; the results stay. safe to call twice.
		void stop( );

		bool done( ) const noexcept {
			return m_done.load( std::memory_order_acquire );
		}

		// valid once done( ).
		const install_t& result( ) const noexcept {
			return m_result;
		}

		// valid once done( ); empty when no update was asked for.
		const result_t& update_result( ) const noexcept {
			return m_update_result;
		}

		bool update_asked( ) const noexcept {
			return m_update_asked;
		}

		// p2sr_status's two lines: what is installed, and the update. started: start( ) was called, and no stop( )
		// since.
		std::string status( const set_names_t& names, bool started ) const;

	private:
		std::string install_status( const set_names_t& names, bool started ) const;
		std::string update_status( const set_names_t& names ) const;

		// the worker: the install, then the update when one was asked for.
		void run( install_fn_t install, update_fn_t update_fn );

		std::thread      m_thread;
		std::atomic_bool m_done{ };
		std::atomic_bool m_cancel{ };
		install_t        m_result;
		result_t         m_update_result;
		options_t        m_update{ };
		bool             m_update_asked{ };

		// what the worker reads, kept here because the caller's may be gone.
		std::string m_user_agent;
		std::string m_shipped;
		std::string m_user_data;
	};
}
