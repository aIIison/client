#pragma once

#include "hud_element.h"
#include "run/attempts.h"
#include "store.h"

#include <array>
#include <cstddef>
#include <cstdint>

// this chamber's attempt number, and what the session had there: its best, its finished attempts and its resets.
namespace p2sr::hud {
	// one row of the resets: a segment, named by the split
	// it heads for, and the session's resets in it.
	struct reset_row_t {
		char         m_name[ max_store_split_name ];
		std::int32_t m_count;
	};

	// the segments the session reset in, in route order, named after the chamber's PB splits: "End" for the one after
	// the last split, "Segment n" past that or without PB splits. none for a chamber without splits whose resets all
	// came before any split: the total says it all.
	std::size_t reset_rows( const attempts::attempt_counts_t& counts, const split_t* splits, std::size_t split_count,
	                        reset_row_t* rows, std::size_t capacity ) noexcept;

	// the session's finished attempts: "7 of 12"; "—" without attempts.
	std::size_t format_finished( const attempts::attempt_counts_t& counts, char* buffer, std::size_t size ) noexcept;

	class AttemptElement : public HudElement< AttemptElement > {
	public:
		AttemptElement( );

		void level_started( const char* ) override {
			m_level_new = true;
		}

		// -- as last shown, for the tests --

		const char* session_best_text( ) const noexcept {
			return m_session_best;
		}

		const char* finished_text( ) const noexcept {
			return m_finished;
		}

		std::int32_t resets( ) const noexcept {
			return m_resets;
		}

		std::size_t reset_row_count( ) const noexcept {
			return m_row_count;
		}

		const reset_row_t* reset_rows( ) const noexcept {
			return m_rows.data( );
		}

	private:
		// practice has one layout for both, so it would count nothing on a map played out of challenge mode.
		bool held( const hud_frame_t& frame ) const override {
			return frame.m_practice && !frame.m_challenge_mode;
		}

		void update( const hud_frame_t& frame ) override;
		void read_session( );

		std::int32_t                  m_attempt{ };
		char                          m_session_best[ 16 ]{ "\xE2\x80\x94" };
		char                          m_finished[ 32 ]{ "\xE2\x80\x94" };
		std::int32_t                  m_resets{ };
		std::array< reset_row_t, 16 > m_rows{ };
		std::size_t                   m_row_count{ };

		// what that is from: the session as it was then, in this mode.
		std::uint32_t m_revision{ };
		bool          m_practice{ };
		bool          m_level_new{ };
	};
}
