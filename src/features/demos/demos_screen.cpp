#include "demos_screen.h"

#include "clock.h"
#include "cm_maps.h"
#include "demos/demos.h"
#include "display_format.h"
#include "game_maps.h"
#include "screen_input.h"
#include "text.h"
#include "run/timer.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <system_error>

namespace p2sr::demos {
	namespace {
		const ui_field_t row_fields[]{
		    { "index", ui_value_t::integer, offsetof( demo_row_t, m_index ), 0 },
		    { "map", ui_value_t::text, offsetof( demo_row_t, m_map ), sizeof( demo_row_t::m_map ) },
		    { "category", ui_value_t::text, offsetof( demo_row_t, m_category ), sizeof( demo_row_t::m_category ) },
		    { "time", ui_value_t::text, offsetof( demo_row_t, m_time ), sizeof( demo_row_t::m_time ) },
		    { "date", ui_value_t::text, offsetof( demo_row_t, m_date ), sizeof( demo_row_t::m_date ) },
		    { "file_size", ui_value_t::text, offsetof( demo_row_t, m_size ), sizeof( demo_row_t::m_size ) },
		    { "pb", ui_value_t::toggle, offsetof( demo_row_t, m_pb ), 0 },
		    { "missing", ui_value_t::toggle, offsetof( demo_row_t, m_missing ), 0 },
		};

		const ui_field_t map_row_fields[]{
		    { "id", ui_value_t::integer, offsetof( DemosScreen::map_row_t, m_id ), 0 },
		    { "value", ui_value_t::text, offsetof( DemosScreen::map_row_t, m_value ),
		      sizeof( DemosScreen::map_row_t::m_value ) },
		};

		// what the card's verification lines say while the file is read.
		constexpr const char* checking_text{ "Checking\xE2\x80\xA6" };

		// the rows Page Up and Page Down move by.
		constexpr std::int32_t page_rows{ 8 };

		// where a map sits in the game's play order; unknown maps go last.
		std::size_t game_order( const char* map ) noexcept {
			const cm_map_t* maps = game_maps( );
			std::size_t     index{ };
			while( index < game_map_count && std::strcmp( map, maps[ index ].m_file ) != 0 )
				++index;

			return index;
		}

		// -1, 0 or 1: where left goes against right, from the top.
		template < typename value_t >
		int three_way( value_t left, value_t right ) noexcept {
			return left < right ? -1 : right < left ? 1 : 0;
		}

		void set_lines( stamp_summary_t& summary, const char* text ) noexcept {
			summary = { };
			copy_text( summary.m_plugins, text );
			copy_text( summary.m_client, text );
			copy_text( summary.m_settings, text );
			copy_text( summary.m_files, text );
			copy_text( summary.m_timer, text );
			copy_text( summary.m_signature, text );
		}

		void format_demo_time( const demo_t& demo, char* buffer, std::size_t size ) noexcept {
			if( reset_demo( demo.m_file ) )
				copy_text( buffer, size, "Reset" );
			else
				timer::format_time( demo.m_ticks, buffer, size );
		}
	}

	const char* map_display_name( const char* map ) noexcept {
		if( const cm_map_t* chamber = find_cm_map( map ) )
			return chamber->m_name;
		if( const transition_map_t* transition = find_transition_map( map ) )
			return transition->m_name;

		return map ? map : "";
	}

	const char* demo_category( const char* map ) noexcept {
		const cm_map_t* chamber = find_cm_map( map );
		if( !chamber )
			return "Other";

		return chamber->m_mode == cm_mode_t::coop ? "Coop" : "Challenge mode";
	}

	bool sorts_descending( sort_t sort ) noexcept {
		return sort == sort_t::date || sort == sort_t::size;
	}

