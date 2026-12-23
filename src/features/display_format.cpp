#include "display_format.h"

#include "clock.h"
#include "text.h"
#include "user_data.h"

#include <cstdio>

namespace p2sr::display {
	void format_time( std::int32_t ticks, char* buffer, std::size_t size, float interval_per_tick ) noexcept {
		if( ticks == no_time )
			copy_text( buffer, size, missing_text );
		else
			timer::format_time( ticks, buffer, size, interval_per_tick );
	}

	bool format_gap( std::int32_t ticks, std::int32_t reference, char* buffer, std::size_t size,
	                 bool& behind ) noexcept {
		std::int64_t gap{ };
		behind = false;

		if( !timer::delta_centiseconds( ticks, reference, gap ) ) {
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

	void format_count( std::size_t part, std::size_t whole, char* buffer, std::size_t size ) noexcept {
		if( buffer && size > 0 )
			std::snprintf( buffer, size, "%u / %u", static_cast< unsigned >( part ), static_cast< unsigned >( whole ) );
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

		int                year{ };
		unsigned           month{ }, day{ };
		const std::int64_t days    = ( unix_time >= 0 ? unix_time : unix_time - 86399 ) / 86400;
		const std::int64_t seconds = unix_time - days * 86400;
		civil_date( days, year, month, day );
		std::snprintf( buffer, size, "%04d-%02u-%02u %02u:%02u", year, month, day,
		               static_cast< unsigned >( seconds / 3600 ), static_cast< unsigned >( seconds / 60 % 60 ) );
	}

	void format_local_date( std::int64_t unix_time, char* buffer, std::size_t size ) noexcept {
		format_date( unix_time + os::local_offset_seconds( unix_time ), buffer, size );
	}

	void format_ago( std::int64_t seconds, char* buffer, std::size_t size ) noexcept {
		if( !buffer || size == 0 )
			return;

		if( seconds < 60 )
			std::snprintf( buffer, size, "just now" );
		else if( seconds < 3600 )
			std::snprintf( buffer, size, "%lld min ago", static_cast< long long >( seconds / 60 ) );
		else if( seconds < 86400 )
			std::snprintf( buffer, size, "%lld h ago", static_cast< long long >( seconds / 3600 ) );
		else if( seconds < 2 * 86400 )
			std::snprintf( buffer, size, "yesterday" );
		else
			std::snprintf( buffer, size, "%lld days ago", static_cast< long long >( seconds / 86400 ) );
	}

	void format_duration( std::int64_t seconds, char* buffer, std::size_t size ) noexcept {
		if( !buffer || size == 0 )
			return;

		if( seconds < 0 )
			seconds = 0;

		if( seconds < 60 )
			std::snprintf( buffer, size, "%lld s", static_cast< long long >( seconds ) );
		else if( seconds < 3600 )
			std::snprintf( buffer, size, "%lld min", static_cast< long long >( seconds / 60 ) );
		else
			std::snprintf( buffer, size, "%lld h %lld min", static_cast< long long >( seconds / 3600 ),
			               static_cast< long long >( seconds / 60 % 60 ) );
	}

	void format_size( std::int64_t bytes, char* buffer, std::size_t size ) noexcept {
		if( !buffer || size == 0 )
			return;

		if( bytes < 0 ) {
			copy_text( buffer, size, "Missing" );
			return;
		}

		if( bytes < 1024 * 1024 ) {
			std::snprintf( buffer, size, "%lld KB", static_cast< long long >( ( bytes + 1023 ) / 1024 ) );
			return;
		}

		// one decimal, with a '.' whatever the locale.
		const bool   gigabytes = bytes >= 1024LL * 1024 * 1024;
		char         number[ 32 ]{ };
		const double unit = gigabytes ? 1024.0 * 1024.0 * 1024.0 : 1024.0 * 1024.0;
		format_fixed( number, sizeof( number ), static_cast< double >( bytes ) / unit, 1 );
		std::snprintf( buffer, size, gigabytes ? "%s GB" : "%s MB", number );
	}
}
