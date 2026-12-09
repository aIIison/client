#pragma once

#include "config.h"
#include "http.h"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

namespace p2sr {
	class Events;
	class Leaderboard;
	struct frame_event_t;
}

// submitting finished challenge mode runs to the boards (#937), the way
// SourceAutoRecord's auto-submit does: the boards' SAR-compatible /api-v2
// with the player's submit key, the run's demo attached. off by default, and
// it only ships once verifiers approve the client for submissions.
// the boards can't hand a key to an app (docs/board_submit.md), so linking
// opens their key page and takes the key from the clipboard on one press.
// the key lives in <user data>/board_account.json only; runs wait in
// <user data>/board_submit.json until the leaderboard's network worker has
// sent them. everything below the class is portable and pure, for the tests.
namespace p2sr::board_submit {
	// ---- the key ------------------------------------------------------------

	// a key is letters and digits (the old boards make 32; SAR takes no
	// other characters), within these lengths.
	inline constexpr std::size_t min_key_length{ 16 };
	inline constexpr std::size_t max_key_length{ 128 };

	bool valid_key( const std::string& key ) noexcept;

	// the key in what the player pasted: the key alone, or the text of the key
	// file the boards offer (a host line, then its key line, per board), from
	// which host's key is taken. surrounding blanks don't matter. false when
	// it holds no valid key (for host).
	bool key_from_text( const std::string& text, const std::string& host, std::string& key );

	// how the key is shown: its last four characters after an ellipsis,
	// "…a1b2"; empty for no key.
	std::string key_hint( const std::string& key );

	// the host (and port) of an http or https address, lowercase:
	// "preview.portal2.sr", "127.0.0.1:8080". empty for anything else.
	std::string host_of( const char* url );

	// the boards' page that makes a key: their settings' Account tab.
	std::string key_page_url( const char* base );

	// whether url is a test's fake server: plain http on 127.0.0.1 (or
	// localhost) with a port. the only address a test may submit to.
	bool test_server( const char* url ) noexcept;

	// ---- the files ------------------------------------------------------------

	// the linked account: the key and the board host it was made for, which
	// is the only host it is ever sent to.
	struct account_t {
		std::string m_host;
		std::string m_key;
	};

	std::string write_account( const account_t& account );
	// false (account empty) for text that isn't an account with a valid key.
	bool read_account( const std::string& text, account_t& account );

	// what became of a run.
	enum class entry_state_t : std::uint8_t {
		queued,     // waiting to be sent, or to be tried again
		submitted,  // the boards took it
		not_pb,     // the boards have a time as fast or faster
		rejected,   // the boards refused it
		failed,     // it couldn't be sent: the boards stayed out of reach, or its demo is gone
	};

	const char* state_name( entry_state_t state ) noexcept;
	bool        parse_state( const std::string& name, entry_state_t& state ) noexcept;

	// one run in the queue.
	struct entry_t {
		std::uint64_t m_id{ };
		std::string   m_map;     // the map file, "sp_a1_intro3"
		std::string   m_map_id;  // the boards' id, "62761"
		std::int32_t  m_ticks{ };
		std::int64_t  m_score{ };  // centiseconds, as the boards keep it
		std::string   m_demo;      // the demo's path, UTF-8
		std::int64_t  m_created{ };
		std::uint32_t m_tries{ };     // sends that failed and are tried again
		std::int64_t  m_next_try{ };  // unix seconds; 0 at once
		entry_state_t m_state{ entry_state_t::queued };
		std::string   m_note;             // why it ended as it did, for the log
		std::int64_t  m_changelog_id{ };  // the boards' row, when they said
	};

	// a run is tried this many times before it fails.
	inline constexpr std::uint32_t max_tries{ 8 };
	// finished entries kept for the PB history; the oldest go first.
	inline constexpr std::size_t max_kept{ 64 };

