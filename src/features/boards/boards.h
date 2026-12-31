#pragma once

#include "board_import.h"
#include "board_panel.h"
#include "board_runs.h"
#include "challenge_mode/cm_model.h"
#include "cm_maps.h"
#include "config.h"
#include "demo_watch.h"
#include "events.h"
#include "feature.h"
#include "leaderboard.h"
#include "robot.h"
#include "run/timer.h"
#include "ui.h"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// the boards in the client: what the challenge mode browser and the main menu show from the leaderboard, and Watch for
// a board run. the leaderboard's worker does every request; this side queues them, picks the answers up once per frame
// and keeps the last one per chamber. game thread only.
namespace p2sr::boards {
	// what the boards ask of the client. any may be null.
	struct boards_actions_t {
		// play a downloaded board demo; title names the run for the
		// playback controls.
		bool ( *m_play )( void* context, const char* path, const char* title );

		// plays the coop partner's demo of the run that plays, on from the same
		// moment.
		bool ( *m_switch )( void* context, const char* path, const char* title );

		// plays the local PB demo of a map, when the board PB's can't be had.
		bool ( *m_play_local_pb )( void* context, const char* map );
		void* m_context;

		play_problem_fn_t m_play_problem{ };
	};

	struct boards_sources_t {
		Leaderboard*     m_leaderboard;  // installed; null: every board is unknown
		Events*          m_events;       // null: answers are only picked up by poll( )
		Config*          m_config;       // null: the Steam ID and the chosen runs aren't remembered between starts
		boards_actions_t m_actions;
		std::int64_t ( *m_clock )( );  // null: the system clock
		Store* m_store;                // null: the player's board PBs stay out of the store's chamber PBs

		// holds the trigger sets board runs are replayed with; null:
		// board runs compare by their final time only, and an import brings
		// no golds.
		const char* m_user_data;

		// the import's short messages, and how far it is (Ui::progress); null: it runs without them.
		void ( *m_toast )( void* context, const char* text, toast_t kind );
		void ( *m_progress )( void* context, const char* text, float share );
		void* m_toast_context;

		// the least time between two of the import's requests; 0:
		// BoardImport::request_interval_ms.
		std::int64_t m_import_interval_ms;

		// import the player's data the first time their Steam ID is set;
		// false: only import_again( ) does.
		bool m_first_import;
	};

	class Boards : public Feature< Boards > {
	public:
		// remembers the Steam ID the game ran as, so the rank shows from the
		// first screen of the next start, before any map loaded. the game
		// fills it in, so the '.' keeps it off the Settings screen.
		static constexpr const char* steam_id_setting = "leaderboards.steam_id";

		// the Steam ID whose data the first start imported, so it
		// runs once per player; hidden like the Steam ID.
		static constexpr const char* imported_setting = "leaderboards.imported";

		// the import that isn't finished: its Steam ID and when it began, in unix seconds, "76561198000000042 1798719258".
		// the next start goes on with it, and uses the segments that came since for this long. hidden like the Steam ID.
		static constexpr const char*  begun_setting = "leaderboards.import_begun";
		static constexpr std::int64_t import_goes_on_seconds{ 7 * 24 * 60 * 60 };

		// the runs chosen on the chambers (compare), for the next start: a line each (picks_set) with the map, the boards
		// and the run's demo and changelog ids, "sp_a1_intro3 new 502 7002". hidden like the Steam ID.
		static constexpr const char* compared_setting = "leaderboards.compared";

		Boards( );
		~Boards( ) override;

		void install( ) override;
		void remove( ) override;
		void first_frame( ) override;

		bool install( const boards_sources_t& sources );

		bool installed( ) const noexcept {
			return m_installed;
		}

		// off: nothing is known or asked for, and a download stops.
		void set_enabled( bool enabled ) override;

		// the account "you" is on the boards: the Steam ID the game runs as. 0 keeps the one remembered. as soon as it
		// is known (here, or the remembered one at install) the player's times on every map are asked for and go to
		// the store as their board PBs. the first time a Steam ID is set here, the player's data is imported.
		void set_steam_id( std::uint64_t steam_id );

		// Settings, Leaderboards: import the player's data from the boards
		// again. while one runs, says how far it got instead. false when it
		// can't start (boards off, no Steam ID yet, no store); a toast says why.
		bool import_again( );

		const BoardImport& board_import( ) const noexcept {
			return m_import;
		}

		// the player's data was imported, now or at an earlier start.
		bool imported( ) const noexcept;

		const char* profile( ) const noexcept {
			return m_profile;
		}

