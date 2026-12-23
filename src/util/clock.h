#pragma once

#include <cstdint>
#include <ctime>

// the wall clock and the UTC calendar.
//
// the date conversions are Howard Hinnant's algorithm. it counts in eras of 400 years, which all have the same
// number of days, and starts the year on 1 March, so a leap day is always the last day of its year.
namespace p2sr {
	inline constexpr int days_per_era{ 146097 };
	inline constexpr int days_before_epoch{ 719468 };  // 0000-03-01 to 1970-01-01

	// the wall clock in seconds since 1970-01-01 UTC, for the times the store, demos and the menu keep.
	inline std::int64_t unix_time( ) noexcept {
		return static_cast< std::int64_t >( std::time( nullptr ) );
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
}
