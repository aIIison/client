#pragma once

#include "config.h"
#include "http.h"
#include "semver.h"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <string>

namespace p2sr {
	class Events;
	class Leaderboard;
	class Ui;
	struct frame_event_t;

	namespace settings {
		class AboutPage;
	}
}

// the update check (#385) and automatic updates (#1028): at most once a day,
// on the leaderboard's network worker, the client reads the releases and
// picks the newest (pre-releases too when the player allows them). When it is
// newer than the client and signed, and the player lets updates install
// themselves, the worker downloads this OS's package, checks it and unpacks
// it into <client>/update/staged; the boot binary swaps it in at the next
// start (boot/boot_update.h). Otherwise it says a newer one exists: one quiet
// toast per version, and a line with a button to the release page in
// Settings > About. The answer is kept in <user data>/update_check.json, so
// it also shows offline.
namespace p2sr::update_check {
	// where the releases are read: GitHub's API for the repo, newest first.
	// the one place to change when releases move to a public endpoint; each
	// release must carry "tag_name" (v1.2.3), "html_url" (the page the button
	// opens), "draft", "prerelease" and "assets" (name, browser_download_url).
	inline constexpr const char* releases_url{ "https://api.github.com/repos/aIIison/client/releases?per_page=20" };

	// the only place a package is downloaded from: the repo's release assets
	// (os::http_get follows GitHub's redirect to its asset host).
	inline constexpr const char* assets_prefix{ "https://github.com/aIIison/client/releases/download/" };

	// how often the check goes online at most.
	inline constexpr std::int64_t check_interval{ 24 * 60 * 60 };

	// a release's checksums, and their signature: the release key's Ed25519
	// signature (demos/demo_signature.h) over signature_prefix followed by
	// the checksums file's SHA-256 as 64 lowercase hex digits, stored as 128
	// hex digits. The prefix keeps an update signature and a demo signature
	// from ever passing for each other.
	inline constexpr const char* sums_name{ "SHA256SUMS.txt" };
	inline constexpr const char* signature_name{ "SHA256SUMS.txt.sig" };
	inline constexpr const char* signature_prefix{ "p2sr-update-v1 " };

	// the largest package the client downloads; a release package is ~10 MB.
	inline constexpr std::size_t max_package{ 128 * 1024 * 1024 };

	// one OS's release package: p2sr-client-<version>-<platform><extension>.
	struct package_kind_t {
		const char* m_platform;
		const char* m_extension;
		const char* m_boot;  // the boot binary and the core it must hold
		const char* m_core;
	};

	inline constexpr package_kind_t windows_package{ "win32", ".zip", "p2sr.exe", "p2sr_core.dll" };
	inline constexpr package_kind_t linux_package{ "linux-x86", ".tar.gz", "p2sr", "p2sr_core.so" };

	// the package for the OS whose core library is at core_path.
	const package_kind_t& package_for( const std::string& core_path ) noexcept;

	// the package's file name for version.
	std::string package_name( const package_kind_t& package, const std::string& version );

	// ---- the check ----------------------------------------------------------

	enum class update_state_t : std::uint8_t {
		dev,          // a development build: no check
		current,      // the latest release is this version or older
		newer,        // m_latest is newer than this version
		staged,       // m_latest is downloaded and installs at the next start
		unreachable,  // the releases couldn't be read and nothing newer is known
	};

	// one GET; the same shape as os::http_get, so tests can answer instead.
	using fetch_fn_t = os::http_response_t ( * )( void* context, const os::http_request_t& request );

	struct check_options_t {
		const char*             m_url{ };         // releases_url, or a test's stub
		const char*             m_user_agent{ };  // P2SR-Client/<version>; nothing else about the player is sent
		const char*             m_current{ };     // this client's version
		std::int64_t            m_now{ };         // unix seconds
		fetch_fn_t              m_fetch{ };       // null: os::http_get
		void*                   m_fetch_context{ };
		const std::atomic_bool* m_cancel{ };         // optional
		bool                    m_prereleases{ };    // pre-releases count as the newest
		bool                    m_install{ };        // download and stage a newer signed release
		const char*             m_client_folder{ };  // where update/ is staged; null: never installs
		const package_kind_t*   m_package{ };        // this OS's package; null: never installs
		const char*             m_test_origin{ };    // a test stub's http://127.0.0.1:<port>/ its assets may come from; null outside tests
		const std::uint8_t*     m_test_key{ };       // a test's 32-byte public key, trusted besides the release key; null outside tests
	};

