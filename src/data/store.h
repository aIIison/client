#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>

// the run history: attempts, PBs, splits, sessions, the demo index, the leaderboard cache and each mod's
// key/value store.
namespace p2sr {

	// fixed buffer sizes, so records copy to the worker without allocating.
	inline constexpr std::size_t max_store_map{ 128 };
	inline constexpr std::size_t max_store_category{ 64 };
	inline constexpr std::size_t max_store_split_name{ 64 };
	inline constexpr std::size_t max_store_path{ 260 };
	inline constexpr std::size_t max_store_splits{ 256 };
	inline constexpr std::size_t max_store_history{ 64 };

	// times are game ticks, never wall clock; timestamps are UTC unix seconds.
	// a time of -1 means none (no PB yet, no gold yet).
	inline constexpr std::int32_t no_time{ -1 };

	// an imported attempt this close to one recorded here is the same one.
	inline constexpr std::int64_t import_overlap_seconds{ 10 };

	enum class attempt_result_t : std::uint8_t {
		finished,  // the run reached its end
		reset,     // restarted or abandoned before the end
	};

	// one split as the timer saw it. in an attempt and a PB, m_ticks is the
	// cumulative time at the split; in golds it is the best segment.
	struct split_t {
		char         m_name[ max_store_split_name ];
		std::int32_t m_ticks;
	};

	// one attempt, written once when it ends.
	struct attempt_t {
		char             m_map[ max_store_map ];            // map file name; for fullgame, the run's first map
		char             m_category[ max_store_category ];  // "cm" for challenge mode, else the fullgame or trigger category
		attempt_result_t m_result;
		std::int32_t     m_ticks;                   // final time, or the time at the reset
		std::int64_t     m_started_at;              // when the attempt started
		bool             m_coop;                    // played in coop
		bool             m_practice;                // played in practice mode; never a PB
		bool             m_reconnected;             // an online run whose connection was lost; never a PB
		char             m_demo[ max_store_path ];  // demo file relative to <user data>/demos/; empty when none
	};

	// per chamber (map and category): what the CM browser, the main menu and the HUD show. WR and board rank
	// come from the leaderboard cache, not from here.
	struct chamber_stats_t {
		std::int32_t  m_pb_ticks;            // the better of m_local_pb_ticks and m_board_pb_ticks; no_time without either
		std::uint32_t m_attempts;            // every attempt, finished or reset
		std::uint32_t m_finished;            // finished attempts
		std::int64_t  m_last_attempt_at;     // 0 when never played
		std::uint32_t m_session_attempts;    // attempts in the current session
		std::int32_t  m_session_best_ticks;  // no_time without a finished attempt this session
		std::int32_t  m_local_pb_ticks;      // the best finished run-mode attempt; no_time without one
		std::int32_t  m_board_pb_ticks;      // the player's board time; no_time when the boards don't know one
	};

	// the session the client started with (the main menu's "This session").
	struct session_stats_t {
		std::int64_t  m_started_at;
		std::uint32_t m_attempts;
		std::uint32_t m_pbs;           // new PBs set this session
		std::int64_t  m_play_seconds;  // time spent in maps
	};

	// one PB, for the main menu's "Recent PBs".
	struct pb_t {
		char         m_map[ max_store_map ];
		char         m_category[ max_store_category ];
		std::int32_t m_ticks;
		std::int32_t m_previous_ticks;  // no_time for a first PB
		std::int64_t m_set_at;
		bool         m_board;  // imported from the player's board changelog; false for a run played here
	};

	// one recorded demo, for the demo index.
	struct demo_t {
		char         m_file[ max_store_path ];  // relative to <user data>/demos/
		char         m_map[ max_store_map ];
		std::int32_t m_ticks;
		std::int64_t m_recorded_at;
		bool         m_pb;  // kept forever, never pruned
	};

	// the player's PB on the boards for one chamber (features/boards fills it
	// from the boards' /profile/scores answer, cached or fresh).
	struct board_pb_t {
		char         m_map[ max_store_map ];
		std::int32_t m_ticks;
		std::int64_t m_set_at;
	};

	// one best segment the player's board runs give a chamber: the split's name and the segment's ticks, as
	// golds keep them.
	struct board_gold_t {
		char    m_map[ max_store_map ];
		split_t m_segment;
	};

	// one chamber's run history imported from another timer: the PB's final time and how many attempts that
	// timer counted; the PB's splits, the golds and the PB history come beside it.
	struct splits_import_t {
		char          m_source[ 16 ];          // the timer's name ("livesplit")
		char          m_map[ max_store_map ];  // the chamber, as attempts name it; for fullgame, the run's first map
		char          m_category[ max_store_category ];
		std::int32_t  m_pb_ticks;  // no_time without a PB
		std::uint32_t m_attempts;  // every attempt, finished or reset
		std::uint32_t m_finished;  // finished attempts
	};

	// one attempt another timer recorded, for import_attempts. its splits are a range of the import's splits:
	// the cumulative time at each split it reached, in route order (no_time for one it skipped).
	struct imported_attempt_t {
		attempt_t     m_attempt;      // as record_attempt takes it; never practice, no demo
		std::uint32_t m_session;      // attempts of one import with the same number share a session
		std::uint32_t m_first_split;  // its first split in the splits array
		std::uint32_t m_split_count;  // the splits it reached
	};

	// one finished run of the player's own.
	struct run_t {
		std::int64_t m_id;  // names it for forget_run( )
		std::int32_t m_ticks;
		std::int64_t m_started_at;
		bool         m_pb;
		bool         m_reconnected;  // attempt_t's: listed, but it doesn't count
	};