	// seconds before the next try after tries failed ones: 30 s, then
	// doubling, never more than an hour.
	std::int64_t retry_delay( std::uint32_t tries ) noexcept;

	std::string write_queue( const std::vector< entry_t >& entries );
	// false (entries empty) for text that isn't a queue; entries missing a
	// field it needs are dropped.
	bool read_queue( const std::string& text, std::vector< entry_t >& entries );

	// drops the oldest finished entries past max_kept; queued ones stay.
	void trim_queue( std::vector< entry_t >& entries );

	// ---- forms ----------------------------------------------------------------

	// one part of a multipart/form-data body: a field, or a file when
	// m_file_name is set.
	struct form_part_t {
		const char* m_name;
		const char* m_file_name;
		const char* m_data;
		std::size_t m_size;
	};

	// a boundary no part's data holds: "----p2sr" and 24 hex digits from seed,
	// changed until none of parts contains it.
	std::string form_boundary( std::uint64_t seed, const form_part_t* parts, std::size_t count );
	std::string form_content_type( const std::string& boundary );
	std::string form_body( const std::string& boundary, const form_part_t* parts, std::size_t count );

	// ---- which runs -----------------------------------------------------------

	// what decides whether a finished attempt is offered to the boards.
	struct run_check_t {
		bool          m_enabled;      // the "Submit runs to the boards" setting
		bool          m_linked;       // an account is linked
		bool          m_test_mode;    // -p2sr_test
		bool          m_test_server;  // that test pointed the client at a fake server on 127.0.0.1
		bool          m_run_mode;     // the client is in Run mode
		bool          m_allowed;      // every active feature is allowed (no "pending approval")
		bool          m_finished;     // a finished challenge mode attempt, the player's own
		bool          m_practice;     // the timer's practice( )
		std::uint32_t m_not_legal;    // the timer's not_legal( )
		bool          m_saved;        // the timer stored it
		bool          m_demo;         // its demo was recorded
		bool          m_board_map;    // the boards list the chamber
		bool          m_coop;         // a coop chamber
		bool          m_faster;       // faster than the player's time on the boards, or none is known
	};

	// why the run isn't offered, short, after "Not submitted: ": "practice
	// mode". null when it may go. any doubt refuses.
	const char* refusal( const run_check_t& check ) noexcept;

	// ---- answers ----------------------------------------------------------------

	// how a request ended for the queue.
	enum class outcome_t : std::uint8_t {
		ok,       // 2xx
		retry,    // the boards weren't reached, timed out or failed themselves (5xx, 408, 429)
		refused,  // the boards answered no (another 4xx, or anything else)
	};

	outcome_t outcome( const os::http_response_t& response ) noexcept;

	// validate-user: {"userId": "7656..."}; false when it doesn't say.
	bool parse_user( const std::string& body, std::string& profile );

	// current-pb: the PB's row with its score in centiseconds, or {} (score
	// -1) without one. false for anything else.
	bool parse_current_pb( const std::string& body, std::int64_t& score );

	// auto-submit: the new changelog row; its id, 0 when it doesn't say.
	std::int64_t parse_submitted( const std::string& body );

	// ---- in the client --------------------------------------------------------

	// how the account stands.
	enum class link_state_t : std::uint8_t {
		loading,   // the account file isn't read yet
		unlinked,  // no key
		waiting,   // the key page was opened: Paste key takes the key
		checking,  // the boards are asked whether the key works
		linked,
		refused,  // the boards said the key doesn't work
	};

	// the state's name for p2sr_status: "linked".
	const char* link_state_name( link_state_t state ) noexcept;

	// a finished run the client offers.
	struct run_t {
		const char*  m_map;       // the map file
		std::int32_t m_ticks;     // the final time
		float        m_interval;  // seconds per tick
		const char*  m_demo;      // the attempt's demo, UTF-8
	};