		// WR and the player's rank for the browser's table and panel; false while nothing is known. asks for the
		// board, and for the player's times on every map, when they are too old; revision( ) moves once the answers
		// are in. offline, the cached answers stand in.
		bool lookup( const char* map, cm::board_entry_t& entry );

		// the player's points and places (the main menu's player card); null while nothing is known. asks for them
		// when they are too old, and revision( ) moves once the answer is in.
		const leaderboard::standing_t* standing( );
		bool                           standing_pending( ) const;  // its first answer is still out

		// the player's board PBs of a chamber, newest first, for its PB history: their changelog on the map (asked for
		// like lookup, once per Leaderboard::profile_ttl) and their current time. returns the record count.
		std::size_t history( const char* map, cm::pb_record_t* records, std::size_t capacity );

		// the same for the main menu, which never reaches the network: what
		// is known, else the chamber's board from the cache (once).
		bool peek( const char* map, cm::board_entry_t& entry );

		// whether a chamber's first answer is still out: its board's, the player's times or, with changes, the
		// changelog on it. screens hold back the numbers it fills until then. an older answer from the cache is one,
		// and once the boards answer nothing for first_answer_limit nothing is waited for.
		static constexpr std::int64_t first_answer_limit{ 2 };  // seconds
		bool                          pending( const char* map, bool changes = false ) const;

		// while a screen lists times, answers that come later wait, so no row
		// changes under the player; false lets them in.
		void hold( bool hold );

		// the board panel of a chamber: its places from panel.m_first on (kept, clamped to the board); asks like
		// lookup. while comparison is the WR or a chosen board run, the panel says which run the timer compares
		// against and how far its splits got.
		void panel( const char* map, board_panel_t& panel,
		            timer::comparison_t comparison = timer::comparison_t::personal_best );

		// Compare against this run on a board place (a row's m_entry): its run becomes the chamber's chosen run, kept
		// between starts when its ids can find it again, and its splits are fetched (the boards' segments, else worked
		// out from its demo on a worker) unless they are known. false for a bad place.
		bool compare( const char* map, std::int32_t row );

		// the board run a comparison measures against on a map: the WR, the run chosen on that chamber (or the WR, see
		// record_stands_in), or the player's own entry for personal_best. fills its time and label, and its splits or
		// path once known; the first ask that has room for them starts fetching them. false without one. never waits.
		bool board_run( const char* map, timer::comparison_t comparison, timer::board_run_t& run );

		// whether the WR stands in for a chamber's chosen run: none is chosen, or its board doesn't have it now. false
		// while the board isn't known.
		bool record_stands_in( const char* map );

		// board_run for a view that only shows a comparison (the finish screen's Splits tab): a view's pick never
		// replaces or cancels the run the timer waits for. both wait on one download when they want the same run.
		bool view_run( const char* map, timer::comparison_t comparison, timer::board_run_t& run );

		// bumped when a board run's splits or path changed, so the timer
		// asks board_run again.
		std::uint32_t runs_revision( ) const noexcept {
			return m_runs_revision;
		}

		// the board place (into the entries) of the run a comparison measures against; -1 for none.
		std::int32_t compared_place( const char* map, timer::comparison_t comparison );

		// the status of a board run's splits, for p2sr_compare: false when
		// no run is compared against on that map.
		bool board_run_status( const char* map, timer::comparison_t comparison, char* line, std::size_t size );

		// the demo of the board run a comparison measures against, for the ghost: ready puts the downloaded file in
		// path. the first ask starts the download, asking for another run cancels it, and runs_revision( ) moves when
		// it ends. unknown without such a run. a coop run has a demo from each player: robot picks whose.
		run_status_t run_demo( const char* map, timer::comparison_t comparison, robot_t robot, char* path,
		                       std::size_t size );

		// the same for the recorded partner: the demo of the player who was robot in a board run. each robot's has its
		// own download, beside the ghost's. ticks, when not null, gets the run's final time in ticks while it is ready.
		// offline when the board itself can't be reached, no_demo when it has no run.
		run_status_t partner_demo( const char* map, timer::comparison_t comparison, robot_t robot, char* path,
		                           std::size_t size, std::int32_t* ticks );

		// the partner demos' failed downloads and the boards that couldn't be reached are forgotten, so the next ask
		// tries again (the Practice screen's Retry download); runs_revision( ) moves. nothing while none failed.
		void retry_partner_demo( );

		// tests (-p2sr_test only): the runner of a place (into the entries)
		// of a loaded board becomes "you", as if the game ran as them; not
		// saved. false for a bad place.
		bool be_row( const char* map, std::int32_t row );

