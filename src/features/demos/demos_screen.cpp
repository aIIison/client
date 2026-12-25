#include "demos_screen.h"

#include "callback.h"
#include "demos.h"
#include "display_format.h"
#include "game_maps.h"
#include "screen_input.h"
#include "text.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <set>
#include <system_error>

// the Demos screen: shows the index and plays the selected demo (renaming and deleting: demos_screen_files.cpp).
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
		    { "last_part", ui_value_t::toggle, offsetof( demo_row_t, m_last_part ), 0 },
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

		// what is listed has its buffers from here on, so opening never grows them.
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
		bind.value( "in_run", m_in_run );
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

	// all of it, though the list ends at the newest ones: after a delete, older demos move up.
	void DemosScreen::read_index( ) {
		m_index.clear( );

		// the question was about a demo of the last list.
		ask( confirm_t::none );

		if( m_sources.m_store )
			m_index = stored_demos( *m_sources.m_store );

		list_newest( );
	}

	void DemosScreen::list_newest( ) {
		m_index_count = std::min( m_index.size( ), max_listed );

		for( std::size_t entry = 0; entry < m_index_count; ++entry )
			m_sizes[ entry ] = file_size( m_index[ entry ] );

		list_maps( );
	}

	std::int64_t DemosScreen::file_size( const demo_t& demo ) const {
		const std::string    path = m_folder + "/" + demo.m_file;
		std::error_code      error;
		const std::uintmax_t bytes = fs::file_size( fs::u8path( path ), error );

		return error ? missing_file : static_cast< std::int64_t >( bytes );
	}

	namespace {
		// says which of two maps comes first.
		struct map_order_t {
			const workshop::map_names_t& m_names;

			bool operator( )( const std::string& left, const std::string& right ) const {
				const std::size_t left_order  = game_order( left.c_str( ) );
				const std::size_t right_order = game_order( right.c_str( ) );

				if( left_order != right_order )
					return left_order < right_order;

				// maps the game doesn't know come last, by the names they show; two with the same one stay apart.
				const int by_name = m_names.shown( left.c_str( ) ).compare( m_names.shown( right.c_str( ) ) );

				return by_name != 0 ? by_name < 0 : left < right;
			}
		};
	}

	// each listed demo's map once, in the game's order; the map filter stays when its map still has demos.
	void DemosScreen::list_maps( ) {
		// the filter's map by name: its place in the list may change.
		const bool        filtered = m_map_filter >= 0 && static_cast< std::size_t >( m_map_filter ) < m_maps.size( );
		const std::string filter   = filtered ? m_maps[ static_cast< std::size_t >( m_map_filter ) ] : std::string{ };

		m_maps.clear( );

		for( std::size_t entry = 0; entry < m_index_count; ++entry ) {
			if( std::find( m_maps.begin( ), m_maps.end( ), m_index[ entry ].m_map ) == m_maps.end( ) )
				m_maps.emplace_back( m_index[ entry ].m_map );
		}

		std::sort( m_maps.begin( ), m_maps.end( ), map_order_t{ m_sources.m_names } );

		const auto found = std::find( m_maps.begin( ), m_maps.end( ), filter );
		const bool kept  = !filter.empty( ) && found != m_maps.end( );
		m_map_filter     = kept ? static_cast< std::int32_t >( found - m_maps.begin( ) ) : -1;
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
		filter.m_names    = m_sources.m_names;

		m_row_count = build_rows( m_index.data( ), m_sizes.data( ), m_index_count, filter, m_rows.data( ),
		                          m_rows.size( ) );
		sort_rows( m_rows.data( ), m_row_count, m_index.data( ), m_sizes.data( ), sort( ), m_descending );

		// what stands above them.
		m_total = static_cast< std::int32_t >( m_index_count );
		copy_text( m_map_row.m_value, map ? m_sources.m_names.shown( map ) : "All maps" );
		write_subtitle( );

		// the selection stays when it passes the filters, else the top row.
		if( selected_row( ) == m_row_count )
			set_selected( m_row_count > 0 ? m_rows[ 0 ].m_index : -1 );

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

		// a run is one personal best, however many demos it has.
		std::set< std::string > pbs;

		for( std::size_t entry = 0; entry < m_index_count; ++entry ) {
			if( m_index[ entry ].m_pb )
				pbs.insert( attempt_of( m_index[ entry ].m_file ) );
		}

		const char* newest = m_index.size( ) > m_index_count ? "The newest " : "";
		const char* demos  = m_index_count == 1 ? "demo" : "demos";
		const char* plural = pbs.size( ) == 1 ? "" : "s";
		std::snprintf( m_subtitle, sizeof( m_subtitle ), "%s%u %s \xC2\xB7 %u personal best%s", newest,
		               static_cast< unsigned >( m_index_count ), demos, static_cast< unsigned >( pbs.size( ) ), plural );
	}

	// the selected demo's card; empty without one.
	void DemosScreen::write_card( ) {
		m_name[ 0 ] = m_file[ 0 ] = m_category[ 0 ] = m_time[ 0 ] = m_date[ 0 ] = m_size[ 0 ] = m_rename[ 0 ] = '\0';
		m_pb = m_in_run = m_missing = false;

		if( m_selected < 0 )
			return;

		const demo_t&      chosen = demo( m_selected );
		const std::int64_t size   = m_sizes[ static_cast< std::size_t >( m_selected ) ];

		copy_text( m_name, m_sources.m_names.shown( chosen.m_map ) );
		copy_text( m_file, chosen.m_file );
		std::snprintf( m_category, sizeof( m_category ), "%s%s", demo_category( chosen ),
		               shows_last_part( chosen ) ? " \xC2\xB7 last part only" : "" );
		format_demo_time( chosen, m_time, sizeof( m_time ) );
		display::format_date( chosen.m_recorded_at, m_date, sizeof( m_date ) );
		display::format_size( size, m_size, sizeof( m_size ) );
		m_pb      = chosen.m_pb;
		m_in_run  = run_demo( chosen.m_file );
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

	// a question is about the selected demo, so it never outlives the selection.
	void DemosScreen::set_selected( std::int32_t index ) {
		if( index == m_selected )
			return;

		m_selected = index;
		ask( confirm_t::none );
	}

	void DemosScreen::select( std::int32_t index ) {
		if( index < 0 || static_cast< std::size_t >( index ) >= m_index_count || index == m_selected )
			return;

		set_selected( index );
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
			list.add( m_sources.m_names.shown( m_maps[ map ].c_str( ) ).c_str( ), static_cast< std::int32_t >( map ) == m_map_filter );

		return true;
	}

	// the list's first entry is All maps.
	void DemosScreen::pick_map( std::int32_t, std::size_t entry ) {
		select_map( static_cast< std::int32_t >( entry ) - 1 );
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

		// the list keeps its place: the selection stays on its row and takes the demo now in it.
		const std::size_t row = selected_row( );
		build( );

		if( row < m_row_count )
			select( m_rows[ row ].m_index );
	}

	void DemosScreen::sort_column( std::int32_t column ) {
		if( column >= 0 && column < static_cast< std::int32_t >( sort_t::count ) )
			sort_by( static_cast< sort_t >( column ) );
	}

	// -- playing --

	namespace {
		// what the playback controls call a demo. a run's has the time of the whole run, not of its map.
		std::string demo_title( const demo_t& demo, const std::string& map_name ) {
			char time[ 24 ];
			format_demo_time( demo, time, sizeof( time ) );

			std::string title = map_name + " \xC2\xB7 ";

			if( !run_demo( demo.m_file ) )
				title += time;
			else if( reset_demo( demo ) )
				title += "in a full game run that was reset";
			else
				title += std::string( "in a full game run of " ) + time;

			return demo.m_pb ? title + " \xC2\xB7 personal best" : title;
		}
	}

	bool DemosScreen::play( ) {
		return m_selected >= 0 && play_demo( demo( m_selected ) );
	}

	bool DemosScreen::play_demo( const demo_t& chosen ) {
		if( file_size( chosen ) == missing_file ) {
			notify( "The demo's file is missing", toast_t::warning );
			return false;
		}

		const std::string path = m_folder + "/" + chosen.m_file;

		const std::string title = demo_title( chosen, m_sources.m_names.shown( chosen.m_map ) );

		if( !m_watch.play( path.c_str( ), title.c_str( ) ) ) {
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

		const auto found = std::find_if( m_index.begin( ), m_index.end( ),
		                                 [ file ]( const demo_t& demo ) { return std::strcmp( demo.m_file, file ) == 0; } );
		const auto entry = static_cast< std::size_t >( found - m_index.begin( ) );

		// a listed one is selected, and no filter may hide it.
		if( entry < m_index_count ) {
			m_map_filter  = -1;
			m_pbs_only    = false;
			m_search[ 0 ] = '\0';
			set_selected( static_cast< std::int32_t >( entry ) );
		}

		build( );

		return found != m_index.end( ) && play_demo( *found );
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
			case ui_key::numpad_enter:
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
		case ui_key::numpad_enter:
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
