#include "display_format.h"

#include "clock.h"
#include "text.h"
#include "user_data.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace p2sr::display {
	namespace {
		// in seconds.
		constexpr std::int64_t minute{ 60 };
		constexpr std::int64_t hour{ 60 * minute };
		constexpr std::int64_t day{ 24 * hour };
		constexpr std::int64_t recently{ 30 * day };

		// in bytes.
		constexpr std::int64_t kilobyte{ 1024 };
		constexpr std::int64_t megabyte{ 1024 * kilobyte };
		constexpr std::int64_t gigabyte{ 1024 * megabyte };
	}

	void format_time( std::int32_t ticks, char* buffer, std::size_t size, float interval_per_tick ) noexcept {
		if( ticks == no_time )
			copy_text( buffer, size, missing_text );
		else
			timer::format_time( ticks, buffer, size, interval_per_tick );
	}

	bool split_time( const char* time, time_parts_t& parts ) noexcept {
		const std::size_t length = std::strcspn( time, "." );
		copy_text( parts.m_fraction, time + length );

		char whole[ sizeof( parts.m_whole ) ];
		copy_text( whole, sizeof( whole ), time, length );

		const bool changed = std::strcmp( whole, parts.m_whole ) != 0;
		copy_text( parts.m_whole, whole );

		return changed;
	}

	bool format_gap( std::int32_t ticks, std::int32_t reference, char* buffer, std::size_t size, bool& behind,
	                 float interval_per_tick ) noexcept {
		std::int64_t gap{ };
		behind = false;

		if( !timer::delta_centiseconds( ticks, reference, gap, interval_per_tick ) ) {
			copy_text( buffer, size, missing_text );
			return false;
		}

		timer::format_delta_centiseconds( gap, buffer, size );
		behind = gap > 0;

		return true;
	}

	void format_chamber_number( std::size_t number, char* buffer, std::size_t size ) noexcept {
		if( buffer && size > 0 )
			std::snprintf( buffer, size, "%02u", static_cast< unsigned >( number ) );
	}

	void format_rank( std::int32_t rank, char* buffer, std::size_t size ) noexcept {
		if( rank <= 0 )
			copy_text( buffer, size, missing_text );
		else if( buffer && size > 0 )
			std::snprintf( buffer, size, "#%d", static_cast< int >( rank ) );
	}

	void format_number( std::int64_t number, char* buffer, std::size_t size ) noexcept {
		char        digits[ 24 ];
		const int   length = std::snprintf( digits, sizeof( digits ), "%lld", static_cast< long long >( number ) );
		char        grouped[ 32 ];
		std::size_t at{ };

		// a comma goes before every third digit from the end.
		for( int index = 0; index < length; ++index ) {
			if( index > 0 && ( length - index ) % 3 == 0 && digits[ index - 1 ] != '-' )
				grouped[ at++ ] = ',';

			grouped[ at++ ] = digits[ index ];
		}

		copy_text( buffer, size, grouped, at );
	}

	std::string count_text( std::size_t count, const char* one, const char* many ) {
		char number[ 32 ];
		format_number( static_cast< std::int64_t >( count ), number, sizeof( number ) );

		return std::string{ number } + " " + ( count == 1 ? one : many );
	}

	void format_points( float points, char* buffer, std::size_t size ) noexcept {
		format_number( std::lround( points ), buffer, size );
	}

	void format_count( std::size_t part, std::size_t whole, char* buffer, std::size_t size ) noexcept {
		if( !buffer || size == 0 )
			return;

		char part_text[ 32 ];
		char whole_text[ 32 ];
		format_number( static_cast< std::int64_t >( part ), part_text, sizeof( part_text ) );
		format_number( static_cast< std::int64_t >( whole ), whole_text, sizeof( whole_text ) );

		std::snprintf( buffer, size, "%s / %s", part_text, whole_text );
	}

	void format_part( std::size_t part, std::size_t whole, char* buffer, std::size_t size ) noexcept {
		if( !buffer || size == 0 )
			return;

		char part_text[ 32 ];
		char whole_text[ 32 ];
		format_number( static_cast< std::int64_t >( part ), part_text, sizeof( part_text ) );
		format_number( static_cast< std::int64_t >( whole ), whole_text, sizeof( whole_text ) );

		std::snprintf( buffer, size, "%s of %s", part_text, whole_text );
	}

	void format_share( std::uint64_t part, std::uint64_t whole, char* buffer, std::size_t size ) noexcept {
		if( !buffer || size == 0 )
			return;

		// a share that rounds to nothing, or to everything, still shows it isn't.
		const std::uint64_t percent = whole ? ( part * 100 + whole / 2 ) / whole : 0;
		if( percent == 0 && part > 0 )
			copy_text( buffer, size, "<1%" );
		else if( percent >= 100 && part < whole )
			copy_text( buffer, size, ">99%" );
		else
			std::snprintf( buffer, size, "%u%%", static_cast< unsigned >( percent ) );
	}

	void format_date( std::int64_t unix_time, char* buffer, std::size_t size ) noexcept {
		if( !buffer || size == 0 )
			return;

		// the day it is on, also before 1970.
		const std::int64_t days    = ( unix_time >= 0 ? unix_time : unix_time - ( day - 1 ) ) / day;
		const std::int64_t seconds = unix_time - days * day;

		// that day as a date.
		int      year{ };
		unsigned month{ };
		unsigned month_day{ };
		civil_date( days, year, month, month_day );

		std::snprintf( buffer, size, "%04d-%02u-%02u %02u:%02u", year, month, month_day,
		               static_cast< unsigned >( seconds / hour ), static_cast< unsigned >( seconds / minute % 60 ) );
	}

	void format_local_date( std::int64_t unix_time, char* buffer, std::size_t size ) noexcept {
		format_date( unix_time + os::local_offset_seconds( unix_time ), buffer, size );
	}

	void format_local_day( std::int64_t unix_time, char* buffer, std::size_t size ) noexcept {
		// the date without its time.
		format_local_date( unix_time, buffer, std::min( size, sizeof( "2024-03-12" ) ) );
	}

	void format_ago( std::int64_t seconds, char* buffer, std::size_t size ) noexcept {
		// nowhere to write.
		if( !buffer || size == 0 )
			return;

		// the largest unit that fills one.
		if( seconds < minute )
			copy_text( buffer, size, "just now" );
		else if( seconds < hour )
			std::snprintf( buffer, size, "%lld min ago", static_cast< long long >( seconds / minute ) );
		else if( seconds < day )
			std::snprintf( buffer, size, "%lld h ago", static_cast< long long >( seconds / hour ) );
		else if( seconds < 2 * day )
			copy_text( buffer, size, "yesterday" );
		else
			std::snprintf( buffer, size, "%lld days ago", static_cast< long long >( seconds / day ) );
	}

	void format_when( std::int64_t unix_time, std::int64_t now, char* buffer, std::size_t size ) noexcept {
		// the day is the date without its time.
		if( now - unix_time < recently )
			format_ago( now - unix_time, buffer, size );
		else
			format_date( unix_time, buffer, std::min( size, sizeof( "2024-03-12" ) ) );
	}

	void format_duration( std::int64_t seconds, char* buffer, std::size_t size ) noexcept {
		if( !buffer || size == 0 )
			return;

		// a clock that went back counts as nothing.
		if( seconds < 0 )
			seconds = 0;

		// hours show their minutes too.
		if( seconds < minute )
			std::snprintf( buffer, size, "%lld s", static_cast< long long >( seconds ) );
		else if( seconds < hour )
			std::snprintf( buffer, size, "%lld min", static_cast< long long >( seconds / minute ) );
		else
			std::snprintf( buffer, size, "%lld h %lld min", static_cast< long long >( seconds / hour ),
			               static_cast< long long >( seconds / minute % 60 ) );
	}

	void format_size( std::int64_t bytes, char* buffer, std::size_t size ) noexcept {
		if( !buffer || size == 0 )
			return;

		if( bytes < 0 ) {
			copy_text( buffer, size, "Missing" );
			return;
		}

		// whole kilobytes, rounded up.
		if( bytes < megabyte ) {
			const std::int64_t kilobytes = ( bytes + kilobyte - 1 ) / kilobyte;
			std::snprintf( buffer, size, "%lld KB", static_cast< long long >( kilobytes ) );

			return;
		}

		// one decimal, with a '.' whatever the locale.
		const bool large = bytes >= gigabyte;
		const auto unit  = static_cast< double >( large ? gigabyte : megabyte );
		char       number[ 32 ]{ };
		format_fixed( number, sizeof( number ), static_cast< double >( bytes ) / unit, 1 );

		std::snprintf( buffer, size, large ? "%s GB" : "%s MB", number );
	}
}