	std::size_t build_rows( const demo_t* index, const std::int64_t* sizes, std::size_t count,
	                        const row_filter_t& filter, demo_row_t* rows, std::size_t capacity ) {
		const bool  by_map = filter.m_map && filter.m_map[ 0 ];
		const char* search = filter.m_search && filter.m_search[ 0 ] ? filter.m_search : nullptr;
		std::size_t built{ };
		for( std::size_t entry = 0; entry < count && built < capacity; ++entry ) {
			const demo_t& demo = index[ entry ];
			if( ( by_map && std::strcmp( demo.m_map, filter.m_map ) != 0 ) || ( filter.m_pbs_only && !demo.m_pb ) )
				continue;

			// the file's name holds the map's file name.
			const char* name     = map_display_name( demo.m_map );
			const char* category = demo_category( demo.m_map );
			if( search && !contains_without_case( name, search ) && !contains_without_case( category, search ) &&
			    !contains_without_case( demo.m_file, search ) )
				continue;

			demo_row_t& row = rows[ built++ ];
			row.m_index     = static_cast< std::int32_t >( entry );
			copy_text( row.m_map, name );
			copy_text( row.m_category, category );
			format_demo_time( demo, row.m_time, sizeof( row.m_time ) );
			display::format_date( demo.m_recorded_at, row.m_date, sizeof( row.m_date ) );
			display::format_size( sizes[ entry ], row.m_size, sizeof( row.m_size ) );
			row.m_pb        = demo.m_pb;
			row.m_missing   = sizes[ entry ] == missing_file;
			row.m_map_order = static_cast< std::uint32_t >( game_order( demo.m_map ) );
		}

		return built;
	}

	void sort_rows( demo_row_t* rows, std::size_t count, const demo_t* index, const std::int64_t* sizes, sort_t sort,
	                bool descending ) noexcept {
		if( !rows || count < 2 )
			return;

		// the column's own order, from the top.
		const auto compare = [ index, sizes, sort ]( const demo_row_t& left, const demo_row_t& right ) {
			const demo_t& first  = index[ left.m_index ];
			const demo_t& second = index[ right.m_index ];
			switch( sort ) {
			case sort_t::map:
				return left.m_map_order != right.m_map_order ? three_way( left.m_map_order, right.m_map_order )
				                                             : three_way( std::strcmp( first.m_map, second.m_map ), 0 );
			case sort_t::category:
				// "Challenge mode", "Coop", "Other".
				return three_way( std::strcmp( left.m_category, right.m_category ), 0 );
			case sort_t::time:
				return three_way( first.m_ticks, second.m_ticks );
			case sort_t::date:
				return three_way( first.m_recorded_at, second.m_recorded_at );
			case sort_t::size:
				return three_way( sizes[ left.m_index ], sizes[ right.m_index ] );
			default:
				return 0;
			}
		};
		std::sort( rows, rows + count, [ & ]( const demo_row_t& left, const demo_row_t& right ) {
			// a reset has no time: it goes after the times either way.
			if( sort == sort_t::time ) {
				const bool left_reset  = reset_demo( index[ left.m_index ].m_file );
				const bool right_reset = reset_demo( index[ right.m_index ].m_file );
				if( left_reset != right_reset )
					return right_reset;
			}
			const int order = compare( left, right );
			if( order != 0 )
				return descending ? order > 0 : order < 0;

			return left.m_index < right.m_index;
		} );
	}

	void demo_name( const char* file, char* buffer, std::size_t size ) noexcept {
		if( !buffer || size == 0 )
			return;

		buffer[ 0 ] = '\0';
		if( !file )
			return;

		const char* slash  = std::strrchr( file, '/' );
		const char* name   = slash ? slash + 1 : file;
		std::size_t length = std::strlen( name );
		if( length > 4 && starts_without_case( name + length - 4, ".dem" ) )
			length -= 4;
		copy_text( buffer, size, name, length );
	}

	bool rename_target( const char* file, const char* name, char* target, std::size_t size ) noexcept {
		if( !file || !name || !target || size == 0 )
			return false;

		const char* start = name;
		while( *start == ' ' )
			++start;
		std::size_t length = std::strlen( start );
		while( length > 0 && start[ length - 1 ] == ' ' )
			--length;
		if( length > 4 && starts_without_case( start + length - 4, ".dem" ) )
			length -= 4;
		while( length > 0 && start[ length - 1 ] == ' ' )
			--length;
		// Windows drops a dot at a name's end.
		if( length == 0 || length > max_demo_name || start[ 0 ] == '.' || start[ length - 1 ] == '.' )
			return false;
		for( std::size_t at = 0; at < length; ++at ) {
			const auto character = static_cast< unsigned char >( start[ at ] );
			if( character < 0x20 || character == 0x7F || std::strchr( "/\\:*?\"<>|", character ) )
				return false;
		}

		const char*       slash  = std::strrchr( file, '/' );
		const std::size_t folder = slash ? static_cast< std::size_t >( slash - file ) + 1 : 0;
		if( folder + length + 5 > size )
			return false;

		std::memcpy( target, file, folder );
		std::memcpy( target + folder, start, length );
		std::memcpy( target + folder + length, ".dem", 5 );
		return true;
	}

