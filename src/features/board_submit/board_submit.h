#pragma once

#include "board_key.h"
#include "component.h"
#include "config.h"
#include "http.h"
#include "submit_form.h"
#include "submit_queue.h"
#include "submit_rows.h"
#include "submit_rules.h"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <mutex>
#include <string>
#include <vector>

// the player's account on the boards, and submitting finished challenge mode runs under it (docs/board_submit.md).
namespace p2sr::board_submit {
	// a finished run the client offers.
	struct run_t {
		const char*  m_map;       // the map file
		std::int32_t m_ticks;     // the final time
		float        m_interval;  // seconds per tick

		// its demo: the attempt's number, which demo_filed( ) comes with, 0 without a demo; and the path, UTF-8, once the
		// file is there.
		std::uint32_t m_attempt;
		std::string   m_demo;
	};

	// everything is called on the game thread, except where it says otherwise. the network and the disk are left to the
	// leaderboard's worker.
	class BoardSubmit : public SelfAdding< BoardSubmit, Component > {
	public:
		// a game test's fake board, read only in one (-p2sr_test).
		static constexpr const char* test_url_setting{ "board_submit.test_url" };

		// in the user data folder. the key is in the first and nowhere else.
		static constexpr const char* account_file{ "board_account.json" };
		static constexpr const char* queue_file{ "board_submit.json" };

		// the client looks for the key file this long after the page was opened.
		static constexpr std::int64_t wait_seconds{ 5 * 60 };

		BoardSubmit( );

		// adds its two rows. the files are read from the first frame on, on the worker.
		void        install( ) override;
		std::string status( ) const override;

		// after the leaderboard, whose worker may still be at something of ours.
		void remove( ) override;

		// a test's fake board and its clock, in unix seconds, before install; both are called on the worker too. null
		// is the real one.
		using post_fn_t  = os::http_response_t ( * )( void* context, const os::http_post_t& post );
		using clock_fn_t = std::int64_t ( * )( void* context );
		void set_transport( post_fn_t post, void* context ) noexcept;
		void set_clock( clock_fn_t clock, void* context ) noexcept;

		// -- the account and its row (board_link.cpp) --

		link_state_t state( ) const noexcept {
			return m_row.m_state;
		}

		// its state, buttons and texts.
		const account_row_t& row( ) const noexcept {
			return m_row;
		}

		bool second_button( ) const noexcept {
			return m_row.action( 1 ) != link_action_t::none;
		}

		void press( std::size_t button );

		// the row's line. own_profile and name are the player's on the boards, when they are known: the line says the
		// name of a key that is theirs, and the last characters of any other.
		const char* note( const char* own_profile, const char* name );
		const char* account_note( );

		bool installed( ) const noexcept {
			return m_installed;
		}

		// -- submitting --

		// whether runs may go anywhere at all: once submitting_approved, or to a test's fake board.
		bool open( ) const noexcept {
			return m_open;
		}

		// open, and the player wants it.
		bool enabled( ) const;
		void toggle( std::int32_t button );  // the submit row's only one

		// why the submit row can't be switched; null when it can, or for another setting.
		const char* row_lock( const char* setting ) const;

		// queues a finished run when it may go. null, or why it doesn't. one whose demo isn't there yet waits for it.
		const char* submit( run_check_t check, const run_t& run );

		// an attempt's demo is there, under this path; empty when it couldn't be saved. the run that waited for it goes
		// into the queue with it, or nowhere: no other file may take its place.
		void demo_filed( std::uint32_t attempt, const std::string& path );

		// the run-finished panel's line about the last finished attempt; "" while submitting is off.
		const char* finish_line( ) const noexcept {
			return m_finish_line;
		}

		// what became of a run, for the PB history: "submitted", "sending", "not sent". null when there is nothing to
		// say.
		const char* history_label( const char* map, std::int32_t ticks ) const;

		std::size_t waiting_runs( ) const noexcept;

		// bumped whenever the account or a run changed.
		std::uint32_t revision( ) const noexcept {
			return m_revision;
		}

	private:
		// what the game thread asks of the worker, one bit each.
		struct task_t {
			static constexpr std::uint32_t read_files{ 1u << 0 };
			static constexpr std::uint32_t write_account{ 1u << 1 };  // or delete it, without a key
			static constexpr std::uint32_t write_queue{ 1u << 2 };
			static constexpr std::uint32_t check_key{ 1u << 3 };
			static constexpr std::uint32_t take_sar_key{ 1u << 4 };
			static constexpr std::uint32_t look_in_downloads{ 1u << 5 };
		};

		// where the worker looks and sends: copied for each of its passes.
		struct place_t {
			std::string                     m_base;  // the boards' address
			std::string                     m_game_folder;
			std::string                     m_downloads;
			std::filesystem::file_time_type m_pressed;  // when the key page was opened
		};

