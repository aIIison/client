#pragma once

#include "cm_maps.h"
#include "leaderboard.h"
#include "store.h"
#include "triggers/triggers.h"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <string>
#include <thread>
#include <vector>

// the first start's import: the player's PBs, PB history and golds on the boards go into the store, so the client
// doesn't start empty. It only reads from the boards, one request at a time, and writes the store once, at the end: a
// failed or cancelled import changes nothing. Boards owns one and drives it from its poll.
namespace p2sr::boards {
	// the player's scores as the board PBs of the challenge mode chambers;
	// maps the client doesn't know are left out.
	void import_pbs( const std::vector< leaderboard::score_t >& scores, std::vector< board_pb_t >& out );

	// a chamber's changelog (newest first, as the boards send it) as its PB
	// history from the boards: each run with the time it replaced, newest
	// first.
	void import_history( const char* map, const std::vector< leaderboard::change_t >& changes,
	                     std::vector< pb_t >& out );

	// a board run's segments matched to the chamber's split rules
	// (match_segments), folded into golds: the best segment per split name
	// of that chamber, in the order the splits first came.
	void import_golds( const triggers::trigger_set_t& set, const char* map, const leaderboard::segment_t* segments,
	                   std::size_t count, std::vector< board_gold_t >& golds );

	// "Imported from the boards: 54 PBs, 120 golds and 310 PB history
	// entries".
	void format_import_summary( std::size_t pbs, std::size_t golds, std::size_t history, char* buffer,
	                            std::size_t size ) noexcept;

	enum class import_state_t : std::uint8_t {
		idle,     // never started
		running,  // requests out or due
		done,     // written to the store
		failed,   // a request failed; nothing was written
	};

	class BoardImport {
	public:
		// the least time between two of the import's requests.
		static constexpr std::int64_t request_interval_ms{ 250 };

		BoardImport( ) = default;
		~BoardImport( );
		BoardImport( const BoardImport& )            = delete;
		BoardImport& operator=( const BoardImport& ) = delete;

		// start importing profile's data; user_data holds the chambers' trigger sets the segments are matched with
		// (null: no golds). interval_ms is the least time between two requests. begun is when this import first started, in
		// unix seconds: the segments that came since aren't asked for again. a running import is cancelled first.
		void start( const char* profile, const char* user_data, std::int64_t interval_ms, std::int64_t begun );

		// stops the import: its request is cancelled and nothing is written.
		void cancel( Leaderboard* leaderboard );

		bool running( ) const noexcept {
			return m_state == import_state_t::running;
		}

		import_state_t state( ) const noexcept {
			return m_state;
		}

		// whether a leaderboard answer is the import's.
		bool owns( board_request_id_t request ) const noexcept {
			return running( ) && request != invalid_board_request && request == m_request;
		}

		// an answer to the import's request.
		void take( board_result_t& result );

		// sends the next request once the interval passed, and writes
		// everything to the store once every answer is in. now_ms is any
		// monotonic clock in milliseconds. the state afterwards.
		import_state_t step( Leaderboard& leaderboard, Store& store, std::int64_t now_ms );

		const char* profile( ) const noexcept {
			return m_profile.c_str( );
		}

		// chambers whose changelog is in, of those with a board PB.
		std::size_t chambers_done( ) const noexcept {
			return m_map_cursor;
		}

		std::size_t chamber_count( ) const noexcept {
			return m_maps.size( );
		}

		// how much of it is done, 0 to 1: the scores, then each chamber, with the runs that are in of the current one.
		float share( ) const noexcept;

		// what is going on and how far it is: "Importing your times · 12 / 54 chambers", and only the first until the
		// boards told the chambers.
		std::string progress_text( const char* what ) const;

		std::size_t pb_count( ) const noexcept {
			return m_pbs.size( );
		}

		std::size_t gold_count( ) const noexcept {
			return m_golds.size( );
		}

		std::size_t history_count( ) const noexcept {
			return m_history.size( );
		}

	private:
		// which request comes next.
		enum class phase_t : std::uint8_t {
			scores,
			changelog,  // of m_maps[ m_map_cursor ]
			segments,   // of m_changes[ m_change_cursor ] on that chamber
			write,
		};

		void stop_loader( );
		void load_sets( );
		void take_scores( const board_result_t& result );
		void next_chamber( );
		void fail( );

		import_state_t m_state{ import_state_t::idle };
		phase_t        m_phase{ phase_t::scores };

		// who is imported, and with which trigger sets.
		std::string  m_profile;
		std::string  m_user_data;
		std::int64_t m_begun{ };

		// the request that is out, and when the next may go.
		std::int64_t       m_interval_ms{ request_interval_ms };
		std::int64_t       m_next_at_ms{ };
		board_request_id_t m_request{ invalid_board_request };

		// the chambers with a board PB (into cm_maps), and how far along.
		std::vector< std::size_t >           m_maps;
		std::size_t                          m_map_cursor{ };
		std::vector< leaderboard::change_t > m_changes;  // the current chamber's runs
		std::size_t                          m_change_cursor{ };

		// what goes into the store.
		std::vector< board_pb_t >   m_pbs;
		std::vector< pb_t >         m_history;
		std::vector< board_gold_t > m_golds;

		// every chamber's trigger set, read from disk on a thread of its own: the
		// game thread never reads files.
		std::thread                                         m_loader;
		std::atomic_bool                                    m_sets_ready{ };
		std::array< triggers::trigger_set_t, cm_map_count > m_sets;
	};
}
