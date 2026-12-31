#pragma once

#include "display_format.h"
#include "hud_element.h"
#include "run/timer.h"
#include "split_pills.h"
#include "store.h"
#include "workshop/map_names.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <tuple>

namespace p2sr::coop {
	class Link;
}

// the challenge mode timer: the time, the pace against what is compared, the splits and the coop partner's deltas.
namespace p2sr::hud {
	// one row of the timer's split list. its delta is this attempt's time at the split (in coop the later of the two
	// players', when both have one) minus the comparison's. a split not reached yet has no delta; its time is then the
	// comparison's, as the target.
	struct split_row_t {
		char m_name[ 64 ];
		char m_time[ 16 ];   // this attempt's time at the split; not reached, the comparison's (m_target) or "—"
		char m_delta[ 16 ];  // reached: against the comparison (Timer::compare_splits), "—" without one; else ""
		bool m_target;       // m_time is the comparison's time, for a split not reached yet
		bool m_current;      // the next split to reach
		bool m_ahead;        // reached faster than the comparison
		bool m_behind;       // reached slower than the comparison
		bool m_gold;         // this attempt's segment beat the gold

		// the coop partner's delta at a reached split against their own PB
		// (coop::Link::partner_pb_split), shown under this player's; m_partner
		// is false without a linked partner or their PB time there.
		char m_partner_delta[ 16 ];
		bool m_partner;
		bool m_partner_ahead;
		bool m_partner_behind;

		// lights the row up for a moment after its segment set a gold
		// (gold_flash_seconds). comparing against the golds is the
		// Best segments comparison; the row has no time save.
		bool m_flash;

		// a coop checkpoint's players: each one's pill against
		// the same player in the comparison; neither shown for a split of
		// no player's.
		pill_view_t m_blue{ };
		pill_view_t m_orange{ };
	};

	// whether a split row shows: one the comparison never reached (it has no time there, for either player) is hidden
	// unless this attempt reached it, by either player. a comparison without splits (a WR known by its final time
	// only) hides none, so the whole set shows.
	constexpr bool split_row_shown( bool reached, bool compared, bool comparison_has_splits ) noexcept {
		return reached || compared || !comparison_has_splits;
	}

	// how long a split that just set a gold keeps its highlight: the
	// gold-flash animation's length (components.rcss), after which the
	// class goes so the next gold plays it again.
	inline constexpr double gold_flash_seconds{ 1.2 };

	// a time or delta as the timer formats it ("1:02.37", "-0.04") cut to
	// decimals places ("1:02.3", "-0.0"); text without a '.' stays as it is.
	void trim_decimals( char* text, std::size_t decimals ) noexcept;

	// the first of shown rows out of count, so the focus row (the next split
	// to reach; count once all are reached) and the one after it stay in
	// view; 0 when every row fits.
	std::size_t split_window( std::size_t count, std::size_t focus, std::size_t shown ) noexcept;

	class TimerElement : public HudElement< TimerElement > {
	public:
		static constexpr std::size_t max_splits{ 16 };

		TimerElement( );

		void level_started( const char* map ) override;
		void report( Report& report ) const override;

		// -- as last shown, for the console's commands and the tests --

		const char* time_text( ) const noexcept {
			return m_time;
		}

		const char* delta_text( ) const noexcept {
			return m_delta;
		}

		// the coop partner's pace under this player's; "" without one.
		const char* partner_delta_text( ) const noexcept {
			return m_partner ? m_partner_delta : "";
		}

		// what is compared, "PB", "AngerySnek (WR)" or "Rex", and its final time; "" without one.
		const char* comparison_text( ) const noexcept {
			return m_comparison;
		}

		// the same as the document shows it: "AngerySnek" and "(WR)".
		const char* comparison_name( ) const noexcept {
			return m_comparison_name;
		}

		const char* comparison_place( ) const noexcept {
			return m_comparison_place;
		}

		const char* comparison_time_text( ) const noexcept {
			return m_comparison_time;
		}

		// the chamber's sum of best with this attempt's golds
		// (Timer::chamber_sum_of_best); "—" without a gold for every split.
		const char* sum_of_best_text( ) const noexcept {
			return m_sum_of_best;
		}

