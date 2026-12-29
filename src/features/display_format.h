#pragma once

#include "run/timer.h"

#include <cstddef>
#include <cstdint>
#include <string>

// how every screen writes numbers, times, dates and counts (docs/style.md, UI): screens and HUD models format through
// these and never on their own. the times themselves come from the timer. all but count_text write into a caller's
// buffer, always terminated, and never allocate.
namespace p2sr::display {
	// a value that isn't there (no PB, no WR, no rank), as the mockups draw it.
	inline constexpr const char* missing_text{ "\xE2\x80\x94" };

	// between the parts of a line: "Offline · last loaded 3 h ago".
	inline constexpr const char* middle_dot{ " \xC2\xB7 " };

	// a time as the timer shows it ("9.42", "1:35.13"), or missing_text for no_time.
	void format_time( std::int32_t ticks, char* buffer, std::size_t size,
	                  float interval_per_tick = default_interval_per_tick ) noexcept;

	// a time as a large timer shows it, its fraction smaller: "1:35" and ".13".
	struct time_parts_t {
		char m_whole[ 16 ]{ "0" };
		char m_fraction[ 8 ]{ ".00" };
	};

	// time's parts; true when the whole changed, which most ticks leave alone.
	bool split_time( const char* time, time_parts_t& parts ) noexcept;

	// a time against another ("+0.59", "-0.14"), behind when it is slower; missing_text and false when either
	// is no_time. the gap to the WR, the delta to the PB.
	bool format_gap( std::int32_t ticks, std::int32_t reference, char* buffer, std::size_t size, bool& behind,
	                 float interval_per_tick = default_interval_per_tick ) noexcept;

	// a chamber's number within its chapter or course, two digits: "01", "12".
	void format_chamber_number( std::size_t number, char* buffer, std::size_t size ) noexcept;

	// a place on a board: "#12"; missing_text for 0 or less (unranked).
	void format_rank( std::int32_t rank, char* buffer, std::size_t size ) noexcept;

	// a whole number in thousands: "1,234,567".
	void format_number( std::int64_t number, char* buffer, std::size_t size ) noexcept;

	// a count and what it counts: "1 split", "1,204 splits".
	std::string count_text( std::size_t count, const char* one, const char* many );

	// a board's points, or its number of runs, whole and in thousands: "15,828".
	void format_points( float points, char* buffer, std::size_t size ) noexcept;

	// part of a whole: "7 / 1,200".
	void format_count( std::size_t part, std::size_t whole, char* buffer, std::size_t size ) noexcept;

	// the same in words, for the HUD: "2 of 6".
	void format_part( std::size_t part, std::size_t whole, char* buffer, std::size_t size ) noexcept;

	// a share of a whole in whole percent, rounded: "34%". a share that rounds to nothing says "<1%", one that
	// rounds to everything without being all of it ">99%"; "0%" for an empty whole.
	void format_share( std::uint64_t part, std::uint64_t whole, char* buffer, std::size_t size ) noexcept;

	// a date and time, UTC, to the minute: "2026-11-30 14:05".
	void format_date( std::int64_t unix_time, char* buffer, std::size_t size ) noexcept;

	// the same in the player's local time, for when they did something themselves: "Imported 2026-11-30 15:05".
	void format_local_date( std::int64_t unix_time, char* buffer, std::size_t size ) noexcept;

	// only that date's day: "2026-11-30".
	void format_local_day( std::int64_t unix_time, char* buffer, std::size_t size ) noexcept;

	// how long ago: "just now", "2 min ago", "3 h ago", "yesterday", "5 days ago".
	void format_ago( std::int64_t seconds, char* buffer, std::size_t size ) noexcept;

	// when others did something, seen from now: how long ago while that is under a month, else the day, UTC: "2024-03-12".
	void format_when( std::int64_t unix_time, std::int64_t now, char* buffer, std::size_t size ) noexcept;

	// a length of time spent: "45 s", "12 min", "1 h 12 min".
	void format_duration( std::int64_t seconds, char* buffer, std::size_t size ) noexcept;

	// a file's size: "12 KB", "2.4 MB", "1.1 GB"; "Missing" for a negative size (the file is gone).
	void format_size( std::int64_t bytes, char* buffer, std::size_t size ) noexcept;
}