		// one pass of the worker.
		struct job_t {
			std::uint32_t m_tasks{ };
			place_t       m_place{ };
			account_t     m_account{ };
			queued_run_t  m_run{ };  // the one to send now; m_id is 0 for none
		};

		// what the worker tells the game thread.
		enum class news_t : std::uint8_t {
			account_read,    // the account's file, and whether SAR has a key
			sar_key,         // the key in SAR's file; empty when there is none any more
			downloaded_key,  // the key in a new file in Downloads; empty when there is none yet
			key_checked,
			run_read,  // from the queue's file
			run_tried,
		};

		struct message_t {
			news_t       m_news;
			account_t    m_account{ };
			link_state_t m_state{ };        // key_checked: linked, refused or unreached
			bool         m_sar_has_key{ };  // account_read
			queued_run_t m_run{ };
		};

		// what the boards said to a form.
		struct answer_t {
			outcome_t    m_outcome;
			std::int32_t m_code;
			std::string  m_body;
		};

		// board_submit.cpp: the setting, the frames, the runs
		bool         add_settings( );
		bool         add_submit_row( );
		void         on_finish( const timer_finish_event_t& event );
		void         ask( std::uint32_t tasks );
		void         hear_frames( bool on );
		void         on_frame( const frame_event_t& event );
		void         start( );
		void         look_at_clock( );
		void         hear( );
		void         hear_run( const message_t& message );
		void         remember( const queued_run_t& run );
		void         tell_run( const queued_run_t& run );
		void         say( const char* toast, const char* line ) const;
		void         changed( );
		std::string  base_url( ) const;
		std::int64_t now( ) const;
		std::string  user_file( const char* name ) const;

		// board_link.cpp: the account
		bool add_account_row( );
		void show_state( );
		void set_account( const account_t& account, link_state_t state, std::uint32_t tasks );
		void make_key( );
		void paste_key( );
		void take_key( const std::string& text );
		void check_again( );
		void forget_account( link_state_t state );
		void fail_waiting_runs( );
		void link( const std::string& key );
		void hear_account( const message_t& message );
		void hear_key( const message_t& message );
		void hear_check( const message_t& message );

		// submit_worker.cpp: on the worker
		static void         work( void* context, const std::atomic_bool& cancel );
		bool                next_job( job_t& job );
		const queued_run_t* due_run( ) const;
		void                read_files( const job_t& job );
		void                write_account_file( const account_t& account ) const;
		void                write_queue_file( );
		message_t           check_key( const job_t& job, const std::atomic_bool& cancel ) const;
		void                send_run( const job_t& job, const std::atomic_bool& cancel );
		bool                read_demo( queued_run_t& run, std::string& demo ) const;
		bool                beats_board( const job_t& job, queued_run_t& run, const std::atomic_bool& cancel );
		void                post_run( const job_t& job, queued_run_t& run, const std::string& demo,
		                              const std::atomic_bool& cancel ) const;
		void                try_again( queued_run_t& run, const char* why ) const;
		void                settle( const queued_run_t& run );
		answer_t            post( const job_t& job, const char* endpoint, std::vector< form_part_t > parts,
		                          const std::atomic_bool& cancel ) const;
		void                tell( message_t message );

		// what a test gives it.
		post_fn_t  m_post{ };
		void*      m_post_context{ };
		clock_fn_t m_clock{ };
		void*      m_clock_context{ };

		// fixed from install to remove.
		std::string  m_test_url;  // a game test's fake board; empty otherwise
		setting_id_t m_setting{ invalid_setting };
		bool         m_open{ };
		bool         m_installed{ };
		const char*  m_second_label{ "" };  // the account row's second button, also while it fades away

		// frames, while there is something to wait for.
		bool  m_listening{ };
		bool  m_started{ };     // the files were asked for
		float m_since_look{ };  // seconds since it last looked at the clock

		// the account as the player sees it.
		account_row_t m_row;
		std::int64_t  m_wait_until{ };  // unix seconds
		bool          m_kept{ };        // the key is in the account's file, so a Cancel only stops its check
		char          m_note[ 160 ]{ };

		// the runs as the player sees them.
		std::vector< queued_run_t > m_runs;
		std::uint64_t               m_finish_id{ };  // the run the finish line is about
		char                        m_finish_line[ 96 ]{ };
		std::uint32_t               m_revision{ };
		std::uint32_t               m_next_number{ };

		// shared with the worker, under m_mutex, which it never holds while it reads, writes or sends. only the game
		// thread sets m_account and m_place.
		mutable std::mutex          m_mutex;
		std::uint32_t               m_tasks{ };
		place_t                     m_place{ };
		account_t                   m_account;
		std::vector< queued_run_t > m_queue;
		bool                        m_sends{ };  // an account is linked and submitting is on
		std::vector< message_t >    m_news;

		std::atomic_bool            m_working{ };  // the worker has us in its list or is at it
		std::atomic_bool            m_has_news{ };
		std::atomic< std::int64_t > m_next_try{ };  // when a queued run is due, in unix seconds; 0 for none
	};
}