		std::size_t split_count( ) const noexcept {
			return m_row_count;
		}

		const split_row_t* splits( ) const noexcept {
			return m_rows.data( );
		}

		// the splits in a line: each row's name, then " x" when reached or " -" when not, and "*" on the next to reach:
		// "Entry x, Button -*, Exit -". "" without rows.
		void format_splits( char* line, std::size_t size ) const noexcept;

	private:
		// practice has one layout for both, so its timer would stand at zero on a map played out of challenge mode.
		bool held( const hud_frame_t& frame ) const override {
			return frame.m_practice && !frame.m_challenge_mode;
		}

		void comes_on( ) override {
			m_flashing = false;
		}

		void update( const hud_frame_t& frame ) override;

		// what the splits and the comparison are worked out from: the timer's state, its splits and revision, the
		// trigger set's revision and the partner's PB, which the host may learn only during the run.
		using basis_t = std::tuple< timer::timer_state_t, std::size_t, std::uint32_t, std::uint32_t, std::int32_t >;

		basis_t             basis( ) const noexcept;
		const timer::Timer& cm_timer( ) const noexcept;
		const coop::Link&   link( ) const noexcept;

		void flash_new_golds( double now );
		void show_comparison( );
		void name_comparison( );
		void show_split_delta( const timer::live_split_t* last );
		void show_partner_delta( const timer::live_split_t* last );
		void show_pace( );
		void show_time( );

		std::size_t reached_count( ) const noexcept;
		void        update_splits( );
		void        add_split_row( const char* name, std::size_t live_index, const split_t* reference, bool compare_timed );
		void        name_split_row( const char* name, split_row_t& out ) const;
		void        add_sample_rows( );
		void        keep_in_view( );

		template < std::size_t size >
		void trim( char ( &text )[ size ] ) const noexcept {
			trim_decimals( text, static_cast< std::size_t >( m_decimals ) + 1 );
		}

		// its options.
		std::int32_t m_most_splits{ };
		std::int32_t m_decimals{ };  // the choice's index: one place or two
		std::int32_t m_gold_flash{ };

		// what the document reads.
		char                  m_chamber[ workshop::max_shown_name ]{ };
		char                  m_time[ 16 ]{ "0.00" };
		display::time_parts_t m_time_parts{ };  // m_time as the document shows it
		char                  m_delta[ 16 ]{ };
		bool                  m_delta_ahead{ };
		bool                  m_delta_behind{ };
		char                  m_comparison[ 128 ]{ };
		char                  m_comparison_name[ 128 ]{ };  // the document shows it in two parts: a long name is cut,
		char                  m_comparison_place[ 16 ]{ };  // its place, "(WR)", never
		char                  m_comparison_time[ 16 ]{ };
		char                  m_sum_of_best[ 16 ]{ "\xE2\x80\x94" };

		// the coop partner's, whose robot is orange while this player hosts.
		char m_partner_delta[ 16 ]{ };
		bool m_partner{ };
		bool m_partner_ahead{ };
		bool m_partner_behind{ };
		bool m_partner_orange{ };

		// the splits, and what makes the panel wider: the partner's column or the players' pills.
		std::array< split_row_t, max_splits > m_rows{ };
		std::size_t                           m_row_count{ };
		bool                                  m_partner_column{ };
		bool                                  m_split_pills{ };

		// what that was worked out from.
		char         m_level[ workshop::max_shown_name ]{ };
		bool         m_level_new{ };
		basis_t      m_basis{ };
		std::int32_t m_ticks{ -1 };
		std::int32_t m_pace{ no_time };  // Timer::pace( ) as m_delta last showed it
		bool         m_sample{ };        // the editor's splits, where there are none

		// a level started with no attempt running: the last attempt's splits
		// aren't marked as reached until the next one starts.
		bool m_hits_stale{ };

		// a split that just set a gold lights its row up (split_row_t::m_flash)
		// until m_flash_until: the timer's checkpoint by index.
		std::size_t m_checkpoints{ };  // seen so far
		bool        m_flashing{ };
		std::size_t m_flash_split{ };
		double      m_flash_until{ };
	};
}
