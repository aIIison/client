#pragma once

#include "events.h"
#include "store.h"
#include "ticks.h"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>

// the challenge mode timer: time in game ticks from the engine's events,
// splits, comparison to the PB and to golds, sum of best. No UI; the HUD, the
// CM browser and the mod API read it. Every algorithm is a free function
// below so the tests check it directly; Timer only wires them to the events
// and the store. Everything runs on the game thread and nothing allocates
// after install.
namespace p2sr::timer {
	// the category challenge mode attempts are stored under.
	inline constexpr const char* cm_category = "cm";

	// ---- times --------------------------------------------------------------

	// times show in hundredths truncated like the game's own result
	// (ticks_to_centiseconds in ticks.h): 565 ticks at 1/60 s is 941.67,
	// shown 9.41. A tick is 1.67 hundredths, so not every hundredth is a
	// possible time.

	// the difference between two times as they are shown: each truncated to
	// hundredths first, so a split shown 9.41 against a PB shown 8.83 reads
	// +0.58, the gap a reader works out from the two shown times. false when
	// either time is no_time.
	bool delta_centiseconds( std::int32_t current, std::int32_t reference, std::int64_t& centiseconds, float interval_per_tick = default_interval_per_tick ) noexcept;

	// a time into a caller's buffer: "9.42", "1:35.13", "1:02:03.45"; "-"
	// for no_time. returns the characters written (without the terminator),
	// 0 when the buffer is too small; the buffer is always terminated when
	// size > 0. never allocates.
	std::size_t format_time( std::int32_t ticks, char* buffer, std::size_t size, float interval_per_tick = default_interval_per_tick ) noexcept;

	// a difference in hundredths with its sign: "+0.59", "-0.14", "-1:02.30";
	// "0.00" when it is zero.
	std::size_t format_delta_centiseconds( std::int64_t centiseconds, char* buffer, std::size_t size ) noexcept;

	// a tick difference, truncated toward zero like a time.
	std::size_t format_delta( std::int32_t ticks, char* buffer, std::size_t size, float interval_per_tick = default_interval_per_tick ) noexcept;

	// ---- comparisons ----------------------------------------------------------

	// current minus reference, or no_time when either is missing. negative
	// means ahead.
	inline std::int32_t delta( std::int32_t current, std::int32_t reference ) noexcept {
		return current == no_time || reference == no_time ? no_time : current - reference;
	}

	// the segment ending at split index: its cumulative time minus the one
	// before (the first segment starts at 0). no_time when either is missing.
	std::int32_t segment_ticks( const split_t* splits, std::size_t count, std::size_t index ) noexcept;

	// the split with this name, or null.
	const split_t* find_split( const split_t* splits, std::size_t count, const char* name ) noexcept;

	// a segment beats the gold when there is no gold yet, or it is faster.
	inline bool is_gold( std::int32_t segment, std::int32_t gold ) noexcept {
		return segment != no_time && segment >= 0 && ( gold == no_time || segment < gold );
	}

	// the sum of best times: golds within a chamber, or chamber PBs across a
	// chapter. no_time when any of them is missing or there are none.
	std::int32_t sum_of_best( const std::int32_t* best, std::size_t count ) noexcept;
	std::int32_t sum_of_best( const split_t* golds, std::size_t count ) noexcept;

	// ---- the live timer -------------------------------------------------------

	enum class timer_state_t : std::uint8_t {
		idle,      // no attempt
		running,   // the CM timer runs
		finished,  // the last attempt reached the end; holds its time until the next start
	};

	// one split of the running attempt with everything the HUD shows.
	struct live_split_t {
		split_t      m_split;     // name and cumulative time
		std::int32_t m_segment;   // this attempt's segment
		std::int32_t m_pb_delta;  // against the PB's split of the same name; no_time without one
		std::int32_t m_gold;      // the gold for this name before this attempt; no_time without one
		bool         m_new_gold;  // this segment beat it
	};

	// what the timer does with the game; Timer::install takes it.
	struct timer_sources_t {
		Events* m_events;
		Store*  m_store;

		// wall clock for the attempt's start timestamp only, never for times;
		// null uses the system clock. the tests pass a fake.
		std::int64_t ( *m_unix_time )( );
	};

	class Timer {
	public:
		Timer( ) = default;
		~Timer( );
		Timer( const Timer& )            = delete;
		Timer& operator=( const Timer& ) = delete;

		// listens to the events; false when any listener couldn't be added.
		bool install( const timer_sources_t& sources );
		void remove( );

