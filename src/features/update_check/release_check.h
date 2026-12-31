#pragma once

#include "http.h"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <string>

namespace p2sr::boot {
	struct update_result_t;
}

// the update check and automatic updates: every start swaps a newer signed release in under the startup film
// (boot/boot_film.h). what takes too long there a worker stages while the game runs, for the next start
// (boot/boot_update.h). one that doesn't install itself gets a quiet toast; a development build only offers the newest.
namespace p2sr::update_check {
	// where the releases are read: GitHub's API for the repo, newest first. the one place to change when
	// releases move to a public endpoint; each release must carry "tag_name" (v1.2.3), "html_url" (the page the
	// button opens), "draft", "prerelease" and "assets" (name, browser_download_url).
	inline constexpr const char* releases_url{ "https://api.github.com/repos/aIIison/client/releases?per_page=20" };

	// the only places a package is downloaded from: the repo's release assets (os::http_get follows GitHub's redirect to
	// its asset host), here and where the repo is going to move. after that GitHub still answers at releases_url, but
	// names the assets by the new address.
	inline constexpr const char* assets_prefix{ "https://github.com/aIIison/client/releases/download/" };
	inline constexpr const char* moved_assets_prefix{ "https://github.com/p2sr/client/releases/download/" };

	// a release's checksums, and their signature: the release key's Ed25519 signature (demos/demo_signature.h)
	// over signature_prefix followed by the checksums file's SHA-256 as 64 lowercase hex digits, stored as 128
	// hex digits. The prefix keeps an update signature and a demo signature from ever passing for each other.
	inline constexpr const char* sums_name{ "SHA256SUMS.txt" };
	inline constexpr const char* signature_name{ "SHA256SUMS.txt.sig" };
	inline constexpr const char* signature_prefix{ "p2sr-update-v1 " };

	// the largest package the client downloads; a release package is ~75 MB, most of it the startup film. clients that
	// players already have stop at the same size.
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

	// -- the check --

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

		// a test stub's http://127.0.0.1:<port>/ its assets may come from, and a test's 32-byte public key, trusted
		// besides the release key; null outside tests.
		const char*         m_test_origin{ };
		const std::uint8_t* m_test_key{ };