	void fill_missing_lines( stamp_summary_t& summary ) noexcept {
		const auto fill = []( char* line, std::size_t size ) {
			if( !line[ 0 ] )
				copy_text( line, size, display::missing_text );
		};
		fill( summary.m_plugins, sizeof( summary.m_plugins ) );
		fill( summary.m_client, sizeof( summary.m_client ) );
		fill( summary.m_settings, sizeof( summary.m_settings ) );
		fill( summary.m_files, sizeof( summary.m_files ) );
		fill( summary.m_signature, sizeof( summary.m_signature ) );
		fill( summary.m_timer, sizeof( summary.m_timer ) );
	}

	DemosScreen::~DemosScreen( ) {
		remove( );
	}

	bool DemosScreen::install( const sources_t& sources ) {
		if( !sources.m_ui || !sources.m_folder )
			return false;

		remove( );
		m_sources         = sources;
		m_folder          = sources.m_folder;
		m_can_open_folder = sources.m_actions.m_open_folder != nullptr;
		// the buffers are sized once here, so opening never grows them.
		m_index.assign( max_listed, demo_t{ } );
		m_sizes.assign( max_listed, missing_file );
		m_rows.assign( max_listed, demo_row_t{ } );
		m_maps.reserve( game_map_count );

		m_watch.install( { m_sources.m_events,
		                   []( void* context, const char* path, const char* title ) {
			                   const demos_actions_t& actions =
			                       static_cast< DemosScreen* >( context )->m_sources.m_actions;
			                   return actions.m_play && actions.m_play( actions.m_context, path, title );
		                   },
		                   []( void* context ) { static_cast< DemosScreen* >( context )->open( ); }, this } );

		Ui& ui  = *m_sources.m_ui;
		m_model = ui.create_model( model_name );
		if( m_model == invalid_model )
			return false;

		const auto text = [ & ]( const char* name, char* buffer, std::size_t size ) {
			return ui.bind_text( m_model, name, buffer, size );
		};
		bool bound =
		    m_badge.bind( ui, m_model ) && m_backdrop.bind( ui, m_model ) &&
		    text( "subtitle", m_subtitle, sizeof( m_subtitle ) ) &&
		    ui.bind_integer( m_model, "map_filter", &m_map_filter ) && text( "search", m_search, sizeof( m_search ) ) &&
		    ui.bind_integer( m_model, "sort", &m_sort ) && ui.bind_toggle( m_model, "descending", &m_descending ) &&
		    text( "rename_name", m_rename, sizeof( m_rename ) ) &&
		    ui.bind_toggle( m_model, "rename_focus", &m_rename_focus ) &&
		    ui.bind_toggle( m_model, "pbs_only", &m_pbs_only ) && ui.bind_integer( m_model, "total", &m_total ) &&
		    ui.bind_integer( m_model, "selected", &m_selected ) && ui.bind_integer( m_model, "confirm", &m_confirm ) &&
		    ui.bind_toggle( m_model, "can_open_folder", &m_can_open_folder ) &&
		    text( "name", m_name, sizeof( m_name ) ) && text( "file", m_file, sizeof( m_file ) ) &&
		    text( "category", m_category, sizeof( m_category ) ) && text( "time", m_time, sizeof( m_time ) ) &&
		    text( "date", m_date, sizeof( m_date ) ) && text( "file_size", m_size, sizeof( m_size ) ) &&
		    ui.bind_toggle( m_model, "pb", &m_pb ) && ui.bind_toggle( m_model, "missing", &m_missing ) &&
		    ui.bind_integer( m_model, "stamp_verdict", &m_stamp.m_verdict ) &&
		    text( "stamp_plugins", m_stamp.m_plugins, sizeof( m_stamp.m_plugins ) ) &&
		    text( "stamp_client", m_stamp.m_client, sizeof( m_stamp.m_client ) ) &&
		    text( "stamp_settings", m_stamp.m_settings, sizeof( m_stamp.m_settings ) ) &&
		    text( "stamp_files", m_stamp.m_files, sizeof( m_stamp.m_files ) ) &&
		    text( "stamp_timer", m_stamp.m_timer, sizeof( m_stamp.m_timer ) ) &&
		    ui.bind_integer( m_model, "stamp_signed", &m_stamp.m_signed ) &&
		    text( "stamp_signature", m_stamp.m_signature, sizeof( m_stamp.m_signature ) ) &&
		    ui.bind_list( m_model, "rows", row_fields, sizeof( row_fields ) / sizeof( row_fields[ 0 ] ), m_rows.data( ),
		                  sizeof( demo_row_t ), &m_row_count );

		// the map filter: a dropdown of every map with demos, All maps first.
		Dropdown::source_t maps{ };
		maps.m_fill = []( void* context, std::int32_t, Dropdown& list ) {
			const auto* screen = static_cast< DemosScreen* >( context );
			list.add( "All maps", screen->m_map_filter < 0 );
			for( std::size_t map = 0; map < screen->m_maps.size( ); ++map )
				list.add( map_display_name( screen->m_maps[ map ].c_str( ) ),
				          static_cast< std::int32_t >( map ) == screen->m_map_filter );
			return true;
		};
		maps.m_pick = []( void* context, std::int32_t, std::size_t index ) {
			static_cast< DemosScreen* >( context )->select_map( static_cast< std::int32_t >( index ) - 1 );
		};
		maps.m_step = []( void* context, std::int32_t, std::int32_t direction ) {
			static_cast< DemosScreen* >( context )->key( direction < 0 ? ui_key::left : ui_key::right );
		};
		maps.m_context = this;
		bound          = bound &&
		        ui.bind_list( m_model, "map_rows", map_row_fields,
		                      sizeof( map_row_fields ) / sizeof( map_row_fields[ 0 ] ), &m_map_row, sizeof( map_row_t ),
		                      &m_map_row_count ) &&
		        m_map_list.bind( ui, m_model, maps );

		const auto event = [ & ]( const char* name, ui_event_fn_t callback ) {
			bound = bound && ui.bind_event( m_model, name, callback, this );
		};
		event( "pick", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t index{ };
			if( argument_number( arguments, count, index ) )
				static_cast< DemosScreen* >( context )->select( index );
		} );
		event( "search", []( void* context, const char* const* arguments, std::size_t count ) {
			static_cast< DemosScreen* >( context )->search( count > 0 ? arguments[ 0 ] : "" );
		} );
		// the search field's focus: while it has it, letters are its own.
		event( "searching", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t focused{ };
			static_cast< DemosScreen* >( context )->m_searching = argument_number( arguments, count, focused ) &&
			                                                      focused != 0;
		} );
		event( "sort", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t column{ };
			if( argument_number( arguments, count, column ) && column >= 0 &&
			    column < static_cast< std::int32_t >( sort_t::count ) )
				static_cast< DemosScreen* >( context )->sort_by( static_cast< sort_t >( column ) );
		} );
		event( "rename", []( void* context, const char* const* arguments, std::size_t count ) {
			static_cast< DemosScreen* >( context )->rename( count > 0 ? arguments[ 0 ] : "" );
		} );
		// the name field lost the focus: F2 can put it back.
		event( "rename_left", []( void* context, const char* const*, std::size_t ) {
			auto* screen = static_cast< DemosScreen* >( context );
			if( screen->m_rename_focus ) {
				screen->m_rename_focus = false;
				screen->publish( );
			}
		} );
		event( "pbs_only", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t on{ };
			if( argument_number( arguments, count, on ) )
				static_cast< DemosScreen* >( context )->set_pbs_only( on != 0 );
		} );
		event( "play", []( void* context, const char* const*, std::size_t ) {
			static_cast< DemosScreen* >( context )->play( );
		} );
		event( "delete", []( void* context, const char* const*, std::size_t ) {
			static_cast< DemosScreen* >( context )->request_delete( );
		} );
		event( "cancel", []( void* context, const char* const*, std::size_t ) {
			static_cast< DemosScreen* >( context )->cancel_delete( );
		} );
		event( "folder", []( void* context, const char* const*, std::size_t ) {
			static_cast< DemosScreen* >( context )->open_folder( );
		} );
		event( "back", []( void* context, const char* const*, std::size_t ) {
			static_cast< DemosScreen* >( context )->close( );
		} );
		event( "key", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t key{ };
			std::int32_t shift{ };
			argument_number( arguments, count, shift, 1 );
			if( argument_number( arguments, count, key ) )
				static_cast< DemosScreen* >( context )->key( key, shift != 0 );
		} );

		bound       = bound && ui.add_screen( screen_id, document );
		m_installed = bound;

		return bound;
	}

	void DemosScreen::remove( ) {
		m_watch.remove( );
		if( m_sources.m_events )
			m_sources.m_events->remove_listeners( this );
		if( m_sources.m_ui && m_model != invalid_model ) {
			m_sources.m_ui->close( screen_id );
			m_sources.m_ui->destroy_model( m_model );
		}
		m_model       = invalid_model;
		m_open        = false;
		m_installed   = false;
		m_index_count = 0;
		m_row_count   = 0;
		m_sources     = { };
	}

	bool DemosScreen::open( ) {
		if( !m_installed || !m_enabled.load( std::memory_order_relaxed ) )
			return false;

		m_watch.cancel( );
		read_index( );
		m_confirm      = static_cast< std::int32_t >( confirm_t::none );
		m_searching    = false;
		m_rename_focus = false;
		build( );
		if( m_open )
			return true;

		// a map that starts closes it, so it watches frames only while open.
		m_open = show_screen( *m_sources.m_ui, m_sources.m_events, screen_id, &on_frame, this );

		return m_open;
	}

	void DemosScreen::close( ) {
		m_map_list.close( );
		hide_screen( m_installed && m_open ? m_sources.m_ui : nullptr, m_sources.m_events, screen_id, &on_frame, this );
		m_open = false;
	}

	void DemosScreen::set_badge( const run_mode::badge_t& badge ) {
		if( m_badge.set( badge ) )
			publish( );
	}

	// the store's index and each file's size; the map filter stays when its
	// map still has demos.
	void DemosScreen::read_index( ) {
		const std::string filter = m_map_filter >= 0 && static_cast< std::size_t >( m_map_filter ) < m_maps.size( )
		                               ? m_maps[ static_cast< std::size_t >( m_map_filter ) ]
		                               : std::string{ };
		m_index_count = m_sources.m_store ? m_sources.m_store->demos( nullptr, m_index.data( ), m_index.size( ) ) : 0;
		for( std::size_t entry = 0; entry < m_index_count; ++entry ) {
			std::error_code      error;
			const std::uintmax_t bytes = std::filesystem::file_size(
			    std::filesystem::u8path( m_folder + "/" + m_index[ entry ].m_file ), error );
			m_sizes[ entry ] = error ? missing_file : static_cast< std::int64_t >( bytes );
		}

		m_maps.clear( );
		for( std::size_t entry = 0; entry < m_index_count; ++entry ) {
			if( std::find( m_maps.begin( ), m_maps.end( ), m_index[ entry ].m_map ) == m_maps.end( ) )
				m_maps.emplace_back( m_index[ entry ].m_map );
		}
		std::sort( m_maps.begin( ), m_maps.end( ), []( const std::string& left, const std::string& right ) {
			const std::size_t left_order  = game_order( left.c_str( ) );
			const std::size_t right_order = game_order( right.c_str( ) );
			return left_order != right_order ? left_order < right_order : left < right;
		} );

		const auto found = std::find( m_maps.begin( ), m_maps.end( ), filter );
		m_map_filter =
		    !filter.empty( ) && found != m_maps.end( ) ? static_cast< std::int32_t >( found - m_maps.begin( ) ) : -1;
	}

	// the filtered, sorted rows and the selection's card; the selection
	// stays when it passes the filters, else the top row.
	void DemosScreen::build( ) {
		const char* map = m_map_filter >= 0 ? m_maps[ static_cast< std::size_t >( m_map_filter ) ].c_str( ) : nullptr;
		m_row_count     = build_rows( m_index.data( ), m_sizes.data( ), m_index_count, { map, m_pbs_only, m_search },
		                              m_rows.data( ), m_rows.size( ) );
		sort_rows( m_rows.data( ), m_row_count, m_index.data( ), m_sizes.data( ), static_cast< sort_t >( m_sort ),
		           m_descending );
		m_total = static_cast< std::int32_t >( m_index_count );
		copy_text( m_map_row.m_value, map ? map_display_name( map ) : "All maps" );

		std::size_t pbs{ };
		for( std::size_t entry = 0; entry < m_index_count; ++entry )
			pbs += m_index[ entry ].m_pb ? 1 : 0;
		if( m_index_count == 0 )
			copy_text( m_subtitle, "No demos recorded yet" );
		else
			std::snprintf( m_subtitle, sizeof( m_subtitle ), "%u demos \xC2\xB7 %u personal bests",
			               static_cast< unsigned >( m_index_count ), static_cast< unsigned >( pbs ) );

		std::size_t row = 0;
		while( row < m_row_count && m_rows[ row ].m_index != m_selected )
			++row;
		if( row == m_row_count )
			m_selected = m_row_count > 0 ? m_rows[ 0 ].m_index : -1;

		m_name[ 0 ] = m_file[ 0 ] = m_category[ 0 ] = m_time[ 0 ] = m_date[ 0 ] = m_size[ 0 ] = m_rename[ 0 ] = '\0';
		m_pb = m_missing = false;
		if( m_selected >= 0 ) {
			const demo_t& demo = m_index[ static_cast< std::size_t >( m_selected ) ];
			const auto    size = m_sizes[ static_cast< std::size_t >( m_selected ) ];
			copy_text( m_name, map_display_name( demo.m_map ) );
			copy_text( m_file, demo.m_file );
			copy_text( m_category, demo_category( demo.m_map ) );
			format_demo_time( demo, m_time, sizeof( m_time ) );
			display::format_date( demo.m_recorded_at, m_date, sizeof( m_date ) );
			display::format_size( size, m_size, sizeof( m_size ) );
			m_pb      = demo.m_pb;
			m_missing = size == missing_file;
			demo_name( demo.m_file, m_rename, sizeof( m_rename ) );
		}

		// the card's verification lines come from the file, on a worker;
		// until then each says so.
		const std::string stamp_path = m_selected >= 0 && !m_missing ? m_folder + "/" + m_file : std::string{ };
		if( stamp_path != m_stamp_path ) {
			m_stamp_path = stamp_path;
			m_stamp_reader.request( stamp_path );
			set_lines( m_stamp, stamp_path.empty( ) ? display::missing_text : checking_text );
		}
		m_backdrop.select( m_selected >= 0 ? m_index[ static_cast< std::size_t >( m_selected ) ].m_map : nullptr );
		publish( );
	}

	void DemosScreen::publish( ) {
		if( m_sources.m_ui && m_model != invalid_model )
			m_sources.m_ui->dirty_all( m_model );
	}

	void DemosScreen::select( std::int32_t index ) {
		if( index < 0 || static_cast< std::size_t >( index ) >= m_index_count || index == m_selected )
			return;

		m_selected = index;
		m_confirm  = static_cast< std::int32_t >( confirm_t::none );
		build( );
	}

	void DemosScreen::select_map( std::int32_t map ) {
		if( map < -1 || ( map >= 0 && static_cast< std::size_t >( map ) >= m_maps.size( ) ) || map == m_map_filter )
			return;

		m_map_filter = map;
		m_confirm    = static_cast< std::int32_t >( confirm_t::none );
		build( );
	}

	void DemosScreen::set_pbs_only( bool pbs_only ) {
		if( pbs_only == m_pbs_only )
			return;

		m_pbs_only = pbs_only;
		m_confirm  = static_cast< std::int32_t >( confirm_t::none );
		build( );
	}

	void DemosScreen::search( const char* text ) {
		if( std::strcmp( m_search, text ? text : "" ) == 0 )
			return;

		copy_text( m_search, text ? text : "" );
		m_confirm = static_cast< std::int32_t >( confirm_t::none );
		build( );
	}

	void DemosScreen::sort_by( sort_t sort ) {
		if( sort == static_cast< sort_t >( m_sort ) )
			m_descending = !m_descending;
		else {
			m_sort       = static_cast< std::int32_t >( sort );
			m_descending = sorts_descending( sort );
		}
		build( );
	}

	bool DemosScreen::rename( const char* name ) {
		// Escape in the field sends nothing: it shows the name again.
		if( m_selected < 0 || !name || !name[ 0 ] ) {
			publish( );
			return false;
		}

		const auto selected = static_cast< std::size_t >( m_selected );
		demo_t&    demo     = m_index[ selected ];
		char       target[ max_store_path ];
		const auto refuse = [ this ]( const char* why ) {
			if( m_sources.m_ui )
				m_sources.m_ui->toast( why, toast_t::warning );
			publish( );
			return false;
		};
		if( !rename_target( demo.m_file, name, target, sizeof( target ) ) )
			return refuse( "A demo's name can't start with a dot or use / \\ : * ? \" < > |" );
		if( std::strcmp( target, demo.m_file ) == 0 ) {
			publish( );
			return false;
		}
		if( m_sizes[ selected ] == missing_file )
			return refuse( "The demo's file is missing" );

		// another demo of that name, in the folder or the list; a change of
		// case alone is the same file on Windows.
		namespace fs = std::filesystem;
		std::error_code error;
		const fs::path  from  = fs::u8path( m_folder + "/" + demo.m_file );
		const fs::path  to    = fs::u8path( m_folder + "/" + target );
		bool            taken = !equal_without_case( target, demo.m_file ) && fs::exists( to, error );
		for( std::size_t entry = 0; entry < m_index_count && !taken; ++entry )
			taken = entry != selected && equal_without_case( m_index[ entry ].m_file, target );
		if( taken )
			return refuse( "Another demo already has that name" );

		fs::rename( from, to, error );
		if( error )
			return refuse( "The demo couldn't be renamed" );

		// the index under the new name; the store writes it on its worker.
		if( m_sources.m_store ) {
			demo_t renamed = demo;
			copy_text( renamed.m_file, target );
			m_sources.m_store->forget_demo( demo.m_file );
			m_sources.m_store->record_demo( renamed );
		}
		copy_text( demo.m_file, target );
		build( );
		if( m_sources.m_ui )
			m_sources.m_ui->toast( "Demo renamed", toast_t::success );
		return true;
	}

	bool DemosScreen::play( ) {
		if( m_selected < 0 )
			return false;

		const auto selected = static_cast< std::size_t >( m_selected );
		if( m_sizes[ selected ] == missing_file ) {
			if( m_sources.m_ui )
				m_sources.m_ui->toast( "The demo's file is missing", toast_t::warning );
			return false;
		}

		const demo_t&     demo = m_index[ selected ];
		const std::string path = m_folder + "/" + demo.m_file;
		char              title[ 128 ];
		char              time[ 24 ];
		format_demo_time( demo, time, sizeof( time ) );
		std::snprintf( title, sizeof( title ), demo.m_pb ? "%s \xC2\xB7 %s \xC2\xB7 personal best" : "%s \xC2\xB7 %s",
		               map_display_name( demo.m_map ), time );
		if( !m_watch.play( path.c_str( ), title ) ) {
			if( m_sources.m_ui )
				m_sources.m_ui->toast( "The demo couldn't play", toast_t::info );
			return false;
		}

		// out of the way while it plays; the watch brings it back once it ended.
		close( );
		return true;
	}

	void DemosScreen::request_delete( ) {
		if( m_selected < 0 )
			return;

		const auto    selected = static_cast< std::size_t >( m_selected );
		const demo_t& demo     = m_index[ selected ];
		const auto    step     = static_cast< confirm_t >( m_confirm );
		if( step == confirm_t::none || ( step == confirm_t::ask && demo.m_pb ) ) {
			m_confirm = static_cast< std::int32_t >( step == confirm_t::none ? confirm_t::ask : confirm_t::ask_pb );
			publish( );
			return;
		}

		m_confirm                      = static_cast< std::int32_t >( confirm_t::none );
		const demos_actions_t& actions = m_sources.m_actions;
		if( !actions.m_delete || !actions.m_delete( actions.m_context, demo.m_file ) ) {
			if( m_sources.m_ui )
				m_sources.m_ui->toast( "The demo couldn't be deleted", toast_t::warning );
			publish( );
			return;
		}

		// the store forgets it on its worker, so its index may still hold it
		// for a moment: it leaves this list now, and the next row is selected.
		std::size_t row = 0;
		while( row < m_row_count && m_rows[ row ].m_index != m_selected )
			++row;
		// rows are in index order: the one after moves up a place, the one before stays.
		const std::int32_t next = row + 1 < m_row_count ? m_rows[ row + 1 ].m_index - 1
		                                                : ( row > 0 ? m_rows[ row - 1 ].m_index : -1 );
		std::move( m_index.begin( ) + static_cast< std::ptrdiff_t >( selected ) + 1,
		           m_index.begin( ) + static_cast< std::ptrdiff_t >( m_index_count ),
		           m_index.begin( ) + static_cast< std::ptrdiff_t >( selected ) );
		std::move( m_sizes.begin( ) + static_cast< std::ptrdiff_t >( selected ) + 1,
		           m_sizes.begin( ) + static_cast< std::ptrdiff_t >( m_index_count ),
		           m_sizes.begin( ) + static_cast< std::ptrdiff_t >( selected ) );
		--m_index_count;
		m_selected = next;
		build( );
		if( m_sources.m_ui )
			m_sources.m_ui->toast( "Demo deleted", toast_t::success );
	}

	void DemosScreen::cancel_delete( ) {
		if( m_confirm == static_cast< std::int32_t >( confirm_t::none ) )
			return;

		m_confirm = static_cast< std::int32_t >( confirm_t::none );
		publish( );
	}

	bool DemosScreen::open_folder( ) {
		const demos_actions_t& actions = m_sources.m_actions;

		return actions.m_open_folder && actions.m_open_folder( actions.m_context, m_folder.c_str( ) );
	}

	bool DemosScreen::play_file( const char* file ) {
		if( !m_installed || !file )
			return false;

		read_index( );
		for( std::size_t entry = 0; entry < m_index_count; ++entry ) {
			if( std::strcmp( m_index[ entry ].m_file, file ) == 0 ) {
				m_map_filter = -1;
				m_pbs_only   = false;
				m_selected   = static_cast< std::int32_t >( entry );
				build( );
				return play( );
			}
		}

		return false;
	}

	// moves the selection by rows, stopping at the first and the last.
	void DemosScreen::move_selection( std::int32_t step ) {
		if( m_row_count == 0 )
			return;

		std::size_t row = 0;
		while( row < m_row_count && m_rows[ row ].m_index != m_selected )
			++row;
		const auto last   = static_cast< std::int64_t >( m_row_count ) - 1;
		const auto from   = row < m_row_count ? static_cast< std::int64_t >( row ) : 0;
		const auto target = std::clamp< std::int64_t >( from + step, 0, last );
		select( m_rows[ static_cast< std::size_t >( target ) ].m_index );
	}

	void DemosScreen::key( std::int32_t key, bool shift ) {
		// typing in the search field: its letters and caret keys are its own.
		if( m_searching && key != ui_key::up && key != ui_key::down && key != ui_key::page_up &&
		    key != ui_key::page_down && key != ui_key::enter && key != ui_key::escape )
			return;

		switch( key ) {
		case ui_key::up:
			move_selection( -1 );
			break;
		case ui_key::down:
			move_selection( 1 );
			break;
		case ui_key::page_up:
			move_selection( -page_rows );
			break;
		case ui_key::page_down:
			move_selection( page_rows );
			break;
		case ui_key::home:
			move_selection( -static_cast< std::int32_t >( max_listed ) );
			break;
		case ui_key::end:
			move_selection( static_cast< std::int32_t >( max_listed ) );
			break;
		case ui_key::left:
			select_map( m_map_filter >= 0 ? m_map_filter - 1 : static_cast< std::int32_t >( m_maps.size( ) ) - 1 );
			break;
		case ui_key::right:
			select_map( m_map_filter + 1 < static_cast< std::int32_t >( m_maps.size( ) ) ? m_map_filter + 1 : -1 );
			break;
		case ui_key::m:
			m_map_list.open( 0 );
			break;
		case ui_key::s:
			sort_by( shift ? static_cast< sort_t >( m_sort )
			               : static_cast< sort_t >( ( m_sort + 1 ) % static_cast< std::int32_t >( sort_t::count ) ) );
			break;
		case ui_key::p:
			set_pbs_only( !m_pbs_only );
			break;
		case ui_key::f2:
			if( m_selected >= 0 && !m_missing ) {
				m_rename_focus = true;
				publish( );
			}
			break;
		case ui_key::enter:
			play( );
			break;
		case ui_key::del:
			request_delete( );
			break;
		case ui_key::o:
			open_folder( );
			break;
		case ui_key::escape:
			if( m_confirm != static_cast< std::int32_t >( confirm_t::none ) )
				cancel_delete( );
			else
				close( );
			break;
		default:
			break;
		}
	}

	// only while open: a map that runs or the switch going off closes it, and
	// a quick run of selections shows its last map's picture once it settles.
	void DemosScreen::on_frame( void* context, const frame_event_t& event ) {
		auto* screen = static_cast< DemosScreen* >( context );
		if( !screen->m_enabled.load( std::memory_order_relaxed ) || map_started( event ) ) {
			screen->close( );
			return;
		}
		// both run every frame: the backdrop's tween and the verification read.
		const bool backdrop = screen->m_backdrop.tick( event.m_frame_time );
		const bool stamp    = screen->m_stamp_reader.poll( screen->m_stamp );
		if( stamp )
			fill_missing_lines( screen->m_stamp );
		if( backdrop || stamp )
			screen->publish( );
	}
}
