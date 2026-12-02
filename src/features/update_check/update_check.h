#pragma once

#include "config.h"
#include "http.h"

#include <atomic>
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

// the update check (#385): at most once a day, on the leaderboard's network
// worker, the client reads the latest release and says when it is newer than
// itself: one quiet toast per version, and a line with a button to the release
// page in Settings > About. it never downloads or installs anything. the
// answer is kept in <user data>/update_check.json, so it also shows offline.
namespace p2sr::update_check {
	// where the latest release is read: GitHub's API for the repo. the one
	// place to change when releases move to a public endpoint; the answer must
	// carry "tag_name" (v1.2.3) and "html_url" (the page the button opens).
	inline constexpr const char* releases_url{ "https://api.github.com/repos/aIIison/client/releases/latest" };

	// how often the check goes online at most.
	inline constexpr std::int64_t check_interval{ 24 * 60 * 60 };

	// ---- versions -----------------------------------------------------------

	// a semantic version: 1.2.3 or 1.2.3-rc.1, with or without a leading v.
	// build metadata (+...) is ignored.
	struct version_t {
		std::uint32_t m_major{ };
		std::uint32_t m_minor{ };
		std::uint32_t m_patch{ };
		std::string   m_pre;  // the pre-release after '-', empty for a release
	};

	// false for anything that isn't a version.
	bool parse_version( const char* text, version_t& out );

	// < 0, 0 or > 0 as a is older than, the same as or newer than b, by
	// semver's precedence: a pre-release comes before its release, and its
	// dot-separated parts compare numerically when they are digits.
	int compare_versions( const version_t& a, const version_t& b );

	// a build that isn't a release (0.0.0-dev, or anything unreadable): it
	// never asks and never nags.
	bool is_dev_build( const char* version );

	// ---- the check ----------------------------------------------------------

	enum class update_state_t : std::uint8_t {
		dev,          // a development build: no check
		current,      // the latest release is this version or older
		newer,        // m_latest is newer than this version
		unreachable,  // the releases couldn't be read and nothing newer is known
	};

	// one GET; the same shape as os::http_get, so tests can answer instead.
	using fetch_fn_t = os::http_response_t ( * )( void* context, const os::http_request_t& request );

	struct check_options_t {
		const char*             m_url;         // releases_url, or a test's stub
		const char*             m_user_agent;  // P2SR-Client/<version>; nothing else about the player is sent
		const char*             m_current;     // this client's version
		std::int64_t            m_now;         // unix seconds
		fetch_fn_t              m_fetch;       // null: os::http_get
		void*                   m_fetch_context;
		const std::atomic_bool* m_cancel;  // optional
	};

	struct check_result_t {
		update_state_t m_state{ update_state_t::dev };
		bool           m_checked{ };     // went online this time; false within check_interval of the last check
		bool           m_notify{ };      // newer, and the toast for m_latest hasn't shown yet
		std::string    m_latest;         // the latest release's version, without the v; empty when unknown
		std::string    m_page;           // its release page (https), empty when unknown
		std::string    m_problem;        // why the releases couldn't be read, for p2sr_status
		std::int64_t   m_checked_at{ };  // the last time the check went online, unix seconds; 0 for never
	};

	// asks m_url for the latest release unless it did within check_interval
	// (a clock set back counts as due), and compares it with m_current. a
	// failed request (offline, a 404 while the repo is private) counts as the
	// day's check and keeps the last answer known. reads and writes
	// <user data>/update_check.json, which also remembers the version the
	// toast was shown for. blocking: call it on a worker. false only when the
	// cache can't be written.
	bool check( const char* user_data, const check_options_t& options, check_result_t& result );

	// reads GitHub's release answer: the tag's version and the release page.
	// false for a draft or an answer without a version tag; page is left
	// empty when it isn't an https page.
	bool parse_release( const std::string& body, std::string& version, std::string& page );

	// ---- in the client -----------------------------------------------------

	// the client's side: the "update_check" setting (on by default), the check
	// queued once at install on the leaderboard's worker, and its answer taken
	// on the game thread by a frame listener that exists only while the check
	// runs. game thread, except where it says otherwise.
	class UpdateCheck {
	public:
		static constexpr const char* setting_name{ "update_check" };
		// config.ini only, read in test mode (-p2sr_test): another releases
		// address for a game test's local stub. the '.' keeps it off Settings.
		static constexpr const char* test_url_setting{ "update_check.test_url" };

		struct sources_t {
			Leaderboard*         m_leaderboard;
			Events*              m_events;
			Config*              m_config;
			Ui*                  m_ui;     // the toast; null in tests
			settings::AboutPage* m_about;  // the About line; may be null
			const char*          m_user_data;
			const char*          m_version;  // this client's version
			bool                 m_test_mode;
			fetch_fn_t           m_fetch;  // null: os::http_get
			void*                m_fetch_context;
			std::int64_t         m_now;  // unix seconds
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

		sources_t      m_sources{ };
		std::string    m_user_data;
		std::string    m_version;
		std::string    m_url;
		bool           m_enabled{ };
		bool           m_listening{ };
		bool           m_done{ };
		check_result_t m_shown;

		// the worker's answer, handed over under m_mutex.
		std::mutex       m_mutex;
		check_result_t   m_result;
		std::atomic_bool m_ready{ };
	};
}