		// stage_release marks the package as the player's choice on a development build.
		bool m_chosen{ };
	};

	struct check_result_t {
		update_state_t m_state{ update_state_t::dev };
		bool           m_checked{ };     // went online this time; false when cancelled first
		bool           m_notify{ };      // newer, and the toast for m_latest hasn't shown yet
		bool           m_staged_now{ };  // m_latest was downloaded and staged this time: its toast
		bool           m_updated{ };     // the boot installed this version at this start
		std::string    m_latest;         // the latest release's version, without the v; empty when unknown
		std::string    m_page;           // its release page (https), empty when unknown
		std::string    m_problem;        // why the releases couldn't be read, for p2sr_status

		// why m_latest isn't installing itself, in the player's words; empty when it is or may not.
		std::string m_install_problem;

		// why the boot couldn't install m_latest at this start; it tries again at the next.
		std::string  m_apply_problem;
		std::int64_t m_checked_at{ };  // the last time the check went online, unix seconds; 0 for never
	};

	// why the boot couldn't install an update, in the player's words.
	std::string boot_problem( const boot::update_result_t& last );

	// asks m_url for the releases and compares the newest with m_current; with m_install, a newer signed one is staged.
	// a failed request keeps the last answer known, from <user data>/cache/update_check.json, which also remembers the
	// last toast. blocking: call it on a worker. false only when the cache can't be written.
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

	// reads GitHub's list of releases and picks the newest by semver among those that aren't drafts,
	// pre-releases only when prereleases is set. package (may be null) names the asset to find. false when no
	// release with a version tag is left.
	bool parse_releases( const std::string& body, bool prereleases, const package_kind_t* package, release_t& out );

	// -- the boot step's part --

	// the Updates rows (update_check.h), by their names in settings.ini.
	inline constexpr const char* check_setting{ "update_check" };
	inline constexpr const char* prereleases_setting{ "update_prereleases" };
	inline constexpr const char* install_setting{ "update_install" };

	// config.ini only, read in test mode (-p2sr_test): another releases address for a game test's local
	// stub, and the public key (64 hex digits) its test package is signed with. the '.' keeps them off
	// Settings.
	inline constexpr const char* test_url_setting{ "update_check.test_url" };
	inline constexpr const char* test_key_setting{ "update_check.test_key" };

	// what those have in settings.ini: the boot step runs before there is a Config.
	struct choices_t {
		bool        m_check{ true };
		bool        m_prereleases{ true };
		bool        m_install{ true };
		std::string m_test_url;
		std::string m_test_key;
	};

	choices_t read_choices( const std::string& settings );

	// asks for the newest release and keeps the answer, so that this start's check is told "not modified". blocking. false
	// with the reason when there is none.
	bool newest_release( const char* user_data, const check_options_t& options, release_t& release, std::string& problem );

	// -- a development build's way back --

	// what a development build offers to install from Settings > General > Updates: the newest release, and the
	// newest counting pre-releases.
	struct offers_t {
		release_t m_release;
		release_t m_prerelease;
		bool      m_has_release{ };
		bool      m_has_prerelease{ };
	};

	// both offers from GitHub's list; false when it has no release at all.
	bool parse_offers( const std::string& body, const package_kind_t* package, offers_t& out );

	// the offer for the "Test versions too" setting; null when there is none.
	const release_t* offer( const offers_t& offers, bool prereleases ) noexcept;

	// reads options.m_url once into both offers: no cache, nothing staged. blocking. false with the reason when
	// the list couldn't be read.
	bool read_offers( const check_options_t& options, offers_t& out, std::string& problem );

	// -- the package --

	// whether url is one a package may come from: the repo's release assets, or in a test the stub's own origin
	// (http://127.0.0.1:<port>/ only).
	bool asset_allowed( const std::string& url, const char* test_origin );

	// the origin of a test stub's address when it is http://127.0.0.1:<port>/..., else empty: the only test
	// host assets may come from.
	std::string test_origin( const std::string& url );

	// the hex SHA-256 of name in a SHA256SUMS.txt (sha256sum's format, "<hash>  <name>" or "<hash> *<name>");
	// false when it isn't listed.
	bool find_sum( const std::string& sums, const std::string& name, std::string& hex );

	// whether signature (128 hex digits) is the release key's, or test_key's when given, over sums: never the
	// development key, whose seed is public.
	bool sums_signed( const std::string& sums, const std::string& signature, const std::uint8_t* test_key );

	// one file of a package, handed to a package_file_fn_t as it is read.
	struct package_file_t {
		std::string m_path;  // inside the package, '/' separated, never absolute or with ..
		std::string m_data;
		bool        m_executable{ };  // the tarball's mode had the owner's execute bit
	};

	// false stops the read.
	using package_file_fn_t = bool ( * )( void* context, const package_file_t& file );

	// reads a .zip (stored or deflated entries) or a .tar.gz, one file at a time, checking each entry's CRC-32
	// and refusing a path that leaves the package. false with the reason on anything it can't read.
	bool read_zip( const std::string& archive, package_file_fn_t visit, void* context, std::string& problem );
	bool read_tar_gz( const std::string& archive, package_file_fn_t visit, void* context, std::string& problem );

	// downloads release's package, its checksums and their signature, checks all three and unpacks the package into
	// <client>/update/staged, marked with its version, as the player's choice when m_chosen is set. false with the
	// reason, in the player's words, when it isn't staged; cancelled says the cancel flag stopped it.
	bool stage_release( const check_options_t& options, const release_t& release, std::string& problem,
	                    bool& cancelled );
}