		// off: no new attempt starts; one already running still ends.
		void set_enabled( bool enabled ) noexcept {
			m_enabled.store( enabled, std::memory_order_relaxed );
		}

		// a split from the triggers (or a mod): name and the tick it fired.
		// false when no attempt runs, the name is empty, the table is full,
		// or the attempt follows a coop host's (its splits are the host's).
		bool split( const char* name, std::int32_t tick );

		// a coop guest whose host runs the client takes the host's times
		// (#104, features/coop). follow_start starts an attempt at the
		// host's start tick, or moves a running local start there and drops
		// its local splits; from then on the attempt follows the host: the
		// guest's own split triggers don't split it, and the guest's own
		// finish is held, shown but not recorded, until the host's stop or
		// the level's end. false when the timer is off.
		bool follow_start( std::int32_t tick );

		// the host's split: its name and the run's time at it, in ticks.
		// false unless a followed attempt runs.
		bool follow_split( const char* name, std::int32_t ticks );

		// the host's end of the attempt with its final time in ticks. false
		// unless a followed attempt runs.
		bool follow_stop( std::int32_t ticks, bool finished );

		// the running (or last) attempt follows a coop host.
		bool following( ) const noexcept {
			return m_following;
		}

		timer_state_t state( ) const noexcept {
			return m_state;
		}

		// the attempt's time: live while running (from the latest frame's
		// tick), the final time once finished, 0 when idle.
		std::int32_t ticks( ) const noexcept {
			return m_ticks;
		}

		// the running attempt against the PB's final time; no_time without a PB.
		std::int32_t pb_ticks( ) const noexcept {
			return m_pb_ticks;
		}

		// the PB's splits (cumulative) for the running chamber, as loaded at
		// the start; the HUD lists the ones still ahead.
		const split_t* pb_splits( ) const noexcept {
			return m_pb_splits.data( );
		}

		std::size_t pb_split_count( ) const noexcept {
			return m_pb_split_count;
		}

		const live_split_t* splits( ) const noexcept {
			return m_splits.data( );
		}

		std::size_t split_count( ) const noexcept {
			return m_split_count;
		}

		// sum of best for the current chamber, golds updated by this attempt.
		std::int32_t chamber_sum_of_best( ) const noexcept;

		const char* map( ) const noexcept {
			return m_map;
		}

		// the running (or last) attempt touched practice mode, so it is never a PB.
		bool practice( ) const noexcept {
			return m_practice;
		}

		float interval_per_tick( ) const noexcept {
			return m_interval;
		}

	private:
		static void on_map_loaded( void* context, const map_loaded_event_t& event );
		static void on_start( void* context, const cm_timer_start_event_t& event );
		static void on_stop( void* context, const cm_timer_stop_event_t& event );
		static void on_restart( void* context, const restart_event_t& event );
		static void on_level_end( void* context, const level_end_event_t& event );
		static void on_mode_changed( void* context, const mode_changed_event_t& event );
		static void on_frame( void* context, const frame_event_t& event );

		void start( std::int32_t tick );

		// writes the attempt and leaves running; finished keeps the time shown.
		void end( attempt_result_t result, std::int32_t ticks );

		// ends the running attempt without a stop: finished with a held
		// finish when there is one, else reset.
		void end_running( );

		// one split at the run's time ticks, compared to the PB and golds.
		bool add_split( const char* name, std::int32_t ticks );

		// set_enabled( ): read by the event handlers.
		std::atomic_bool m_enabled{ true };

		timer_sources_t m_sources{ };
		timer_state_t   m_state{ timer_state_t::idle };
		char            m_map[ max_store_map ]{ };
		std::int32_t    m_start_tick{ };
		std::int32_t    m_ticks{ };
		std::int64_t    m_started_at{ };
		float           m_interval{ default_interval_per_tick };
		bool            m_practice{ };       // this attempt touched practice mode
		bool            m_practice_mode{ };  // the mode right now is practice
		bool            m_coop{ };
		bool            m_challenge_mode{ };

		// the attempt follows a coop host (follow_start), and the guest's
		// own finish waiting for the host's stop; no_time without one.
		bool         m_following{ };
		std::int32_t m_held_finish{ no_time };

		// the comparison, loaded from the store when an attempt starts.
		std::int32_t                            m_pb_ticks{ no_time };
		std::array< split_t, max_store_splits > m_pb_splits{ };
		std::size_t                             m_pb_split_count{ };
		std::array< split_t, max_store_splits > m_golds{ };
		std::size_t                             m_gold_count{ };

		std::array< live_split_t, max_store_splits > m_splits{ };
		std::size_t                                  m_split_count{ };
	};
}
