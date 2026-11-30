#pragma once

#include <cstdint>
#include <ctime>

namespace p2sr {
	// the wall clock in seconds since 1970-01-01 UTC, for the times the store,
	// demos and the menu keep.
	inline std::int64_t unix_time( ) noexcept {
		return static_cast< std::int64_t >( std::time( nullptr ) );
	}

	// days since 1970-01-01 to a civil date (Howard Hinnant's algorithm), for
	// the UTC dates in demo names and on the Demos screen.
	inline void civil_date( std::int64_t days, int& year, unsigned& month, unsigned& day ) noexcept {
		days += 719468;
		const std::int64_t era = ( days >= 0 ? days : days - 146096 ) / 146097;
		const auto         doe = static_cast< unsigned >( days - era * 146097 );
		const unsigned     yoe = ( doe - doe / 1460 + doe / 36524 - doe / 146096 ) / 365;
		const unsigned     doy = doe - ( 365 * yoe + yoe / 4 - yoe / 100 );
		const unsigned     mp  = ( 5 * doy + 2 ) / 153;
		day                    = doy - ( 153 * mp + 2 ) / 5 + 1;
		month                  = mp < 10 ? mp + 3 : mp - 9;
		year                   = static_cast< int >( yoe ) + static_cast< int >( era ) * 400 + ( month <= 2 ? 1 : 0 );
	}

	// the inverse of civil_date: days since 1970-01-01 of a civil date, for
	// the UTC timestamps the boards send.
	inline std::int64_t civil_days( int year, unsigned month, unsigned day ) noexcept {
		year -= month <= 2 ? 1 : 0;
		const std::int64_t era = ( year >= 0 ? year : year - 399 ) / 400;
		const auto         yoe = static_cast< unsigned >( year - era * 400 );
		const unsigned     doy = ( 153 * ( month > 2 ? month - 3 : month + 9 ) + 2 ) / 5 + day - 1;
		const unsigned     doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;

		return era * 146097 + static_cast< std::int64_t >( doe ) - 719468;
	}
}