		// Watch on a board place (a row's m_entry): downloads a runner's demo (0, or 1 for a coop run's second) into
		// the demo cache, then plays it, while the coop partner's demo follows it into the cache. false for a runner
		// without a demo, or while another download runs.
		bool watch( const char* map, std::int32_t row, std::int32_t runner );

		// the finish screen filters the full answer locally. borrowed until the next poll.
		const std::vector< leaderboard::board_entry_t >* entries( const char* map );
		bool                                             watch_demo( const char* map, std::int64_t demo );

		// Watch PB demo: the player's own run on the board, where it is faster than the local PB demo (no_time without
		// one) and has a demo. plays like watch( ); when the download fails, the local one plays instead, with a
		// toast. false when the local one is to be played.
		bool watch_own( const char* map, std::int32_t local_ticks );

		// the partner's side of the board run whose demo at path plays: what
		// to call it ("Orange: hero") and how its download does (empty while
		// there is nothing to say). false without one.
		bool other_side( const char* path, char* label, std::size_t label_size, char* note,
		                 std::size_t note_size ) const;

		// plays on from the partner's side, as soon as its demo is downloaded.
		// false without one.
		bool switch_side( const char* path );

		// the time of the board run whose demo at path plays, and its segments on the boards in segments, once they
		// came; no_time, and no segments, for any other demo. the segments are asked for before the demo, so they are
		// in by the time it plays.
		std::int32_t watched_run( const char* path, std::vector< leaderboard::segment_t >& segments ) const;

		void cancel_download( );

		bool downloading( ) const noexcept {
			return m_download != invalid_board_request;
		}

		// bumped whenever what the screens show changed: an answer, the
		// player's ID, a download's progress.
		std::uint32_t revision( ) const noexcept {
			return m_revision;
		}

		// picks up finished answers; the frame listener calls it.
		void poll( );

		// tests and ui_sandbox: a chamber's board as if the leaderboard had
		// answered.
		void set_board( const char* map, std::vector< leaderboard::board_entry_t > entries, board_status_t status,
		                leaderboard::source_t source, std::int64_t fetched_at );

		// the player's times on every map and their changelog on one, as
		// if the leaderboard had answered for the current Steam ID.
		void set_scores( const std::vector< leaderboard::score_t >& scores );
		void set_changes( const char* map, const std::vector< leaderboard::change_t >& changes );

	private:
		// what the client gives it, and how it learns the player's account (boards_client.cpp).
		boards_sources_t client_sources( ) const;
		bool             add_import_row( );
		void             press_import( std::int32_t );
		void             ask_steam_id( const frame_event_t& event );
		void             take_level_steam_id( const level_start_event_t& event );

		// the last answer for one chamber.
		struct map_board_t {
			std::vector< leaderboard::board_entry_t > m_entries;
			board_status_t                            m_status{ board_status_t::offline };
			leaderboard::source_t                     m_source{ };
			std::int64_t                              m_fetched_at{ };
			std::int64_t                              m_asked_at{ };  // when the network was last asked; 0 never
			board_request_id_t                        m_request{ invalid_board_request };
			bool                                      m_known{ };       // an answer arrived
			bool                                      m_cache_read{ };  // the cache was read
			bool                                      m_wanted{ };      // the network is next, once the cache answered

			// when the first answer was asked for; 0 once it is in.
			std::int64_t m_first_ask{ };

			// the player's changelog on this chamber, as PB records.
			std::vector< cm::pb_record_t > m_changes;
			std::int64_t                   m_changes_asked_at{ };
			board_request_id_t             m_changes_request{ invalid_board_request };

			// the player's own time from their scores; no_time for none.
			std::int32_t m_pb_ticks{ no_time };
			std::int64_t m_pb_set_at{ };

			// the last answer was a failure, and the cache has nothing either.
			bool unreachable( ) const noexcept {
				return m_known && m_entries.empty( ) && !holds_data( m_status );
			}
		};

		// a run to compare against: its key, its row as the panel shows it, and
		// its time.
		struct picked_run_t {
			run_key_t    m_key;
			board_row_t  m_row;
			std::int32_t m_ticks;
			bool         m_world_record;

			// a chosen run whose ids can't find it again: it stays as it was picked until the client closes.
			bool m_session_only;
		};

		// the run being watched, and in coop each player's demo of it: the
		// partner's is downloaded after the one watched, and plays on from it
		// once wanted.
		struct watched_demo_t {
			std::int64_t m_demo{ };
			robot_t      m_robot{ };
			char         m_name[ leaderboard::max_name ]{ };
			std::string  m_path;  // once downloaded
		};

		map_board_t* find_board( const char* map ) noexcept;

