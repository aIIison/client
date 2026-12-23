#include "demos_screen.h"

#include "callback.h"
#include "display_format.h"
#include "game_maps.h"
#include "screen_input.h"
#include "text.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <system_error>

// the Demos screen: shows the index, and plays, renames and deletes the selected demo.
namespace p2sr::demos {
	namespace {
		namespace fs = std::filesystem;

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

		// the rows Page Up and Page Down move by.
		constexpr std::int32_t page_rows{ 8 };
	}

	// -- the card's verification lines --

	namespace {
		// what they say while the file is read.
		constexpr const char* checking_text{ "Checking\xE2\x80\xA6" };

		// every line says the same.
		void set_lines( stamp_summary_t& summary, const char* text ) noexcept {
			summary = { };
			copy_text( summary.m_plugins, text );
			copy_text( summary.m_client, text );
			copy_text( summary.m_settings, text );
			copy_text( summary.m_files, text );
			copy_text( summary.m_timer, text );
			copy_text( summary.m_signature, text );
		}

		template < std::size_t size >
		void fill_missing( char ( &line )[ size ] ) noexcept {
			if( !line[ 0 ] )
				copy_text( line, display::missing_text );
		}
	}

	void fill_missing_lines( stamp_summary_t& summary ) noexcept {
		fill_missing( summary.m_plugins );
		fill_missing( summary.m_client );
		fill_missing( summary.m_settings );
		fill_missing( summary.m_files );
		fill_missing( summary.m_signature );
		fill_missing( summary.m_timer );
	}

	// -- installing --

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

		// playing a demo, and coming back after it.
		boards::DemoWatch::sources_t watch{ };
		watch.m_events  = m_sources.m_events;
		watch.m_play    = member_callback< &DemosScreen::play_path >;
		watch.m_back    = member_callback< &DemosScreen::open >;
		watch.m_context = this;
		m_watch.install( watch );

		// the document and what it shows.
		Ui& ui  = *m_sources.m_ui;
		m_model = ui.create_model( model_name );

		if( m_model == invalid_model )
			return false;

		model_binder_t bind{ ui, m_model, this };
		bind_values( bind );
		bind_card( bind );
		bind_map_list( bind );
		bind_events( bind );
		m_installed = bind.m_bound && ui.add_screen( screen_id, document );