	// the rows of an import: an array and its length, or nothing.
	template < typename row_t >
	struct rows_t {
		const row_t* m_data{ };
		std::size_t  m_count{ };

		bool valid( ) const noexcept {
			return m_data || m_count == 0;
		}

		const row_t* begin( ) const noexcept {
			return m_data;
		}

		const row_t* end( ) const noexcept {
			return m_data + m_count;
		}
	};

	// every disk access runs on the store's worker thread: writes are queued, and reads come from an in-memory
	// cache the worker keeps up to date, so the game thread never waits on disk. all functions may be called
	// from the game thread unless they say otherwise.
	class Store {
	public:
		~Store( );
		Store( );
		Store( const Store& )            = delete;
		Store& operator=( const Store& ) = delete;

		// open (and create or migrate) the store in the user data folder; the
		// implementation picks the file name in it. false when the store can't
		// be used: every write is then dropped and every read is empty.
		bool open( const char* folder );

		// finish queued writes and close.
		void close( );

		bool opened( ) const noexcept;

		// bumped whenever cached results change, so a screen rebuilds only then.
		std::uint32_t revision( ) const noexcept;

		// writes, queued to the worker.
		void begin_session( std::int64_t started_at );
		void record_attempt( const attempt_t& attempt, const split_t* splits, std::size_t split_count );
		void record_demo( const demo_t& demo );
		void forget_demo( const char* file );

		// deletes one of them with its splits. PB, PB history, golds and history follow from what is left. queued like every write.
		void forget_run( std::int64_t id );

		// reads from the cache. false or 0 when there is nothing.
		bool        chamber( const char* map, const char* category, chamber_stats_t& stats ) const;
		bool        session( session_stats_t& stats ) const;
		std::size_t history( const char* map, const char* category, std::int32_t* ticks,
		                     std::size_t capacity ) const;  // last finished times, oldest first
		std::size_t pb_splits( const char* map, const char* category, split_t* splits, std::size_t capacity ) const;
		std::size_t gold_splits( const char* map, const char* category, split_t* splits, std::size_t capacity ) const;
		std::size_t recent_pbs( pb_t* pbs, std::size_t capacity ) const;  // newest first
		std::size_t demos( const char* map, demo_t* demos,
		                   std::size_t capacity ) const;  // newest first; null map lists every map

		// a chamber's PBs, newest first: each with the time it replaced
		// (no_time for the first) and when it was set. from the cache, like
		// recent_pbs( ); at most max_store_history.
		std::size_t pb_history( const char* map, const char* category, pb_t* pbs, std::size_t capacity ) const;

		// the finished runs played here in run mode, fastest first, at most max_store_history. from the cache, like pb_history( ).
		std::size_t runs( const char* map, const char* category, run_t* runs, std::size_t capacity ) const;

		// where a chamber's reset attempts ended, run and practice alike: counts[ n ] is how many reached n splits, so
		// 0 is the first segment, and what doesn't fit counts in the last. returns how many counts are filled: the
		// furthest segment with a reset, plus one; 0 without a reset.
		std::size_t reset_segments( const char* map, const char* category, std::uint32_t* counts,
		                            std::size_t capacity ) const;

		// the leaderboard cache: raw responses by request key. reading may
		// block, so it is for the network worker, never the game thread.
		void cache_response( const char* key, const char* body, std::size_t size, std::int64_t fetched_at );
		bool cached_response( const char* key, std::string& body, std::int64_t& fetched_at ) const;

		// each mod's key/value namespace; a mod's values are cached when it loads.
		void mod_set( const char* mod_id, const char* key, const char* value );
		bool mod_get( const char* mod_id, const char* key, std::string& value ) const;

		// replace the player's board PBs for a category ("cm"); count 0 clears them (another Steam ID, the
		// boards switched off). kept in memory only: the boards' own cache brings them back on the next start.
		// game thread.
		void set_board_pbs( const char* category, const board_pb_t* pbs, std::size_t count );

		// an import is kept on disk beside the player's own rows, marked with where it came from. it replaces
		// what the same source brought before, so importing again never doubles a row. queued like every write,
		// in one transaction.

		// the player's own data from the boards, for one category: their PB per chamber, their PB history (the
		// changelog, newest first per chamber) and the best segments of their board runs. the PBs count like
		// set_board_pbs' times, the history rows have m_board set, and a local gold that is as good or better stays.
		void import_board( const char* category, rows_t< board_pb_t > pbs, rows_t< pb_t > history,
		                   rows_t< board_gold_t > golds );

		// a chamber's run history from another timer. the player's own rows never change; reads fold it in: chamber( )
		// its attempt counts and a faster PB, pb_splits( ) and gold_splits( ) the faster splits, and pb_history( ) and
		// recent_pbs( ) its PBs.
		void import_splits( const splits_import_t& import, rows_t< split_t > pb_splits, rows_t< split_t > golds,
		                    rows_t< pb_t > history );

		// removes what import_splits and import_attempts brought from source: one category's import, or every
		// one with a null category. the player's own rows stay as they are.
		void remove_splits_import( const char* source, const char* category );

		// another timer's attempts, in sessions of their own. they count like the player's own but never set a PB, a
		// gold or this session's numbers. one that starts within import_overlap_seconds of an attempt recorded here is
		// left out. import_splits for a category drops its old ones too. any thread.
		void import_attempts( const char* source, const imported_attempt_t* attempts, std::size_t attempt_count,
		                      const split_t* splits, std::size_t split_count );

	private:
		// data/store.cpp: the implementing task owns this type, so the database
		// never shows in this header.
		struct impl_t;

		std::unique_ptr< impl_t > m_impl;
	};
}