		// the same, but null while the boards are off.
		map_board_t* enabled_board( const char* map ) noexcept;
		std::size_t  board_index( const map_board_t& board ) const noexcept;

		// asking the leaderboard, and what follows an answer.
		void ask( std::size_t index, bool cache_only );
		void ask_scores( );
		void ask_changes( std::size_t index );
		void forget_player( );
		void push_pbs( );
		bool waiting_since( std::int64_t first_ask ) const;
		void answer( board_result_t& result );
		void show_first_answer( const char* map );

		// poll( )'s steps.
		bool fetching_runs( ) noexcept;
		void take_answer( board_result_t& result );
		void take_demo( board_result_t& result );
		void take_segments( board_result_t& result );
		void step_import( Leaderboard& source );
		void show_progress( Leaderboard& source );
		void take( board_result_t& result );
		void take_scores( board_result_t& result );
		void take_standing( const board_result_t& result );
		void take_peak( const board_result_t& result );
		void take_changes( board_result_t& result );

		// the import: started once per player, its answers routed
		// from poll, and its end reported.
		void first_import( );
		bool start_import( );

		// when the player's unfinished import began, in unix seconds; 0 for none. begin_import remembers one that starts, and
		// says when it began: now, or then for one that goes on.
		std::int64_t import_begun( ) const;
		std::int64_t begin_import( );

		void cancel_import( );
		void finish_import( import_state_t state );

		// shows how far the import is, when that changed.
		void tell_import( );
		void toast( const char* text, toast_t kind ) const;

		// call it first when a button asks the boards for something: that goes out at once.
		void forget_tries( ) const;

		bool start_watch( std::size_t index, std::int32_t entry, std::size_t side, bool own );
		void finish_download( const board_result_t& result );

		// the other player's demo of the run path plays; null for none.
		const watched_demo_t* watched_partner( const char* path ) const noexcept;
		std::string           watched_title( ) const;
		void                  fetch_partner( );
		void                  finish_partner( const board_result_t& result );
		std::int64_t          now( ) const;
		bool                  fill_entry( const map_board_t& board, cm::board_entry_t& entry ) const;

		// one part of the client that shows a run's splits: which run, and the segments or demo request out for it. when
		// several show the same run, one of them has the request, and it is cancelled only once none shows the run. a
		// screen that closed keeps its run until it shows another: its download goes on, since that chamber may be next.
		struct run_fetch_t {
			board_request_id_t m_request{ invalid_board_request };
			run_key_t          m_key{ };
		};

		// boards_compare.cpp: which run a comparison measures against, and
		// working out its splits.
		bool                compared_run( std::size_t index, timer::comparison_t comparison, picked_run_t& run ) const;
		bool                chosen_run( std::size_t index, picked_run_t& run ) const;
		bool                own_run( std::size_t index, picked_run_t& run ) const;
		bool                stands_at( const map_board_t& board, const picked_run_t& run, std::int32_t place ) const;
		const cached_run_t* known_run( const run_key_t& key, run_fetch_t& fetch );
		void                release_run( run_fetch_t& fetch );
		void                fetch_run( run_fetch_t& fetch );
		void                request_run( run_fetch_t& fetch, bool segments );
		void                fill_run( const picked_run_t& picked, timer::board_run_t& run, run_fetch_t& fetch );
		bool                find_run( const char* map, timer::comparison_t comparison, timer::board_run_t& run, run_fetch_t& own,
		                              run_fetch_t& compared );

		// the run on a place of a chamber's board, and the place of the run with these ids; -1 when it isn't there.
		picked_run_t run_at( std::size_t index, std::int32_t place ) const;
		std::int32_t find_place( std::size_t index, const run_key_t& key ) const;

		// the chosen runs in the config: read at the start, and a new one written.
		void load_chosen( );
		void keep_chosen( std::size_t index );

		// every part that shows a run, and the one with this request; null for none.
		std::array< run_fetch_t*, 4 > run_fetches( ) noexcept;
		run_fetch_t*                  run_fetch( board_request_id_t request ) noexcept;
		void                          finish_run_segments( board_result_t& result, run_fetch_t& fetch );
		void                          finish_run_download( board_result_t& result, run_fetch_t& fetch );
		void                          finish_run_job( const run_key_t& key );

		// the board's entry a run's demo belongs to; null when it left the board.
		leaderboard::board_entry_t* demo_entry( std::size_t index, std::int64_t demo );

		// a run's time, which places it in its demo (replay_demo); no_time
		// when it left the board.
		std::int32_t run_ticks( const run_key_t& key );

