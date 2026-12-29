#include "demo_rows.h"

#include "cm_maps.h"
#include "demos.h"
#include "display_format.h"
#include "game_maps.h"
#include "text.h"
#include "workshop_map.h"
#include "run/timer.h"

#include <algorithm>
#include <cstring>
#include <string>

// turns the demo index into the Demos screen's rows, and a typed name into a demo's file name.
namespace p2sr::demos {
	// -- a demo in words --

	const char* map_display_name( const char* map ) noexcept {
		if( const cm_map_t* chamber = find_cm_map( map ) )
			return chamber->m_name;

		if( const transition_map_t* transition = find_transition_map( map ) )
			return transition->m_name;

		return map ? without_folders( map ) : "";
	}

	const char* demo_category( const demo_t& demo ) noexcept {
		// a run's demos have the whole run's time, whatever map each is of.
		if( run_demo( demo.m_file ) )
			return "Full game";

		if( workshop_map( demo.m_map ) )
			return "Workshop";

		const cm_map_t* chamber = find_cm_map( demo.m_map );

		if( !chamber )
			return "Other";

		return chamber->m_mode == cm_mode_t::coop ? "Coop" : "Challenge mode";
	}

	bool shows_last_part( const demo_t& demo ) noexcept {
		return !reset_demo( demo ) && last_part( demo.m_file );
	}

	void format_demo_time( const demo_t& demo, char* buffer, std::size_t size ) noexcept {
		if( reset_demo( demo ) )
			copy_text( buffer, size, "Reset" );
		else
			display::format_time( demo.m_ticks, buffer, size );
	}

	std::size_t game_order( const char* map ) noexcept {
		const cm_map_t* maps = game_maps( );
		std::size_t     index{ };

		while( index < game_map_count && std::strcmp( map, maps[ index ].m_file ) != 0 )
			++index;

		return index;
	}

	// -- building rows --

	namespace {
		// does the filter let the demo through? map_name is what its map is called.
		bool passes( const demo_t& demo, const std::string& map_name, const row_filter_t& filter ) noexcept {
			const bool by_map = filter.m_map && filter.m_map[ 0 ];

			if( by_map && std::strcmp( demo.m_map, filter.m_map ) != 0 )
				return false;

			if( filter.m_pbs_only && !demo.m_pb )
				return false;

			if( !filter.m_search || !filter.m_search[ 0 ] )
				return true;

			// a workshop map's number is only in its path.
			if( workshop_map( demo.m_map ) && contains_without_case( demo.m_map, filter.m_search ) )
				return true;

			return contains_without_case( map_name.c_str( ), filter.m_search ) ||
			       contains_without_case( demo_category( demo ), filter.m_search ) ||
			       contains_without_case( demo.m_file, filter.m_search );
		}
	}

	std::size_t build_rows( const demo_t* index, const std::int64_t* sizes, std::size_t count,
	                        const row_filter_t& filter, demo_row_t* rows, std::size_t capacity ) {
		std::size_t built{ };

		for( std::size_t entry = 0; entry < count && built < capacity; ++entry ) {
			const demo_t&     demo     = index[ entry ];
			const std::string map_name = filter.m_names.shown( demo.m_map );

			if( !passes( demo, map_name, filter ) )
				continue;

			// its texts, as the list shows them.
			demo_row_t& row = rows[ built++ ];
			row.m_index     = static_cast< std::int32_t >( entry );
			copy_text( row.m_map, map_name );
			copy_text( row.m_category, demo_category( demo ) );
			format_demo_time( demo, row.m_time, sizeof( row.m_time ) );
			display::format_date( demo.m_recorded_at, row.m_date, sizeof( row.m_date ) );
			display::format_size( sizes[ entry ], row.m_size, sizeof( row.m_size ) );

			// and what it is sorted and marked by.
			row.m_pb        = demo.m_pb;
			row.m_last_part = shows_last_part( demo );
			row.m_missing   = sizes[ entry ] == missing_file;
			row.m_map_order = static_cast< std::uint32_t >( game_order( demo.m_map ) );
		}

		return built;
	}

	// -- sorting rows --

	bool sorts_descending( sort_t sort ) noexcept {
		return sort == sort_t::date || sort == sort_t::size;
	}

	namespace {
		// -1, 0 or 1: where left goes against right, from the top.
		template < typename value_t >
		int three_way( value_t left, value_t right ) noexcept {
			if( left < right )
				return -1;

			return right < left ? 1 : 0;
		}

		// says which of two rows comes first.
		struct row_order_t {
			const demo_t*       m_index;
			const std::int64_t* m_sizes;
			sort_t              m_sort;
			bool                m_descending;

