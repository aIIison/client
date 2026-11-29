#include "demos_screen.h"

#include "clock.h"
#include "cm_maps.h"
#include "game_maps.h"
#include "screen_input.h"
#include "text.h"
#include "timer/timer.h"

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

		// where a map sits in the game's play order; unknown maps go last.
		std::size_t game_order( const std::string& map ) noexcept {
			const cm_map_t* maps = game_maps( );
			std::size_t     index{ };
			while( index < game_map_count && map != maps[ index ].m_file )
				++index;

			return index;
		}

		void format_demo_time( const demo_t& demo, char* buffer, std::size_t size ) noexcept {
			if( reset_demo( demo.m_file ) )
				copy_text( buffer, size, "Reset" );
			else
				timer::format_time( demo.m_ticks, buffer, size );
		}
	}

	void format_size( std::int64_t bytes, char* buffer, std::size_t size ) noexcept {
		if( bytes < 0 ) {
			copy_text( buffer, size, "Missing" );
			return;
		}

		const double value = static_cast< double >( bytes );
		if( bytes < 1024 * 1024 )
			std::snprintf( buffer, size, "%lld KB", static_cast< long long >( ( bytes + 1023 ) / 1024 ) );
		else if( bytes < 1024LL * 1024 * 1024 )
			std::snprintf( buffer, size, "%.1f MB", value / ( 1024.0 * 1024.0 ) );
		else
			std::snprintf( buffer, size, "%.1f GB", value / ( 1024.0 * 1024.0 * 1024.0 ) );
	}

	void format_date( std::int64_t unix_time, char* buffer, std::size_t size ) noexcept {
		int                year{ };
		unsigned           month{ }, day{ };
		const std::int64_t days    = ( unix_time >= 0 ? unix_time : unix_time - 86399 ) / 86400;
		const std::int64_t seconds = unix_time - days * 86400;
		civil_date( days, year, month, day );
		std::snprintf( buffer, size, "%04d-%02u-%02u %02u:%02u", year, month, day, static_cast< unsigned >( seconds / 3600 ), static_cast< unsigned >( seconds / 60 % 60 ) );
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

	bool reset_demo( const char* file ) noexcept {
		constexpr const char suffix[]{ "_reset.dem" };
		const std::size_t    length = file ? std::strlen( file ) : 0;

		return length >= sizeof( suffix ) - 1 && std::strcmp( file + length - ( sizeof( suffix ) - 1 ), suffix ) == 0;
	}

	std::size_t build_rows( const demo_t* index, const std::int64_t* sizes, std::size_t count, const char* map, bool pbs_only, demo_row_t* rows, std::size_t capacity ) {
		std::size_t built{ };
		for( std::size_t entry = 0; entry < count && built < capacity; ++entry ) {
			const demo_t& demo = index[ entry ];
			if( ( map && map[ 0 ] && std::strcmp( demo.m_map, map ) != 0 ) || ( pbs_only && !demo.m_pb ) )
				continue;

			demo_row_t& row = rows[ built++ ];
			row.m_index     = static_cast< std::int32_t >( entry );
			copy_text( row.m_map, map_display_name( demo.m_map ) );
			copy_text( row.m_category, demo_category( demo.m_map ) );
			format_demo_time( demo, row.m_time, sizeof( row.m_time ) );
			format_date( demo.m_recorded_at, row.m_date, sizeof( row.m_date ) );
			format_size( sizes[ entry ], row.m_size, sizeof( row.m_size ) );
			row.m_pb      = demo.m_pb;
			row.m_missing = sizes[ entry ] == missing_file;
		}

		return built;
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

		Ui& ui  = *m_sources.m_ui;
		m_model = ui.create_model( "demos" );
		if( m_model == invalid_model )
			return false;

		const auto text = [ & ]( const char* name, char* buffer, std::size_t size ) {
			return ui.bind_text( m_model, name, buffer, size );
		};
		bool bound = text( "badge", m_badge, sizeof( m_badge ) ) && ui.bind_toggle( m_model, "legal", &m_legal ) && text( "subtitle", m_subtitle, sizeof( m_subtitle ) ) &&
		             text( "map_label", m_map_label, sizeof( m_map_label ) ) && ui.bind_integer( m_model, "map_filter", &m_map_filter ) &&
		             ui.bind_toggle( m_model, "pbs_only", &m_pbs_only ) && ui.bind_integer( m_model, "total", &m_total ) && ui.bind_integer( m_model, "selected", &m_selected ) &&
		             ui.bind_integer( m_model, "confirm", &m_confirm ) && ui.bind_toggle( m_model, "can_open_folder", &m_can_open_folder ) && text( "name", m_name, sizeof( m_name ) ) &&
		             text( "file", m_file, sizeof( m_file ) ) && text( "category", m_category, sizeof( m_category ) ) && text( "time", m_time, sizeof( m_time ) ) &&
		             text( "date", m_date, sizeof( m_date ) ) && text( "file_size", m_size, sizeof( m_size ) ) && ui.bind_toggle( m_model, "pb", &m_pb ) &&
		             ui.bind_toggle( m_model, "missing", &m_missing ) &&
		             ui.bind_list( m_model, "rows", row_fields, sizeof( row_fields ) / sizeof( row_fields[ 0 ] ), m_rows.data( ), sizeof( demo_row_t ), &m_row_count );

		const auto event = [ & ]( const char* name, ui_event_fn_t callback ) {
			bound = bound && ui.bind_event( m_model, name, callback, this );
		};
		event( "pick", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t index{ };
			if( argument_number( arguments, count, index ) )
				static_cast< DemosScreen* >( context )->select( index );
		} );
		// map_step(-1) and map_step(1): the previous and next map filter.
		event( "map_step", []( void* context, const char* const* arguments, std::size_t count ) {
			auto*        screen = static_cast< DemosScreen* >( context );
			std::int32_t step{ };
			if( argument_number( arguments, count, step ) )
				screen->key( step < 0 ? ui_key::left : ui_key::right );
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
			if( argument_number( arguments, count, key ) )
				static_cast< DemosScreen* >( context )->key( key );
		} );

		bound       = bound && ui.add_screen( screen_id, document );
		m_installed = bound;

		return bound;
	}

	void DemosScreen::remove( ) {
		if( m_sources.m_events )
			m_sources.m_events->remove_listeners( this );
		if( m_sources.m_ui && m_model != invalid_model ) {
			m_sources.m_ui->close( screen_id );
			m_sources.m_ui->destroy_model( m_model );
		}
		m_model       = invalid_model;
		m_open        = false;
		m_waiting     = false;
		m_installed   = false;
		m_index_count = 0;
		m_row_count   = 0;
		m_sources     = { };
	}

	bool DemosScreen::open( ) {
		if( !m_installed || !m_enabled.load( std::memory_order_relaxed ) )
			return false;

		stop_waiting( );
		read_index( );
		m_confirm = static_cast< std::int32_t >( confirm_t::none );
		build( );
		if( m_open )
			return true;

		m_open = m_sources.m_ui->open( screen_id ) || m_sources.m_ui->showing( screen_id );
		// a map that starts closes it, so it watches frames only while open.
		if( m_open && m_sources.m_events )
			m_sources.m_events->add_listener< frame_event_t >( &on_frame, this );

		return m_open;
	}

	void DemosScreen::close( ) {
		if( m_sources.m_events && !m_waiting )
			m_sources.m_events->remove_listener< frame_event_t >( &on_frame, this );
		if( m_installed && m_open )
			m_sources.m_ui->close( screen_id );
		m_open = false;
	}

	void DemosScreen::stop_waiting( ) {
		m_waiting = false;
		if( m_sources.m_events && !m_open )
			m_sources.m_events->remove_listener< frame_event_t >( &on_frame, this );
	}

	void DemosScreen::set_badge( const char* text, bool legal ) {
		if( !text || ( legal == m_legal && std::strcmp( text, m_badge ) == 0 ) )
			return;

		copy_text( m_badge, text );
		m_legal = legal;
		publish( );
	}

	// the store's index and each file's size; the map filter stays when its
	// map still has demos.
	void DemosScreen::read_index( ) {
		const std::string filter = m_map_filter >= 0 && static_cast< std::size_t >( m_map_filter ) < m_maps.size( ) ? m_maps[ static_cast< std::size_t >( m_map_filter ) ] : std::string{ };
		m_index_count            = m_sources.m_store ? m_sources.m_store->demos( nullptr, m_index.data( ), m_index.size( ) ) : 0;
		for( std::size_t entry = 0; entry < m_index_count; ++entry ) {
			std::error_code      error;
			const std::uintmax_t bytes = std::filesystem::file_size( std::filesystem::u8path( m_folder + "/" + m_index[ entry ].m_file ), error );
			m_sizes[ entry ]           = error ? missing_file : static_cast< std::int64_t >( bytes );
		}

		m_maps.clear( );
		for( std::size_t entry = 0; entry < m_index_count; ++entry ) {
			if( std::find( m_maps.begin( ), m_maps.end( ), m_index[ entry ].m_map ) == m_maps.end( ) )
				m_maps.emplace_back( m_index[ entry ].m_map );
		}
		std::sort( m_maps.begin( ), m_maps.end( ), []( const std::string& left, const std::string& right ) {
			const std::size_t left_order  = game_order( left );
			const std::size_t right_order = game_order( right );
			return left_order != right_order ? left_order < right_order : left < right;
		} );

		const auto found = std::find( m_maps.begin( ), m_maps.end( ), filter );
		m_map_filter     = !filter.empty( ) && found != m_maps.end( ) ? static_cast< std::int32_t >( found - m_maps.begin( ) ) : -1;
	}

	// the filtered rows and the selection's card; the selection stays when it
	// passes the filters, else the newest row.
	void DemosScreen::build( ) {
		const char* map = m_map_filter >= 0 ? m_maps[ static_cast< std::size_t >( m_map_filter ) ].c_str( ) : nullptr;
		m_row_count     = build_rows( m_index.data( ), m_sizes.data( ), m_index_count, map, m_pbs_only, m_rows.data( ), m_rows.size( ) );
		m_total         = static_cast< std::int32_t >( m_index_count );
		copy_text( m_map_label, map ? map_display_name( map ) : "All maps" );

		std::size_t pbs{ };
		for( std::size_t entry = 0; entry < m_index_count; ++entry )
			pbs += m_index[ entry ].m_pb ? 1 : 0;
		if( m_index_count == 0 )
			copy_text( m_subtitle, "No demos recorded yet" );
		else
			std::snprintf( m_subtitle, sizeof( m_subtitle ), "%u demos \xC2\xB7 %u personal bests", static_cast< unsigned >( m_index_count ), static_cast< unsigned >( pbs ) );

		std::size_t row = 0;
		while( row < m_row_count && m_rows[ row ].m_index != m_selected )
			++row;
		if( row == m_row_count )
			m_selected = m_row_count > 0 ? m_rows[ 0 ].m_index : -1;

		m_name[ 0 ] = m_file[ 0 ] = m_category[ 0 ] = m_time[ 0 ] = m_date[ 0 ] = m_size[ 0 ] = '\0';
		m_pb = m_missing = false;
		if( m_selected >= 0 ) {
			const demo_t& demo = m_index[ static_cast< std::size_t >( m_selected ) ];
			const auto    size = m_sizes[ static_cast< std::size_t >( m_selected ) ];
			copy_text( m_name, map_display_name( demo.m_map ) );
			copy_text( m_file, demo.m_file );
			copy_text( m_category, demo_category( demo.m_map ) );
			format_demo_time( demo, m_time, sizeof( m_time ) );
			format_date( demo.m_recorded_at, m_date, sizeof( m_date ) );
			format_size( size, m_size, sizeof( m_size ) );
			m_pb      = demo.m_pb;
			m_missing = size == missing_file;
		}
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

	bool DemosScreen::play( ) {
		const demos_actions_t& actions = m_sources.m_actions;
		if( m_selected < 0 )
			return false;

		const auto selected = static_cast< std::size_t >( m_selected );
		if( m_sizes[ selected ] == missing_file ) {
			if( m_sources.m_ui )
				m_sources.m_ui->toast( "The demo's file is missing", toast_t::warning );
			return false;
		}

		const std::string path = m_folder + "/" + m_index[ selected ].m_file;
		if( !actions.m_play || !actions.m_play( actions.m_context, path.c_str( ) ) ) {
			if( m_sources.m_ui )
				m_sources.m_ui->toast( "The demo couldn't play", toast_t::info );
			return false;
		}

		// out of the way while it plays; back once it ended (on_frame).
		close( );
		if( m_sources.m_events ) {
			m_waiting     = true;
			m_played      = false;
			m_idle_frames = 0;
			m_sources.m_events->add_listener< frame_event_t >( &on_frame, this );
		}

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
		const std::int32_t next = row + 1 < m_row_count ? m_rows[ row + 1 ].m_index - 1 : ( row > 0 ? m_rows[ row - 1 ].m_index : -1 );
		std::move( m_index.begin( ) + static_cast< std::ptrdiff_t >( selected ) + 1, m_index.begin( ) + static_cast< std::ptrdiff_t >( m_index_count ), m_index.begin( ) + static_cast< std::ptrdiff_t >( selected ) );
		std::move( m_sizes.begin( ) + static_cast< std::ptrdiff_t >( selected ) + 1, m_sizes.begin( ) + static_cast< std::ptrdiff_t >( m_index_count ), m_sizes.begin( ) + static_cast< std::ptrdiff_t >( selected ) );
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

	void DemosScreen::key( std::int32_t key ) {
		std::size_t row = 0;
		while( row < m_row_count && m_rows[ row ].m_index != m_selected )
			++row;

		switch( key ) {
		case ui_key::up:
			if( row > 0 && row < m_row_count )
				select( m_rows[ row - 1 ].m_index );
			break;
		case ui_key::down:
			if( row + 1 < m_row_count )
				select( m_rows[ row + 1 ].m_index );
			break;
		case ui_key::left:
			select_map( m_map_filter >= 0 ? m_map_filter - 1 : static_cast< std::int32_t >( m_maps.size( ) ) - 1 );
			break;
		case ui_key::right:
			select_map( m_map_filter + 1 < static_cast< std::int32_t >( m_maps.size( ) ) ? m_map_filter + 1 : -1 );
			break;
		case ui_key::p:
			set_pbs_only( !m_pbs_only );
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

	// while open: a map that runs or the switch going off closes it. while a
	// demo from here plays: back once it ended and the game is at its menu;
	// a demo that never starts, or a game that goes elsewhere, ends the wait.
	void DemosScreen::on_frame( void* context, const frame_event_t& event ) {
		auto*               screen = static_cast< DemosScreen* >( context );
		const game_state_t& state  = *event.m_state;
		const bool          on     = screen->m_enabled.load( std::memory_order_relaxed );
		if( !screen->m_waiting ) {
			if( !on || ( state.m_map[ 0 ] != '\0' && !state.m_loading ) )
				screen->close( );
			return;
		}

		if( state.m_demo_playback ) {
			screen->m_played      = true;
			screen->m_idle_frames = 0;
			return;
		}
		if( state.m_loading )
			return;

		const bool at_menu = state.m_map[ 0 ] == '\0';
		if( on && at_menu && screen->m_played ) {
			screen->open( );
			return;
		}
		if( ++screen->m_idle_frames > start_frames ) {
			screen->stop_waiting( );
			if( on && at_menu )
				screen->open( );
		}
	}
}