		// a coop run whose host the board doesn't name: a demo of it says who
		// recorded it, once it is downloaded.
		void learn_robots( std::int32_t map, std::int64_t demo, const std::string& path );
		void cancel_runs( );
		void compare_panel( std::size_t index, timer::comparison_t comparison, board_panel_t& panel );

		void on_frame( const frame_event_t& event );

		boards_sources_t m_sources{ };
		bool             m_installed{ };
		setting_id_t     m_steam_id_setting{ invalid_setting };
		setting_id_t     m_imported_setting{ invalid_setting };
		setting_id_t     m_begun_setting{ invalid_setting };
		setting_id_t     m_compared_setting{ invalid_setting };
		BoardImport      m_import;

		// how far the import was when the player was last told.
		static constexpr float import_over{ -1.0f };
		float                  m_import_share{ import_over };
		char                   m_profile[ leaderboard::max_profile ]{ };
		std::uint32_t          m_revision{ 1 };
		std::size_t            m_pending{ };         // board requests out
		std::int64_t           m_last_first_ask{ };  // the newest m_first_ask, until its limit
		std::int64_t           m_last_answer{ };

		// hold( ): answers that wait, oldest first.
		bool                          m_hold{ };
		std::vector< board_result_t > m_held;

		std::array< map_board_t, cm_map_count > m_boards;

		// the player's scores: when the network was last asked, and the
		// request out.
		std::int64_t       m_scores_asked_at{ };
		board_request_id_t m_scores_request{ invalid_board_request };
		std::int64_t       m_scores_first_ask{ };
		bool               m_scores_known{ };

		// boards_standing.cpp: the player's points and places, the same way.
		leaderboard::standing_t m_standing{ };
		std::int64_t            m_standing_asked_at{ };
		board_request_id_t      m_standing_request{ invalid_board_request };
		board_request_id_t      m_peak_request{ invalid_board_request };
		bool                    m_standing_known{ };

		// the one demo download: its request, the map and the run's title,
		// what it last reported, and why the last one failed.
		board_request_id_t m_download{ invalid_board_request };
		std::int32_t       m_download_map{ -1 };
		std::int32_t       m_download_percent{ };
		char               m_download_note[ 96 ]{ };
		bool               m_download_own{ };  // it is the player's PB: the local one stands in

		// boards_watch.cpp: the run being watched, and the partner's side of it.
		std::array< watched_demo_t, 2 >       m_watched;
		std::size_t                           m_watched_side{ };
		std::string                           m_watched_run;  // "Doors - a & b - 6.23 (#1)"
		std::int32_t                          m_watched_ticks{ no_time };
		board_request_id_t                    m_watched_fetch{ invalid_board_request };  // the watched run's segments
		std::vector< leaderboard::segment_t > m_watched_segments;
		leaderboard::source_t                 m_watched_source{ };
		board_request_id_t                    m_partner_download{ invalid_board_request };
		bool                                  m_partner_wanted{ };
		char                                  m_partner_note[ 64 ]{ };

		// board runs to compare against: the run chosen per chamber (its key alone after a start), their splits, who
		// shows one now, and the worker that matches and reads them.
		std::array< picked_run_t, cm_map_count > m_chosen{ };
		RunCache                                 m_runs;
		std::uint32_t                            m_runs_revision{ 1 };
		run_fetch_t                              m_compare_fetch;  // the run the timer compares against
		run_fetch_t                              m_own_fetch;      // the player's own run, for the timer
		run_fetch_t                              m_view_fetch;     // the run a view shows (view_run)
		run_fetch_t                              m_panel_fetch;    // the Board tab's, and the one picked with Compare
		RunReader                                m_reader;

		// one board run's demo: the request out, the run, the file once
		// downloaded, and how a failed download ended (ready while none did).
		struct demo_slot_t {
			board_request_id_t m_request{ invalid_board_request };
			run_key_t          m_key{ };
			std::string        m_path;
			run_status_t       m_failure{ run_status_t::ready };
		};

		// which run's demo is wanted, and where its path (size bytes) and time go; ticks may be null.
		struct wanted_demo_t {
			const char*         m_map;
			timer::comparison_t m_comparison;
			robot_t             m_robot;
			char*               m_path;
			std::size_t         m_size;
			std::int32_t*       m_ticks;
		};

		run_status_t slot_demo( demo_slot_t& slot, const wanted_demo_t& wanted );
		void         finish_slot_demo( demo_slot_t& slot, const board_result_t& result );
		void         cancel_slot( demo_slot_t& slot );

		demo_slot_t m_ghost_demo;         // the raced run's, for the ghost
		demo_slot_t m_partner_demo[ 2 ];  // the recorded partner's, blue's and orange's
	};
}