		return m_installed;
	}

	// the list, its filters and its order.
	void DemosScreen::bind_values( model_binder_t& bind ) {
		bind.also( m_badge.bind( bind.m_ui, m_model ) );
		bind.also( m_backdrop.bind( bind.m_ui, m_model ) );
		bind.value( "subtitle", m_subtitle );
		bind.value( "map_filter", m_map_filter );
		bind.value( "search", m_search );
		bind.value( "sort", m_sort );
		bind.value( "descending", m_descending );
		bind.value( "rename_name", m_rename );
		bind.value( "rename_focus", m_rename_focus );
		bind.value( "pbs_only", m_pbs_only );
		bind.value( "total", m_total );
		bind.value( "selected", m_selected );
		bind.value( "confirm", m_confirm );
		bind.value( "can_open_folder", m_can_open_folder );
	}

	// the selected demo's card with its verification lines, and the rows.
	void DemosScreen::bind_card( model_binder_t& bind ) {
		bind.value( "name", m_name );
		bind.value( "file", m_file );
		bind.value( "category", m_category );
		bind.value( "time", m_time );
		bind.value( "date", m_date );
		bind.value( "file_size", m_size );
		bind.value( "pb", m_pb );
		bind.value( "missing", m_missing );

		// what its stamps say.
		bind.value( "stamp_verdict", m_stamp.m_verdict );
		bind.value( "stamp_plugins", m_stamp.m_plugins );
		bind.value( "stamp_client", m_stamp.m_client );
		bind.value( "stamp_settings", m_stamp.m_settings );
		bind.value( "stamp_files", m_stamp.m_files );
		bind.value( "stamp_timer", m_stamp.m_timer );
		bind.value( "stamp_signed", m_stamp.m_signed );
		bind.value( "stamp_signature", m_stamp.m_signature );

		bind.list( "rows", row_fields, m_rows.data( ), m_row_count );
	}

	// the map filter: a dropdown of every map with demos, All maps first.
	void DemosScreen::bind_map_list( model_binder_t& bind ) {
		Dropdown::source_t maps{ };
		maps.m_fill    = member_callback< &DemosScreen::fill_maps >;
		maps.m_pick    = member_callback< &DemosScreen::pick_map >;
		maps.m_step    = member_callback< &DemosScreen::step_map >;
		maps.m_context = this;

		bind.list( "map_rows", map_row_fields, &m_map_row, m_map_row_count );
		bind.also( m_map_list.bind( bind.m_ui, m_model, maps ) );
	}

	void DemosScreen::bind_events( model_binder_t& bind ) {
		bind.event< &DemosScreen::select >( "pick" );
		bind.event( "search", []( void* context, const char* const* arguments, std::size_t count ) {
			static_cast< DemosScreen* >( context )->search( count > 0 ? arguments[ 0 ] : "" );
		} );
		bind.event< &DemosScreen::focus_search >( "searching" );
		bind.event< &DemosScreen::sort_column >( "sort" );
		bind.event( "rename", []( void* context, const char* const* arguments, std::size_t count ) {
			static_cast< DemosScreen* >( context )->rename( count > 0 ? arguments[ 0 ] : "" );
		} );
		bind.event< &DemosScreen::leave_rename >( "rename_left" );
		bind.event< &DemosScreen::show_pbs_only >( "pbs_only" );
		bind.event< &DemosScreen::play >( "play" );
		bind.event< &DemosScreen::request_delete >( "delete" );
		bind.event< &DemosScreen::cancel_delete >( "cancel" );
		bind.event< &DemosScreen::open_folder >( "folder" );
		bind.event< &DemosScreen::close >( "back" );
		bind.event( "key", &on_key );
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

	// -- opening and closing --

	bool DemosScreen::open( ) {
		if( !m_installed || !m_enabled.load( std::memory_order_relaxed ) )
			return false;

		// a demo it still waits for doesn't bring it back any more.
		m_watch.cancel( );

		// the list as it is now, with nothing half done.
		read_index( );
		ask( confirm_t::none );
		m_searching    = false;
		m_rename_focus = false;
		build( );

		if( m_open )
			return true;

		// a map that starts closes it, so it watches frames only while open.
		m_open = show_screen( *m_sources.m_ui, m_sources.m_events, screen_id, member_callback< &DemosScreen::on_frame >,
		                      this );

		return m_open;
	}

	void DemosScreen::close( ) {
		m_map_list.close( );
		hide_screen( m_installed && m_open ? m_sources.m_ui : nullptr, m_sources.m_events, screen_id,
		             member_callback< &DemosScreen::on_frame >, this );
		m_open = false;
	}

	void DemosScreen::set_badge( const run_mode::badge_t& badge ) {
		if( m_badge.set( badge ) )
			publish( );
	}

	// only while open: a map that runs or the switch going off closes it, and a quick run of selections shows its
	// last map's picture once it settles.
	void DemosScreen::on_frame( const frame_event_t& event ) {
		if( !m_enabled.load( std::memory_order_relaxed ) || map_started( event ) ) {
			close( );
			return;
		}

		// both run every frame: the backdrop's tween and the verification read.
		const bool backdrop = m_backdrop.tick( event.m_frame_time );
		const bool stamp    = m_stamp_reader.poll( m_stamp );

		if( stamp )
			fill_missing_lines( m_stamp );

		if( backdrop || stamp )
			publish( );
	}

	// -- reading the index --

	// the store's index and each file's size; the map filter stays when its map still has demos.
	void DemosScreen::read_index( ) {
		// the filter's map by name: its place in the list may change.
		const bool        filtered = m_map_filter >= 0 && static_cast< std::size_t >( m_map_filter ) < m_maps.size( );
		const std::string filter   = filtered ? m_maps[ static_cast< std::size_t >( m_map_filter ) ] : std::string{ };

		m_index_count = m_sources.m_store ? m_sources.m_store->demos( nullptr, m_index.data( ), m_index.size( ) ) : 0;
		read_sizes( );
		list_maps( );

		const auto found = std::find( m_maps.begin( ), m_maps.end( ), filter );
		const bool kept  = !filter.empty( ) && found != m_maps.end( );
		m_map_filter     = kept ? static_cast< std::int32_t >( found - m_maps.begin( ) ) : -1;
	}

	void DemosScreen::read_sizes( ) {
		for( std::size_t entry = 0; entry < m_index_count; ++entry ) {
			const std::string path = m_folder + "/" + m_index[ entry ].m_file;

			std::error_code      error;
			const std::uintmax_t bytes = fs::file_size( fs::u8path( path ), error );
			m_sizes[ entry ]           = error ? missing_file : static_cast< std::int64_t >( bytes );
		}
	}

	namespace {
		// maps the game doesn't know come last, by name.
		bool plays_before( const std::string& left, const std::string& right ) noexcept {
			const std::size_t left_order  = game_order( left.c_str( ) );
			const std::size_t right_order = game_order( right.c_str( ) );

			return left_order != right_order ? left_order < right_order : left < right;
		}
	}

	// each map of the index once, in the game's order.
	void DemosScreen::list_maps( ) {
		m_maps.clear( );

		for( std::size_t entry = 0; entry < m_index_count; ++entry ) {
			if( std::find( m_maps.begin( ), m_maps.end( ), m_index[ entry ].m_map ) == m_maps.end( ) )
				m_maps.emplace_back( m_index[ entry ].m_map );
		}

		std::sort( m_maps.begin( ), m_maps.end( ), &plays_before );
	}

	// -- what is shown --

	// the filtered, sorted rows and the selection's card.
	void DemosScreen::build( ) {
		const char* map = m_map_filter >= 0 ? m_maps[ static_cast< std::size_t >( m_map_filter ) ].c_str( ) : nullptr;

		// the rows.
		row_filter_t filter{ };
		filter.m_map      = map;
		filter.m_pbs_only = m_pbs_only;
		filter.m_search   = m_search;

		m_row_count = build_rows( m_index.data( ), m_sizes.data( ), m_index_count, filter, m_rows.data( ),
		                          m_rows.size( ) );
		sort_rows( m_rows.data( ), m_row_count, m_index.data( ), m_sizes.data( ), sort( ), m_descending );

		// what stands above them.
		m_total = static_cast< std::int32_t >( m_index_count );
		copy_text( m_map_row.m_value, map ? map_display_name( map ) : "All maps" );
		write_subtitle( );

		// the selection stays when it passes the filters, else the top row.
		if( selected_row( ) == m_row_count )
			m_selected = m_row_count > 0 ? m_rows[ 0 ].m_index : -1;

		write_card( );
		read_stamp( );
		m_backdrop.select( m_selected >= 0 ? demo( m_selected ).m_map : nullptr );
		publish( );
	}

	void DemosScreen::write_subtitle( ) {
		if( m_index_count == 0 ) {
			copy_text( m_subtitle, "No demos recorded yet" );
			return;
		}

		std::size_t pbs{ };

		for( std::size_t entry = 0; entry < m_index_count; ++entry )
			pbs += m_index[ entry ].m_pb ? 1 : 0;

		std::snprintf( m_subtitle, sizeof( m_subtitle ), "%u demos \xC2\xB7 %u personal bests",
		               static_cast< unsigned >( m_index_count ), static_cast< unsigned >( pbs ) );
	}

	// the selected demo's card; empty without one.
	void DemosScreen::write_card( ) {
		m_name[ 0 ] = m_file[ 0 ] = m_category[ 0 ] = m_time[ 0 ] = m_date[ 0 ] = m_size[ 0 ] = m_rename[ 0 ] = '\0';
		m_pb = m_missing = false;

		if( m_selected < 0 )
			return;

		const demo_t&      chosen = demo( m_selected );
		const std::int64_t size   = m_sizes[ static_cast< std::size_t >( m_selected ) ];

		copy_text( m_name, map_display_name( chosen.m_map ) );
		copy_text( m_file, chosen.m_file );
		copy_text( m_category, demo_category( chosen.m_map ) );
		format_demo_time( chosen, m_time, sizeof( m_time ) );
		display::format_date( chosen.m_recorded_at, m_date, sizeof( m_date ) );
		display::format_size( size, m_size, sizeof( m_size ) );
		m_pb      = chosen.m_pb;
		m_missing = size == missing_file;
		demo_name( chosen.m_file, m_rename, sizeof( m_rename ) );
	}

	// the card's verification lines come from the file, on a worker; until then each says so.
	void DemosScreen::read_stamp( ) {
		const std::string path = m_selected >= 0 && !m_missing ? m_folder + "/" + m_file : std::string{ };

		if( path == m_stamp_path )
			return;

		m_stamp_path = path;
		m_stamp_reader.request( path );
		set_lines( m_stamp, path.empty( ) ? display::missing_text : checking_text );
	}

	void DemosScreen::publish( ) {
		if( m_sources.m_ui && m_model != invalid_model )
			m_sources.m_ui->dirty_all( m_model );
	}

	void DemosScreen::notify( const char* text, toast_t kind ) {
		if( m_sources.m_ui )
			m_sources.m_ui->toast( text, kind );
	}

	// -- the selection --

	void DemosScreen::select( std::int32_t index ) {
		if( index < 0 || static_cast< std::size_t >( index ) >= m_index_count || index == m_selected )
			return;

		m_selected = index;
		ask( confirm_t::none );
		build( );
	}

	std::size_t DemosScreen::selected_row( ) const noexcept {
		std::size_t row = 0;

		while( row < m_row_count && m_rows[ row ].m_index != m_selected )
			++row;

		return row;
	}

	// moves the selection by rows, stopping at the first and the last.
	void DemosScreen::move_selection( std::int32_t step ) {
		if( m_row_count == 0 )
			return;

		const std::size_t row = selected_row( );

		const auto last   = static_cast< std::int64_t >( m_row_count ) - 1;
		const auto from   = row < m_row_count ? static_cast< std::int64_t >( row ) : 0;
		const auto target = std::clamp< std::int64_t >( from + step, 0, last );

		select( m_rows[ static_cast< std::size_t >( target ) ].m_index );
	}

	// -- the filters and the order --

	void DemosScreen::select_map( std::int32_t map ) {
		if( map < -1 || map >= static_cast< std::int32_t >( m_maps.size( ) ) || map == m_map_filter )
			return;

		m_map_filter = map;
		ask( confirm_t::none );
		build( );
	}

	bool DemosScreen::fill_maps( std::int32_t, Dropdown& list ) const {
		list.add( "All maps", m_map_filter < 0 );

		for( std::size_t map = 0; map < m_maps.size( ); ++map )
			list.add( map_display_name( m_maps[ map ].c_str( ) ), static_cast< std::int32_t >( map ) == m_map_filter );

		return true;
	}

	// the list's first entry is All maps.
	void DemosScreen::pick_map( std::int32_t, std::size_t entry ) {
		select_map( static_cast< std::int32_t >( entry ) - 1 );
	}

	void DemosScreen::step_map( std::int32_t, std::int32_t direction ) {
		key( direction < 0 ? ui_key::left : ui_key::right );
	}

	void DemosScreen::set_pbs_only( bool pbs_only ) {
		if( pbs_only == m_pbs_only )
			return;

		m_pbs_only = pbs_only;
		ask( confirm_t::none );
		build( );
	}

	void DemosScreen::show_pbs_only( std::int32_t on ) {
		set_pbs_only( on != 0 );
	}

	void DemosScreen::search( const char* text ) {
		if( !text )
			text = "";

		if( std::strcmp( m_search, text ) == 0 )
			return;

		copy_text( m_search, text );
		ask( confirm_t::none );
		build( );
	}

	void DemosScreen::focus_search( std::int32_t focused ) {
		m_searching = focused != 0;
	}

	void DemosScreen::sort_by( sort_t column ) {
		if( column == sort( ) ) {
			m_descending = !m_descending;
		}
		else {
			m_sort       = static_cast< std::int32_t >( column );
			m_descending = sorts_descending( column );
		}

		build( );
	}

	void DemosScreen::sort_column( std::int32_t column ) {
		if( column >= 0 && column < static_cast< std::int32_t >( sort_t::count ) )
			sort_by( static_cast< sort_t >( column ) );
	}

	// -- playing --

	bool DemosScreen::play( ) {
		if( m_selected < 0 )
			return false;

		if( m_sizes[ static_cast< std::size_t >( m_selected ) ] == missing_file ) {
			notify( "The demo's file is missing", toast_t::warning );
			return false;
		}

		// what the playback controls call it.
		const demo_t&     chosen = demo( m_selected );
		const std::string path   = m_folder + "/" + chosen.m_file;
		char              title[ 128 ];
		char              time[ 24 ];

		format_demo_time( chosen, time, sizeof( time ) );
		std::snprintf( title, sizeof( title ), chosen.m_pb ? "%s \xC2\xB7 %s \xC2\xB7 personal best" : "%s \xC2\xB7 %s",
		               map_display_name( chosen.m_map ), time );

		if( !m_watch.play( path.c_str( ), title ) ) {
			notify( "The demo couldn't play", toast_t::info );
			return false;
		}

		// out of the way while it plays; the watch brings it back once it ended.
		close( );

		return true;
	}

	bool DemosScreen::play_path( const char* path, const char* title ) {
		const demos_actions_t& actions = m_sources.m_actions;

		return actions.m_play && actions.m_play( actions.m_context, path, title );
	}

	bool DemosScreen::play_file( const char* file ) {
		if( !m_installed || !file )
			return false;

		read_index( );

		for( std::size_t entry = 0; entry < m_index_count; ++entry ) {
			if( std::strcmp( m_index[ entry ].m_file, file ) != 0 )
				continue;

			// no filter may hide it.
			m_map_filter = -1;
			m_pbs_only   = false;
			m_selected   = static_cast< std::int32_t >( entry );
			build( );

			return play( );
		}

		return false;
	}

	// -- renaming --

	void DemosScreen::start_rename( ) {
		if( m_selected < 0 || m_missing )
			return;

		m_rename_focus = true;
		publish( );
	}

	void DemosScreen::leave_rename( ) {
		if( !m_rename_focus )
			return;

		m_rename_focus = false;
		publish( );
	}

	bool DemosScreen::rename( const char* name ) {
		// Escape in the field sends nothing: it shows the name again.
		if( m_selected < 0 || !name || !name[ 0 ] ) {
			publish( );
			return false;
		}

		const auto selected = static_cast< std::size_t >( m_selected );
		demo_t&    chosen   = m_index[ selected ];
		char       target[ max_store_path ];

		// a name a file can have, and a new one.
		if( !rename_target( chosen.m_file, name, target, sizeof( target ) ) )
			return refuse_rename( "A demo's name can't start with a dot or use / \\ : * ? \" < > |" );

		if( std::strcmp( target, chosen.m_file ) == 0 ) {
			publish( );
			return false;
		}

		if( m_sizes[ selected ] == missing_file )
			return refuse_rename( "The demo's file is missing" );

		if( name_taken( target, selected ) )
			return refuse_rename( "Another demo already has that name" );

		// the file.
		const std::string from = m_folder + "/" + chosen.m_file;
		const std::string to   = m_folder + "/" + target;
		std::error_code   error;
		fs::rename( fs::u8path( from ), fs::u8path( to ), error );

		if( error )
			return refuse_rename( "The demo couldn't be renamed" );

		// the index under the new name; the store writes it on its worker.
		if( m_sources.m_store ) {
			demo_t renamed = chosen;
			copy_text( renamed.m_file, target );
			m_sources.m_store->forget_demo( chosen.m_file );
			m_sources.m_store->record_demo( renamed );
		}

		// the list.
		copy_text( chosen.m_file, target );
		build( );
		notify( "Demo renamed", toast_t::success );

		return true;
	}

	// does another demo than the entry except have that name, in the folder or the list?
	bool DemosScreen::name_taken( const char* file, std::size_t except ) const {
		std::error_code error;

		// a change of case alone is the same file on Windows.
		if( !equal_without_case( file, m_index[ except ].m_file ) &&
		    fs::exists( fs::u8path( m_folder + "/" + file ), error ) )
			return true;

		for( std::size_t entry = 0; entry < m_index_count; ++entry ) {
			if( entry != except && equal_without_case( m_index[ entry ].m_file, file ) )
				return true;
		}

		return false;
	}

	bool DemosScreen::refuse_rename( const char* why ) {
		notify( why, toast_t::warning );
		publish( );

		return false;
	}

	// -- deleting --

	void DemosScreen::ask( confirm_t step ) noexcept {
		m_confirm = static_cast< std::int32_t >( step );
	}

	void DemosScreen::request_delete( ) {
		if( m_selected < 0 )
			return;

		// ask first, and once more for a PB.
		const demo_t& chosen = demo( m_selected );

		if( confirm( ) == confirm_t::none ) {
			ask( confirm_t::ask );
			publish( );
			return;
		}

		if( confirm( ) == confirm_t::ask && chosen.m_pb ) {
			ask( confirm_t::ask_pb );
			publish( );
			return;
		}

		ask( confirm_t::none );

		const demos_actions_t& actions = m_sources.m_actions;

		if( !actions.m_delete || !actions.m_delete( actions.m_context, chosen.m_file ) ) {
			notify( "The demo couldn't be deleted", toast_t::warning );
			publish( );
			return;
		}

		// the store forgets it on its worker, so its index may still hold it for a moment: it leaves this list now.
		drop_selected( );
		build( );
		notify( "Demo deleted", toast_t::success );
	}

	void DemosScreen::drop_selected( ) {
		// the row below is selected next, else the one above. this takes the rows to be in index order: the entry
		// after moves up a place, the one before stays.
		const std::size_t row  = selected_row( );
		std::int32_t      next = -1;

		if( row + 1 < m_row_count )
			next = m_rows[ row + 1 ].m_index - 1;
		else if( row > 0 )
			next = m_rows[ row - 1 ].m_index;

		// the entries after it close the gap.
		const auto at  = static_cast< std::ptrdiff_t >( m_selected );
		const auto end = static_cast< std::ptrdiff_t >( m_index_count );
		std::move( m_index.begin( ) + at + 1, m_index.begin( ) + end, m_index.begin( ) + at );
		std::move( m_sizes.begin( ) + at + 1, m_sizes.begin( ) + end, m_sizes.begin( ) + at );
		--m_index_count;

		m_selected = next;
	}

	void DemosScreen::cancel_delete( ) {
		if( confirm( ) == confirm_t::none )
			return;

		ask( confirm_t::none );
		publish( );
	}

	bool DemosScreen::open_folder( ) {
		const demos_actions_t& actions = m_sources.m_actions;

		return actions.m_open_folder && actions.m_open_folder( actions.m_context, m_folder.c_str( ) );
	}

	// -- the keyboard --

	namespace {
		// the keys that act while the search field has the focus: its letters and caret keys are its own.
		bool acts_in_search( std::int32_t key ) noexcept {
			switch( key ) {
			case ui_key::up:
			case ui_key::down:
			case ui_key::page_up:
			case ui_key::page_down:
			case ui_key::enter:
			case ui_key::escape:
				return true;
			default:
				return false;
			}
		}
	}

	void DemosScreen::on_key( void* context, const char* const* arguments, std::size_t count ) {
		std::int32_t key{ };
		std::int32_t shift{ };

		argument_number( arguments, count, shift, 1 );

		if( argument_number( arguments, count, key ) )
			static_cast< DemosScreen* >( context )->key( key, shift != 0 );
	}

	void DemosScreen::key( std::int32_t key, bool shift ) {
		if( m_searching && !acts_in_search( key ) )
			return;

		constexpr auto all_rows = static_cast< std::int32_t >( max_listed );
		constexpr auto columns  = static_cast< std::int32_t >( sort_t::count );
		const auto     maps     = static_cast< std::int32_t >( m_maps.size( ) );

		switch( key ) {
		// the selection.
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
			move_selection( -all_rows );
			break;
		case ui_key::end:
			move_selection( all_rows );
			break;

		// the map filter, round and round, with All maps at -1.
		case ui_key::left:
			select_map( m_map_filter >= 0 ? m_map_filter - 1 : maps - 1 );
			break;
		case ui_key::right:
			select_map( m_map_filter + 1 < maps ? m_map_filter + 1 : -1 );
			break;
		case ui_key::m:
			m_map_list.open( 0 );
			break;

		// the order, and PBs only.
		case ui_key::s:
			sort_by( static_cast< sort_t >( shift ? m_sort : ( m_sort + 1 ) % columns ) );
			break;
		case ui_key::p:
			set_pbs_only( !m_pbs_only );
			break;

		// the selected demo.
		case ui_key::f2:
			start_rename( );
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
			if( confirm( ) != confirm_t::none )
				cancel_delete( );
			else
				close( );

			break;

		default:
			break;
		}
	}
}