			// the column's own order, from the top.
			int compare( const demo_row_t& left, const demo_row_t& right ) const noexcept {
				const demo_t& first  = m_index[ left.m_index ];
				const demo_t& second = m_index[ right.m_index ];

				switch( m_sort ) {
				case sort_t::map:
					// maps the game doesn't know all have the last place.
					if( left.m_map_order != right.m_map_order )
						return three_way( left.m_map_order, right.m_map_order );

					// by the names they show; two with the same one stay apart.
					if( const int by_name = std::strcmp( left.m_map, right.m_map ) )
						return three_way( by_name, 0 );

					return three_way( std::strcmp( first.m_map, second.m_map ), 0 );

				case sort_t::category:
					// "Challenge mode", "Coop", "Full game", "Other", "Workshop".
					return three_way( std::strcmp( left.m_category, right.m_category ), 0 );
				case sort_t::time:
					return three_way( first.m_ticks, second.m_ticks );
				case sort_t::date:
					return three_way( first.m_recorded_at, second.m_recorded_at );
				case sort_t::size:
					return three_way( m_sizes[ left.m_index ], m_sizes[ right.m_index ] );
				default:
					return 0;
				}
			}

			bool operator( )( const demo_row_t& left, const demo_row_t& right ) const noexcept {
				// a reset has no time: it goes after the times either way.
				if( m_sort == sort_t::time ) {
					const bool left_reset  = reset_demo( m_index[ left.m_index ] );
					const bool right_reset = reset_demo( m_index[ right.m_index ] );

					if( left_reset != right_reset )
						return right_reset;
				}

				const int order = compare( left, right );

				if( order != 0 )
					return m_descending ? order > 0 : order < 0;

				// a tie keeps the index's order.
				return left.m_index < right.m_index;
			}
		};
	}

	void sort_rows( demo_row_t* rows, std::size_t count, const demo_t* index, const std::int64_t* sizes, sort_t sort,
	                bool descending ) noexcept {
		if( !rows || count < 2 )
			return;

		std::sort( rows, rows + count, row_order_t{ index, sizes, sort, descending } );
	}

	// -- file names --

	bool playable_character( char character ) noexcept {
		const bool ascii = character >= ' ' && character <= '~';

		return ascii && character != '"' && character != ';';
	}

	bool playable_name( const char* name ) noexcept {
		return std::all_of( name, name + std::strlen( name ), &playable_character );
	}

	namespace {
		// a name's length without the ".dem" it may end with. a bare ".dem" stays.
		std::size_t length_without_extension( const char* name, std::size_t length ) noexcept {
			if( length > 4 && starts_without_case( name + length - 4, ".dem" ) )
				return length - 4;

			return length;
		}

		std::size_t length_without_spaces( const char* name, std::size_t length ) noexcept {
			while( length > 0 && name[ length - 1 ] == ' ' )
				--length;

			return length;
		}

		// may a demo's file have this name?
		bool allowed_name( const char* name, std::size_t length ) noexcept {
			if( length == 0 || length > max_demo_name )
				return false;

			// Windows drops a dot at a name's end.
			if( name[ 0 ] == '.' || name[ length - 1 ] == '.' )
				return false;

			for( std::size_t at = 0; at < length; ++at ) {
				if( !playable_character( name[ at ] ) || std::strchr( "/\\:*?<>|", name[ at ] ) )
					return false;
			}

			return true;
		}
	}

	void demo_name( const char* file, char* buffer, std::size_t size ) noexcept {
		if( !buffer || size == 0 )
			return;

		buffer[ 0 ] = '\0';

		if( !file )
			return;

		const char*       name   = without_folders( file );
		const std::size_t length = length_without_extension( name, std::strlen( name ) );
		copy_text( buffer, size, name, length );
	}

	bool rename_target( const char* file, const char* name, char* target, std::size_t size ) noexcept {
		if( !file || !name )
			return false;

		if( !target || size == 0 )
			return false;

		// the name alone: no spaces around it, no extension.
		while( *name == ' ' )
			++name;

		std::size_t length = length_without_spaces( name, std::strlen( name ) );
		length             = length_without_extension( name, length );
		length             = length_without_spaces( name, length );

		if( !allowed_name( name, length ) )
			return false;

		// the last part of an attempt keeps saying so: it never looks like all of it.
		const bool        marked = !last_part( file ) || last_part( name );
		const char* const mark   = marked ? "" : last_part_mark;
		const std::size_t marks  = std::strlen( mark );

		if( length + marks > max_demo_name )
			return false;

		// in the folder the file is in; 5 is ".dem" and the terminator.
		const char*       slash  = std::strrchr( file, '/' );
		const std::size_t folder = slash ? static_cast< std::size_t >( slash - file ) + 1 : 0;

		if( folder + length + marks + 5 > size )
			return false;

		std::memcpy( target, file, folder );
		std::memcpy( target + folder, name, length );
		std::memcpy( target + folder + length, mark, marks );
		std::memcpy( target + folder + length + marks, ".dem", 5 );

		return true;
	}
}