	// the client's side: the setting, the account, the queue on the
	// leaderboard's worker, and what the player sees of it. game thread,
	// except where it says otherwise.
	class BoardSubmit {
	public:
		static constexpr const char* setting_name{ "board_submit" };
		// config.ini only, read in test mode (-p2sr_test): a game test's fake
		// server on 127.0.0.1. the '.' keeps it off Settings.
		static constexpr const char* test_url_setting{ "board_submit.test_url" };
		static constexpr const char* section{ "Submitting runs" };
		static constexpr const char* account_file{ "board_account.json" };
		static constexpr const char* queue_file{ "board_submit.json" };
		// the boards' address, the leaderboard's setting.
		static constexpr const char* base_url_setting{ "leaderboards.base_url" };

		// one POST, os::http_post's shape, so tests answer as a fake board.
		using post_fn_t = os::http_response_t ( * )( void* context, const os::http_post_t& post );
		// unix seconds; called from the worker too.
		using clock_fn_t = std::int64_t ( * )( void* context );

		struct sources_t {
			Leaderboard* m_leaderboard;  // its worker sends everything
			Events*      m_events;
			Config*      m_config;
			const char*  m_user_data;
			bool         m_test_mode;
			post_fn_t    m_post;  // null: os::http_post
			void*        m_post_context;
			clock_fn_t   m_clock;  // null: the system clock
			void*        m_clock_context;
			// what the player sees; any may be null. game thread.
			void ( *m_toast )( void* context, const char* text );
			void ( *m_log )( void* context, const char* line );
			// the account or a run's state changed: Settings, the finish
			// panel and the PB history show it again.
			void ( *m_changed )( void* context );
			// the browser and the clipboard; null: os::open_url, os::paste_text.
			bool ( *m_open_url )( void* context, const char* url );
			bool ( *m_paste )( void* context, std::string& text );
			void* m_context;
		};

		BoardSubmit( ) = default;
		~BoardSubmit( );
		BoardSubmit( const BoardSubmit& )            = delete;
		BoardSubmit& operator=( const BoardSubmit& ) = delete;

		// adds the setting and reads the account and the queue on the worker.
		// false without a user data folder, the worker or the setting.
		bool install( const sources_t& sources );
		// after the leaderboard, whose worker may still be on a task of ours.
		void remove( );

		bool installed( ) const noexcept {
			return m_installed;
		}

		bool enabled( ) const;

		link_state_t state( ) const noexcept {
			return m_state;
		}

		// "…a1b2" while a key is kept; empty otherwise.
		const std::string& hint( ) const noexcept {
			return m_hint;
		}

		// the boards' address runs go to: the leaderboard's setting, or in
		// test mode the test's fake server. empty when neither is usable.
		std::string base_url( ) const;

		// ---- linking: one button on the section's heading ----

		// its label for the state: Link account, Paste key, Unlink, Link again.
		const char* button_label( ) const noexcept;
		// what it does in the state. false when nothing happened.
		bool press( );

		// open the key page in the browser; the button turns into Paste key.
		bool open_key_page( );
		// read the clipboard once and link the key in it.
		bool paste_key( );
		// link the key in text (key_from_text); the boards are asked about
		// it on the worker. false, with a toast, when text holds no key.
		bool link_text( const std::string& text );
		// forget the key and the runs that wait for it.
		void unlink( );

		// the toggle row's note and lock: false for another setting.
		bool row_state( setting_id_t setting, char* note, std::size_t size, bool& locked ) const;

		// ---- runs ----

		// queue a finished run when check allows it. false with why (as
		// refusal( ) says it) when it doesn't, or the run can't be queued.
		bool submit( const run_check_t& check, const run_t& run, const char*& why );

		// the run-finished panel's line for the last finished attempt:
		// "Sending to the boards", "Submitted to the boards"... empty when
		// the setting is off or nothing was offered.
		const char* finish_line( ) const noexcept {
			return m_finish_line;
		}