	struct check_result_t {
		update_state_t m_state{ update_state_t::dev };
		bool           m_checked{ };       // went online this time; false within check_interval of the last check
		bool           m_notify{ };        // newer, and the toast for m_latest hasn't shown yet
		bool           m_staged_now{ };    // m_latest was downloaded and staged this time: its toast
		bool           m_updated{ };       // the boot installed this version at this start
		std::string    m_latest;           // the latest release's version, without the v; empty when unknown
		std::string    m_page;             // its release page (https), empty when unknown
		std::string    m_problem;          // why the releases couldn't be read, for p2sr_status
		std::string    m_install_problem;  // why m_latest isn't installing itself, in the player's words; empty when it is or may not
		std::string    m_apply_problem;    // why the boot couldn't install m_latest at this start; it tries again at the next
		std::int64_t   m_checked_at{ };    // the last time the check went online, unix seconds; 0 for never
	};

	// asks m_url for the releases unless it did within check_interval (a
	// clock set back counts as due), picks the newest and compares it with
	// m_current. a failed request (offline, a 404 while the repo is private)
	// counts as the day's check and keeps the last answer known. when the
	// newest is newer, m_install is set and the release is signed, it is
	// downloaded and staged (stage_release); a cancelled download doesn't
	// count as the day's check. reads and writes <user data>/update_check.json,
	// which also remembers the version the toast was shown for, and takes
	// the boot's word on the last update (boot/boot_update.h). blocking: call
	// it on a worker. false only when the cache can't be written.
	bool check( const char* user_data, const check_options_t& options, check_result_t& result );

	// one release from GitHub's answer, with the assets an update needs.
	struct release_t {
		std::string m_version;  // without the v
		std::string m_page;     // https, else empty
		bool        m_prerelease{ };
		std::string m_package_url;    // this OS's package; empty when the release has none
		std::string m_sums_url;       // SHA256SUMS.txt; empty when missing
		std::string m_signature_url;  // SHA256SUMS.txt.sig; empty when the release isn't signed (v0.1.0-beta.1)
	};

	// reads GitHub's list of releases and picks the newest by semver among
	// those that aren't drafts, pre-releases only when prereleases is set.
	// package (may be null) names the asset to find. false when no release
	// with a version tag is left.
	bool parse_releases( const std::string& body, bool prereleases, const package_kind_t* package, release_t& out );

	// ---- the package ----------------------------------------------------------

	// whether url is one a package may come from: the repo's release assets,
	// or in a test the stub's own origin (http://127.0.0.1:<port>/ only).
	bool asset_allowed( const std::string& url, const char* test_origin );

	// the origin of a test stub's address when it is http://127.0.0.1:<port>/...,
	// else empty: the only test host assets may come from.
	std::string test_origin( const std::string& url );

	// the hex SHA-256 of name in a SHA256SUMS.txt (sha256sum's format,
	// "<hash>  <name>" or "<hash> *<name>"); false when it isn't listed.
	bool find_sum( const std::string& sums, const std::string& name, std::string& hex );

	// whether signature (128 hex digits) is the release key's, or test_key's
	// when given, over sums: never the development key, whose seed is public.
	bool sums_signed( const std::string& sums, const std::string& signature, const std::uint8_t* test_key );

	// one file of a package, handed to a package_file_fn_t as it is read.
	struct package_file_t {
		std::string m_path;  // inside the package, '/' separated, never absolute or with ..
		std::string m_data;
		bool        m_executable{ };  // the tarball's mode had the owner's execute bit
	};

	// false stops the read.
	using package_file_fn_t = bool ( * )( void* context, const package_file_t& file );

