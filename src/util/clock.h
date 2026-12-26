#pragma once

#include "text.h"

#include <chrono>
#include <cstdint>
#include <ctime>
#include <string_view>

// the clocks and the UTC calendar. the date conversions are Howard Hinnant's algorithm: it counts in eras of 400
// years, which all have the same number of days, and starts the year on 1 March, so a leap day is always the last day
// of its year.
namespace p2sr {
	inline constexpr int days_per_era{ 146097 };
	inline constexpr int days_before_epoch{ 719468 };  // 0000-03-01 to 1970-01-01

	inline constexpr std::int64_t seconds_per_hour{ 3600 };
	inline constexpr std::int64_t seconds_per_day{ 24 * seconds_per_hour };

	// the wall clock in seconds since 1970-01-01 UTC, for the times the store, demos and the menu keep.
	inline std::int64_t unix_time( ) noexcept {
		return static_cast< std::int64_t >( std::time( nullptr ) );
	}

	// seconds on a clock that never jumps, to measure how much time passed.
	inline double steady_seconds( ) noexcept {
		return std::chrono::duration< double >( std::chrono::steady_clock::now( ).time_since_epoch( ) ).count( );
	}

	// days since 1970-01-01 to a date, for the UTC dates in demo names and on the Demos screen.
	inline void civil_date( std::int64_t days, int& year, unsigned& month, unsigned& day ) noexcept {
		// the era, and the day in it.
		days += days_before_epoch;
		const std::int64_t era        = ( days >= 0 ? days : days - ( days_per_era - 1 ) ) / days_per_era;
		const auto         day_of_era = static_cast< unsigned >( days - era * days_per_era );

		// the year in the era, without the leap days before it, and the day in that year.
		const unsigned leap_days   = day_of_era / 1460 - day_of_era / 36524 + day_of_era / 146096;
		const unsigned year_of_era = ( day_of_era - leap_days ) / 365;
		const unsigned day_of_year = day_of_era - ( 365 * year_of_era + year_of_era / 4 - year_of_era / 100 );

		// the month, counted from March, whose lengths repeat every 153 days.
		const unsigned from_march = ( 5 * day_of_year + 2 ) / 153;
		day                       = day_of_year - ( 153 * from_march + 2 ) / 5 + 1;
		month                     = from_march < 10 ? from_march + 3 : from_march - 9;

		// January and February belong to the calendar year after.
		year = static_cast< int >( year_of_era ) + static_cast< int >( era ) * 400 + ( month <= 2 ? 1 : 0 );
	}

	// the inverse of civil_date: days since 1970-01-01 of a date, for the UTC timestamps the boards send.
	inline std::int64_t civil_days( int year, unsigned month, unsigned day ) noexcept {
		// January and February belong to the year before.
		year -= month <= 2 ? 1 : 0;
		const std::int64_t era         = ( year >= 0 ? year : year - 399 ) / 400;
		const auto         year_of_era = static_cast< unsigned >( year - era * 400 );

		const unsigned from_march  = month > 2 ? month - 3 : month + 9;
		const unsigned day_of_year = ( 153 * from_march + 2 ) / 5 + day - 1;
		const unsigned day_of_era  = year_of_era * 365 + year_of_era / 4 - year_of_era / 100 + day_of_year;

		return era * days_per_era + static_cast< std::int64_t >( day_of_era ) - days_before_epoch;
	}

	// a moment in UTC: its date, and the seconds since that day began.
	struct utc_t {
		int          m_year{ };
		unsigned     m_month{ };
		unsigned     m_day{ };
		std::int64_t m_seconds{ };
	};

	inline utc_t utc( std::int64_t unix_time ) noexcept {
		// days round down, before 1970 too.
		const std::int64_t first = unix_time >= 0 ? unix_time : unix_time - ( seconds_per_day - 1 );
		const std::int64_t days  = first / seconds_per_day;

		utc_t moment{ };
		moment.m_seconds = unix_time - days * seconds_per_day;
		civil_date( days, moment.m_year, moment.m_month, moment.m_day );

		return moment;
	}

	// "2025-05-27T11:56:07", or a space for the T, as unix seconds; what comes after it isn't read. 0 for any other text,
	// and for a date or a time of day that doesn't exist.
	inline std::int64_t parse_utc( std::string_view text ) noexcept {
		if( text.size( ) < std::string_view{ "0000-00-00T00:00:00" }.size( ) )
			return 0;

		// the separators have to be where they belong.
		const bool dashes = text[ 4 ] == '-' && text[ 7 ] == '-';
		const bool middle = text[ 10 ] == 'T' || text[ 10 ] == ' ';
		const bool colons = text[ 13 ] == ':' && text[ 16 ] == ':';
		if( !dashes || !middle || !colons )
			return 0;

		// the date.
		const std::int32_t year       = number_at( text, 0, 4 );
		const std::int32_t month      = number_at( text, 5, 2 );
		const std::int32_t day        = number_at( text, 8, 2 );
		const bool         real_month = month >= 1 && month <= 12;
		const bool         real_day   = day >= 1 && day <= 31;
		if( year < 0 || !real_month || !real_day )
			return 0;

		// the time of day; a leap second is second 60.
		const std::int32_t hour      = number_at( text, 11, 2 );
		const std::int32_t minute    = number_at( text, 14, 2 );
		const std::int32_t second    = number_at( text, 17, 2 );
		const bool         digits    = hour >= 0 && minute >= 0 && second >= 0;
		const bool         real_time = hour <= 23 && minute <= 59 && second <= 60;
		if( !digits || !real_time )
			return 0;

		const std::int64_t days = civil_days( year, static_cast< unsigned >( month ), static_cast< unsigned >( day ) );
		return days * seconds_per_day + hour * seconds_per_hour + minute * 60 + second;
	}
}