		// what became of a run of this map and time, for the PB history:
		// "submitted", "sending", "not sent"; null when it wasn't offered.
		const char* history_label( const char* map, std::int32_t ticks ) const noexcept;

		// runs waiting to be sent, as the game thread last heard.
		std::size_t waiting( ) const noexcept;

		// nothing is being sent and every answer was taken (for tests).
		bool idle( ) const noexcept {
			return !m_busy.load( std::memory_order_relaxed ) && !m_has_messages.load( std::memory_order_acquire );
		}

		// whether the finish line tells of a run that went wrong.
		bool finish_problem( ) const noexcept {
			return m_finish_problem;
		}

		// bumped whenever the account or a run's state changes, so a screen
		// that shows them builds again only then.
		std::uint32_t revision( ) const noexcept {
			return m_revision;
		}

	private:
		// a change the worker hands to the game thread.
		struct message_t {
			bool          m_link;   // the account, else a run
			bool          m_quiet;  // read from the files at start-up: nothing to say
			link_state_t  m_state;
			bool          m_reached;  // the boards answered the key check
			std::uint64_t m_id;
			std::string   m_map;
			std::int32_t  m_ticks;
			entry_state_t m_entry_state;
			std::uint32_t m_tries;
			std::string   m_note;  // a run's reason; the account's key hint
		};

		// the game thread's copy of a run's state.
		struct seen_t {
			std::uint64_t m_id;
			std::string   m_map;
			std::int32_t  m_ticks;
			entry_state_t m_state;
		};

		// board_submitter.cpp
		void                kick( );
		void                listen( bool on );
		void                set_state( link_state_t state );
		void                set_finish_line( const char* text, bool problem = false );
		void                say( const char* toast, const char* line ) const;
		void                changed( );
		void                deliver( );
		std::int64_t        now( ) const;
		static void         on_frame( void* context, const frame_event_t& event );
		static void         work( void* context, const std::atomic_bool& cancel );
		void                load( );
		void                check_key( const std::atomic_bool& cancel );
		bool                send_one( const std::atomic_bool& cancel );
		os::http_response_t post( const std::string& url, const std::string& key, const form_part_t* parts, std::size_t count, std::string& body, const std::atomic_bool& cancel ) const;
		void                save( );

		sources_t    m_sources{ };
		bool         m_installed{ };
		bool         m_listening{ };
		setting_id_t m_setting{ invalid_setting };
		std::string  m_user_data;
		std::string  m_test_url;  // test mode's fake server; empty otherwise

		// the game thread's view.
		link_state_t          m_state{ link_state_t::loading };
		std::string           m_hint;
		std::vector< seen_t > m_seen;
		std::uint64_t         m_finish_id{ };  // the run the finish line is about
		char                  m_finish_line[ 96 ]{ };
		bool                  m_finish_problem{ };
		std::uint32_t         m_revision{ };
		float                 m_since_check{ };  // seconds since the frame listener last looked at the clock
		std::uint32_t         m_next_id{ };

		// shared with the worker under m_mutex; the worker never holds it
		// while it does network or disk work.
		mutable std::mutex       m_mutex;
		account_t                m_account;
		bool                     m_loaded{ };
		bool                     m_account_dirty{ };
		bool                     m_check_key{ };
		bool                     m_key_refused{ };  // runs wait for the next link
		bool                     m_queue_dirty{ };
		bool                     m_task_queued{ };
		std::vector< entry_t >   m_queue;
		std::vector< message_t > m_messages;
		std::string              m_base;  // where the worker sends, set on the game thread

		std::atomic_bool             m_busy{ };  // a task of ours is queued or running
		std::atomic_bool             m_has_messages{ };
		std::atomic< std::int64_t >  m_next_due{ };  // the next retry, unix seconds; 0 for none
		std::atomic< std::uint32_t > m_pending{ };   // queued entries, as the worker last counted
	};
}