	// reads a .zip (stored or deflated entries) or a .tar.gz, one file at a
	// time, checking each entry's CRC-32 and refusing a path that leaves the
	// package. false with the reason on anything it can't read.
	bool read_zip( const std::string& archive, package_file_fn_t visit, void* context, std::string& problem );
	bool read_tar_gz( const std::string& archive, package_file_fn_t visit, void* context, std::string& problem );

	// downloads release's package, its checksums and their signature,
	// checks all three and unpacks the package into
	// <client>/update/staged, marking it with its version
	// (boot/boot_update.h). false with the reason, in the player's words,
	// when it isn't staged; cancelled says the cancel flag stopped it.
	bool stage_release( const check_options_t& options, const release_t& release, std::string& problem, bool& cancelled );

	// ---- in the client -----------------------------------------------------

	// the client's side: the "update_check" setting and its two companions
	// (all on by default), the check queued once at install on the
	// leaderboard's worker, and its answer taken on the game thread by a
	// frame listener that exists only while the check runs. game thread,
	// except where it says otherwise.
	class UpdateCheck {
	public:
		static constexpr const char* setting_name{ "update_check" };
		static constexpr const char* prereleases_setting{ "update_prereleases" };
		static constexpr const char* install_setting{ "update_install" };
		// config.ini only, read in test mode (-p2sr_test): another releases
		// address for a game test's local stub, and the public key (64 hex
		// digits) its test package is signed with. the '.' keeps them off
		// Settings.
		static constexpr const char* test_url_setting{ "update_check.test_url" };
		static constexpr const char* test_key_setting{ "update_check.test_key" };

		struct sources_t {
			Leaderboard*          m_leaderboard;
			Events*               m_events;
			Config*               m_config;
			Ui*                   m_ui;     // the toast; null in tests
			settings::AboutPage*  m_about;  // the About line; may be null
			const char*           m_user_data;
			const char*           m_version;        // this client's version
			const char*           m_client_folder;  // the folder p2sr and the core run from; null: never installs
			const package_kind_t* m_package;        // this OS's package; null: never installs
			bool                  m_test_mode;
			fetch_fn_t            m_fetch;  // null: os::http_get
			void*                 m_fetch_context;
			std::int64_t          m_now;  // unix seconds
			// one log line when the answer arrives (console_print_line's shape); may be null.
			void ( *m_log )( void* context, const char* line );
		};

		UpdateCheck( ) = default;
		~UpdateCheck( );
		UpdateCheck( const UpdateCheck& )            = delete;
		UpdateCheck& operator=( const UpdateCheck& ) = delete;

		// adds the setting and, when it is on and this is a release, queues
		// the check. false when the setting can't be added or the worker
		// won't take the check; the About line then says the check is off.
		bool install( const sources_t& sources );

		// remove after the leaderboard, whose worker may still run the check.
		void remove( );

		// the last answer; valid once done( ).
		bool done( ) const noexcept {
			return m_done;
		}

		const check_result_t& result( ) const noexcept {
			return m_shown;
		}

		bool enabled( ) const noexcept {
			return m_enabled;
		}

		// the line Settings > About shows for state.
		static std::string about_line( const check_result_t& result, bool enabled );

	private:
		static void work( void* context, const std::atomic_bool& cancel );
		static void on_frame( void* context, const frame_event_t& event );
		void        deliver( );
		void        show_about( );

		sources_t                      m_sources{ };
		std::string                    m_user_data;
		std::string                    m_version;
		std::string                    m_url;
		std::string                    m_client_folder;
		std::string                    m_test_origin;
		std::array< std::uint8_t, 32 > m_test_key{ };
		bool                           m_has_test_key{ };
		bool                           m_prereleases{ };
		bool                           m_install{ };
		bool                           m_enabled{ };
		bool                           m_listening{ };
		bool                           m_done{ };
		check_result_t                 m_shown;

		// the worker's answer, handed over under m_mutex.
		std::mutex       m_mutex;
		check_result_t   m_result;
		std::atomic_bool m_ready{ };
	};
}
