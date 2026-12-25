#include "workshop_screen.h"

#include "callback.h"
#include "screen_input.h"
#include "text.h"

#include <algorithm>
#include <cstring>
#include <string>
#include <utility>

// the Workshop page: its lists, the marked map's card and what the player presses.
namespace p2sr::workshop {
	namespace {
		using row_t = WorkshopScreen::row_t;

		const ui_field_t row_fields[]{
		    { "index", ui_value_t::integer, offsetof( row_t, m_row ), 0 },
		    { "name", ui_value_t::text, offsetof( row_t, m_name ), sizeof( row_t::m_name ) },
		    { "author", ui_value_t::text, offsetof( row_t, m_author ), sizeof( row_t::m_author ) },
		    { "state", ui_value_t::text, offsetof( row_t, m_state ), sizeof( row_t::m_state ) },
		    { "pb", ui_value_t::text, offsetof( row_t, m_pb ), sizeof( row_t::m_pb ) },
		    { "picture", ui_value_t::text, offsetof( row_t, m_picture ), sizeof( row_t::m_picture ) },
		    { "pictured", ui_value_t::toggle, offsetof( row_t, m_pictured ), 0 },
		};

		// the rows Page Up and Page Down move by.
		constexpr std::int32_t page_rows{ 8 };

		// Steam is still busy with the press before, or refused this one.
		constexpr const char* not_taken{ "Steam didn't take it. Try again in a moment" };

		// longer than a screen takes to fade out.
		constexpr float fade_seconds{ 0.5f };

		bool holds( const std::vector< map_t >& maps, std::uint64_t id ) {
			return std::any_of( maps.begin( ), maps.end( ), [ id ]( const map_t& map ) { return map.m_id == id; } );
		}
	}

	// -- installing --

	WorkshopScreen::~WorkshopScreen( ) {
		remove( );
	}

	bool WorkshopScreen::install( const page_sources_t& sources ) {
		if( !sources.m_ui )
			return false;

		remove( );
		m_sources = sources;
		m_pictures.set_backdrop( &m_backdrop );

		// the document and what it shows.
		Ui& ui  = *m_sources.m_ui;
		m_model = ui.create_model( model_name );

		if( m_model == invalid_model )
			return false;

		model_binder_t bind{ ui, m_model, this };
		bind_list( bind );
		bind_card( bind );
		bind_events( bind );
		m_installed = bind.m_bound && ui.add_screen( screen_id, document );

		return m_installed;
	}

	void WorkshopScreen::bind_list( model_binder_t& bind ) {
		// what stands around the rows.
		bind.also( m_badge.bind( bind.m_ui, m_model ) );
		bind.also( m_backdrop.bind( bind.m_ui, m_model ) );
		bind.value( "list", m_list );
		bind.value( "search", m_search );
		bind.value( "subtitle", m_subtitle );
		bind.value( "missing", m_missing );
		bind.value( "note", m_note );
		bind.value( "empty", m_empty );
		bind.value( "failed", m_failed );
		bind.value( "turn", m_turn );

		// the window of rows.
		bind.list( "rows", row_fields, m_rows.data( ), m_row_count );
		bind.value( "total", m_total );
		bind.value( "first", m_first );
		bind.value( "capacity", m_capacity );
		bind.value( "marked", m_marked );
		bind.value( "serial", m_serial );
	}

	void WorkshopScreen::bind_card( model_binder_t& bind ) {
		// the marked map.
		bind.value( "name", m_card.m_name );
		bind.value( "author", m_card.m_author );
		bind.value( "pb", m_card.m_pb );
		bind.value( "file_size", m_card.m_size );
		bind.value( "picture", m_card.m_picture );
		bind.value( "pictured", m_card.m_pictured );
		bind.value( "here", m_card.m_here );
		bind.value( "ours", m_card.m_ours );
		bind.value( "confirm", m_confirm );
		bind.value( "known", m_card.m_known );
		bind.value( "subscribed", m_card.m_subscribed );
		bind.value( "vote", m_card.m_vote );

		// the download.
		bind.value( "downloading", m_progress.m_running );
		bind.value( "download_name", m_progress.m_name );
		bind.value( "download_text", m_progress.m_text );
		bind.value( "download_percent", m_progress.m_percent );
	}

	void WorkshopScreen::bind_events( model_binder_t& bind ) {
		bind.event< &WorkshopScreen::pick_list >( "list" );
		bind.event< &WorkshopScreen::search >( "search" );
		bind.event< &WorkshopScreen::focus_search >( "searching" );
		bind.event< &WorkshopScreen::scroll >( "scroll" );
		bind.event< &WorkshopScreen::mark >( "mark" );
		bind.event< &WorkshopScreen::play >( "play" );
		bind.event< &WorkshopScreen::download >( "download" );
		bind.event< &WorkshopScreen::cancel_download >( "cancel_download" );
		bind.event< &WorkshopScreen::subscribe >( "subscribe" );
		bind.event< &WorkshopScreen::press_vote >( "vote" );
		bind.event< &WorkshopScreen::request_delete >( "delete" );
		bind.event< &WorkshopScreen::cancel_delete >( "cancel" );
		bind.event< &WorkshopScreen::retry >( "retry" );
		bind.event< &WorkshopScreen::close >( "back" );
		bind.event( "key", &on_key );
	}

	void WorkshopScreen::remove( ) {
		m_return.cancel( );
		m_backdrop.clear( );
		m_pictures.remove( );

		if( m_sources.m_events )
			m_sources.m_events->remove_listeners( this );

		if( m_open && m_sources.m_stop )
			m_sources.m_stop( m_sources.m_context );

		if( m_sources.m_ui && m_model != invalid_model ) {
			m_sources.m_ui->close( screen_id );
			m_sources.m_ui->destroy_model( m_model );
		}

		m_model     = invalid_model;
		m_open      = false;
		m_installed = false;
		m_sources   = { };
	}

	// -- opening and closing --

	bool WorkshopScreen::open( ) {
		return show( false );
	}

	bool WorkshopScreen::open_after_leaving( ) {
		return available( ) && m_return.wait( m_sources.m_events, member_callback< &WorkshopScreen::on_returned >, this );
	}

	void WorkshopScreen::on_returned( ) {
		show( true );
	}

	bool WorkshopScreen::show( bool returning ) {
		if( !available( ) || !m_enabled.load( std::memory_order_relaxed ) )
			return false;

		if( m_open )
			return true;

		// back from a map, the list it was started from is still held.
		const bool held = returning && !m_maps.empty( );
		read_missing( );

		// without Steam there are only the maps on this PC.
		if( offline( ) && !held )
			m_list = static_cast< std::int32_t >( list_t::on_this_pc );

		// a download may have gone on, or ended, since the page was last open.
		m_searching  = false;
		m_confirm    = false;
		m_play_after = 0;
		m_download   = { };

		if( m_sources.m_read_download )
			m_sources.m_read_download( m_sources.m_context, m_download );

		write_progress( );

		// one that still fades out turns around.
		if( m_fade_rest > 0.0f && m_sources.m_events )
			m_sources.m_events->remove_listeners( this );

		m_fade_rest = 0.0f;

		// the answer may come at once, so the page counts as open from here on.
		m_open = true;

		if( held )
			show_again( );
		else
			ask_list( );

		m_open = show_screen( *m_sources.m_ui, m_sources.m_events, screen_id,
		                      member_callback< &WorkshopScreen::on_frame >, this );

		return m_open;
	}

	// the rows as they were; the PB of the map just played may be a new one.
	void WorkshopScreen::show_again( ) {
		m_failed       = offline( );
		m_picture_rest = rest_seconds;
		m_vote_rest    = rest_seconds;

		show_mark( );
		write_rows( );
		write_card( );
		publish( );
	}

	void WorkshopScreen::read_missing( ) {
		const char* missing = m_sources.m_missing ? m_sources.m_missing( m_sources.m_context ) : nullptr;
		copy_text( m_missing, missing ? missing : "" );
	}

	void WorkshopScreen::close( ) {
		if( !m_open )
			return;

		m_open      = false;
		m_fade_rest = fade_seconds;

		// a page that was asked for doesn't come any more, so it is asked for again when this list comes back.
		if( m_asking ) {
			m_asking = false;
			--m_page;
		}

		if( m_sources.m_stop )
			m_sources.m_stop( m_sources.m_context );

		m_sources.m_ui->close( screen_id );
	}

	// the rows, the card and the backdrop let go of them first.
	void WorkshopScreen::free_pictures( ) {
		for( row_t& row : m_rows )
			row.m_picture[ 0 ] = '\0';

		m_card.m_picture[ 0 ] = '\0';
		m_backdrop.clear( );
		publish( );
		m_pictures.release( );
	}

	void WorkshopScreen::set_badge( const run_mode::badge_t& badge ) {
		if( m_badge.set( badge ) )
			publish( );
	}

	// -- each frame, only while open and fading out --

	void WorkshopScreen::on_frame( const frame_event_t& event ) {
		// closed: the last frames before nothing reaches it any more.
		if( !m_open ) {
			if( rested( m_fade_rest, event.m_frame_time ) ) {
				free_pictures( );
				m_sources.m_events->remove_listeners( this );
			}

			return;
		}

		// a map that runs or the switch going off closes it.
		if( !m_enabled.load( std::memory_order_relaxed ) || map_started( event ) ) {
			close( );
			return;
		}

		// Steam's answers.
		if( m_sources.m_tick )
			m_sources.m_tick( m_sources.m_context, event.m_frame_time );

		ask_more( );

		// what waited until the player rests.
		if( rested( m_search_rest, event.m_frame_time ) )
			ask_list( );

		if( rested( m_picture_rest, event.m_frame_time ) )
			want_pictures( );

		if( rested( m_vote_rest, event.m_frame_time ) )
			read_vote( );

		// the download, and a picture that came in.
		const bool download = watch_download( );
		const bool picture  = m_pictures.tick( );

		if( download || picture ) {
			write_rows( );
			write_card( );
			publish( );
		}

		// a picture that waited until the mark rests.
		if( m_backdrop.tick( event.m_frame_time ) )
			publish( );
	}

	// true once, when the time is over.
	bool WorkshopScreen::rested( float& rest, float seconds ) noexcept {
		if( rest <= 0.0f )
			return false;

		rest -= seconds;

		return rest <= 0.0f;
	}

	// true when it went on or ended.
	bool WorkshopScreen::watch_download( ) {
		if( !m_sources.m_read_download )
			return false;

		const download_t before = m_download;
		m_sources.m_read_download( m_sources.m_context, m_download );

		// a step is a whole percent, or any byte while the size is unknown.
		const bool sized = m_download.m_total > 0 && before.m_total == m_download.m_total;
		const bool still = sized ? download_percent( m_download ) == download_percent( before )
		                         : m_download.m_received == before.m_received && m_download.m_total == before.m_total;

		if( still && m_download.m_state == before.m_state )
			return false;

		write_progress( );

		// did it end just now?
		if( before.m_state != download_t::state_t::running || downloading( ) )
			return true;

		const bool starts = std::exchange( m_play_after, 0 ) == m_download.m_id;

		if( m_download.m_state == download_t::state_t::failed )
			notify( m_download.m_problem, toast_t::warning );

		if( m_download.m_state != download_t::state_t::done )
			return true;

		// the map is on this PC now, and in its list.
		if( map_t* map = held( m_download.m_id ) )
			map->m_file = m_download.m_file;
		else if( list( ) == list_t::on_this_pc )
			ask_list( );

		if( starts )
			start( m_download.m_file );

		return true;
	}

	// -- asking for a list --

	void WorkshopScreen::pick_list( std::int32_t list ) {
		if( list >= 0 && list < static_cast< std::int32_t >( list_t::count ) )
			show_list( static_cast< list_t >( list ) );
	}

	void WorkshopScreen::show_list( list_t list ) {
		if( list == this->list( ) )
			return;

		m_list = static_cast< std::int32_t >( list );
		ask_list( );
	}

	// from its first page on, with nothing of the last list left.
	void WorkshopScreen::ask_list( ) {
		m_search_rest = 0.0f;
		m_more        = false;
		m_more_failed = false;
		m_maps.clear( );
		find( );

		++m_turn;
		ask_page( 1 );
		publish( );
	}

	void WorkshopScreen::ask_page( std::int32_t page ) {
		m_page = page;
		++m_request;

		// only the maps on this PC are there without Steam.
		m_failed = offline( );

		if( offline( ) && list( ) != list_t::on_this_pc ) {
			m_asking = false;
			write_note( m_missing );
			return;
		}

		m_asking = true;
		write_note( nullptr );

		request_t request{ };
		request.m_number = m_request;
		request.m_list   = list( );
		request.m_search = whole_list( list( ) ) ? "" : m_search;
		request.m_page   = page;

		if( m_sources.m_ask && m_sources.m_ask( m_sources.m_context, request ) )
			return;

		// nobody will answer.
		answer_t none;
		none.m_number  = m_request;
		none.m_problem = "The maps couldn't be loaded.";
		show_answer( std::move( none ) );
	}

	void WorkshopScreen::show_answer( answer_t answer ) {
		if( !m_open || !m_asking || answer.m_number != m_request )
			return;

		m_asking = false;

		// later maps only make the list longer. when they don't come, the next scroll or arrow key asks again.
		const bool failed = !answer.m_problem.empty( );

		if( failed && m_page > 1 ) {
			--m_page;
			m_more_failed = true;
			notify( "More maps couldn't be loaded", toast_t::warning );
			return;
		}

		// the first ones come as a new page.
		if( m_page == 1 )
			++m_turn;

		m_more   = answer.m_more;
		m_failed = m_failed || failed;

		complete( answer.m_maps );
		add_maps( m_maps, std::move( answer.m_maps ) );
		find( );
		write_note( answer.m_problem.c_str( ) );
		publish( );
	}

	// what this PC knows of the maps of an answer: their files, and for its own list the subscriptions.
	void WorkshopScreen::complete( std::vector< map_t >& maps ) const {
		const bool here = list( ) == list_t::on_this_pc;

		for( map_t& map : maps ) {
			if( map.m_file.empty( ) && m_sources.m_find_file )
				map.m_file = m_sources.m_find_file( m_sources.m_context, map.m_id );

			if( here && map.m_item != 0 && m_sources.m_is_subscribed )
				map.m_subscribed = m_sources.m_is_subscribed( m_sources.m_context, map.m_item );
		}
	}

	void WorkshopScreen::update_maps( std::vector< map_t > here ) {
		if( !m_open || m_asking )
			return;

		complete( here );

		// one that isn't here any more goes from this PC's list, and the mark to the one after it, or before it.
		if( list( ) == list_t::on_this_pc ) {
			if( m_total > 1 && !holds( here, m_marked_id ) )
				set_mark( m_marked + 1 < m_total ? m_marked + 1 : m_marked - 1 );

			const auto gone = [ &here ]( const map_t& shown ) { return !holds( here, shown.m_id ); };
			m_maps.erase( std::remove_if( m_maps.begin( ), m_maps.end( ), gone ), m_maps.end( ) );
		}

		// the others stay in their places.
		for( map_t& shown : m_maps ) {
			shown.m_file = m_sources.m_find_file ? m_sources.m_find_file( m_sources.m_context, shown.m_id ) : "";

			for( const map_t& map : here ) {
				if( map.m_id != shown.m_id )
					continue;

				shown.m_file = map.m_file;

				if( list( ) != list_t::on_this_pc )
					break;

				shown.m_item      = map.m_item;
				shown.m_author_id = map.m_author_id;
				shown.m_name      = clean_line( map.m_name, "Unnamed map" );
				shown.m_author    = clean_line( map.m_author, "" );
				shown.m_picture   = map.m_picture;
				break;
			}
		}

		if( list( ) == list_t::on_this_pc ) {
			add_maps( m_maps, std::move( here ) );
			write_note( nullptr );
		}

		find( );
		publish( );
	}

	// the next page, once the rows bound reach the end of what is there.
	void WorkshopScreen::ask_more( ) {
		if( m_more && !m_more_failed && !m_asking && m_first + row_capacity >= m_total )
			ask_page( m_page + 1 );
	}

	void WorkshopScreen::retry( ) {
		if( !m_failed )
			return;

		read_missing( );
		ask_list( );
	}

	// -- the search --

	void WorkshopScreen::search( const char* text ) {
		if( std::strcmp( m_search, text ) == 0 )
			return;

		copy_text( m_search, text );

		// Steam searches its own lists, once the player stops typing.
		if( !whole_list( list( ) ) ) {
			m_search_rest = rest_seconds;
			return;
		}

		find( );
		write_note( nullptr );
		publish( );
	}

	void WorkshopScreen::focus_search( std::int32_t focused ) {
		m_searching = focused != 0;
	}

	// the maps the search leaves. the marked one stays marked while it is among them, else the first one is.
	void WorkshopScreen::find( ) {
		find_maps( m_maps, whole_list( list( ) ) ? m_search : "", m_found );
		m_total = static_cast< std::int32_t >( m_found.size( ) );
		m_empty = m_found.empty( );

		const auto         same  = [ this ]( std::size_t index ) { return m_maps[ index ].m_id == m_marked_id; };
		const auto         kept  = std::find_if( m_found.begin( ), m_found.end( ), same );
		const bool         gone  = kept == m_found.end( );
		const std::int32_t row   = gone ? 0 : static_cast< std::int32_t >( kept - m_found.begin( ) );
		const bool         moved = row != m_marked;

		set_mark( m_empty ? -1 : row );

		// the rows bound, and the view: it stays when more maps only came after it.
		m_first = std::clamp( m_first, 0, std::max( 0, m_total - row_capacity ) );

		if( moved )
			show_mark( );

		write_rows( );
		write_subtitle( );
		m_picture_rest = rest_seconds;
	}

	// -- the marked map --

	const map_t* WorkshopScreen::map( std::int32_t row ) const noexcept {
		if( row < 0 || row >= m_total )
			return nullptr;

		return &m_maps[ m_found[ static_cast< std::size_t >( row ) ] ];
	}

	map_t* WorkshopScreen::held( std::uint64_t id ) noexcept {
		for( map_t& map : m_maps ) {
			if( map.m_id == id )
				return &map;
		}

		return nullptr;
	}

	void WorkshopScreen::set_mark( std::int32_t row ) {
		const map_t*        chosen = map( row );
		const std::uint64_t id     = chosen ? chosen->m_id : 0;

		// another map: the vote it got is asked for once the player rests on it.
		if( id != m_marked_id ) {
			m_marked_id   = id;
			m_confirm     = false;
			m_card.m_vote = static_cast< std::int32_t >( vote_t::none );
			m_vote_rest   = chosen ? rest_seconds : 0.0f;
		}

		m_marked = row;
		write_card( );
	}

	void WorkshopScreen::mark( std::int32_t row ) {
		if( row == m_marked || !map( row ) )
			return;

		set_mark( row );
		publish( );
	}

	// moves the mark by rows, stopping at the first and the last, and scrolls as far as shows it.
	void WorkshopScreen::move_mark( std::int32_t step ) {
		if( m_total == 0 )
			return;

		m_more_failed = false;
		set_mark( std::clamp( m_marked + step, 0, m_total - 1 ) );
		show_mark( );
		write_rows( );
		publish( );
	}

	// the list scrolls to the marked row, which is bound before it comes into view.
	void WorkshopScreen::show_mark( ) {
		++m_serial;

		if( m_marked >= m_first && m_marked < m_first + row_capacity )
			return;

		m_first        = row_window_around( m_total, row_capacity, m_marked );
		m_picture_rest = rest_seconds;
	}

	void WorkshopScreen::scroll( std::int32_t first ) {
		m_first        = std::clamp( first, 0, std::max( 0, m_total - row_capacity ) );
		m_picture_rest = rest_seconds;
		m_more_failed  = false;
		write_rows( );
		publish_rows( );
	}

	// -- playing and downloading --

	void WorkshopScreen::start( const char* file ) {
		if( m_sources.m_play && m_sources.m_play( m_sources.m_context, file ) )
			m_played = file;
		else
			notify( "The map couldn't start", toast_t::warning );
	}

	// the game may write its name in other capitals.
	bool WorkshopScreen::played( const char* map ) const noexcept {
		return !m_played.empty( ) && equal_without_case( m_played, map );
	}

	// its row; -1 when the list shown doesn't have it.
	std::int32_t WorkshopScreen::row_of( const std::string& file ) const noexcept {
		for( std::int32_t row = 0; row < m_total; ++row ) {
			if( map( row )->m_file == file )
				return row;
		}

		return -1;
	}

	const map_t* WorkshopScreen::next( bool& more ) const noexcept {
		const std::int32_t row = m_played.empty( ) ? -1 : row_of( m_played );
		more                   = row >= 0 && row + 1 == m_total && m_more;

		return row >= 0 ? map( row + 1 ) : nullptr;
	}

	void WorkshopScreen::went_on( const char* map ) {
		m_played               = map;
		const std::int32_t row = row_of( m_played );

		if( row >= 0 )
			set_mark( row );
	}

	void WorkshopScreen::play( ) {
		const map_t* chosen = map( m_marked );

		if( !chosen )
			return;

		if( !chosen->m_file.empty( ) ) {
			start( chosen->m_file.c_str( ) );
			return;
		}

		// it isn't here yet: does it come already?
		if( !downloading( ) || m_download.m_id != m_marked_id )
			download( );

		if( downloading( ) && m_download.m_id == m_marked_id )
			m_play_after = m_marked_id;

		write_progress( );
		publish( );
	}

	void WorkshopScreen::download( ) {
		const map_t* chosen = map( m_marked );

		if( !chosen || !chosen->m_file.empty( ) )
			return;

		if( offline( ) ) {
			notify( m_missing, toast_t::info );
			return;
		}

		if( downloading( ) ) {
			notify( "Another map is still downloading", toast_t::info );
			return;
		}

		if( !m_sources.m_download || !m_sources.m_download( m_sources.m_context, *chosen ) ) {
			notify( "The download couldn't start", toast_t::warning );
			return;
		}

		// it runs from here on, however soon it ends.
		m_download         = { };
		m_download.m_id    = chosen->m_id;
		m_download.m_state = download_t::state_t::running;
		copy_text( m_download.m_name, chosen->m_name );

		write_progress( );
		write_rows( );
		publish( );
	}

	void WorkshopScreen::cancel_download( ) {
		if( !downloading( ) || !m_sources.m_cancel )
			return;

		m_play_after = 0;
		m_sources.m_cancel( m_sources.m_context );
	}

	// -- deleting --

	void WorkshopScreen::request_delete( ) {
		const map_t* chosen = map( m_marked );

		if( !chosen || chosen->m_file.empty( ) )
			return;

		// its download still works on the file.
		if( downloading( ) && m_download.m_id == chosen->m_id )
			return;

		// ask first.
		if( !m_confirm ) {
			m_confirm = true;
			publish( );
			return;
		}

		m_confirm = false;
		publish( );

		// the player deletes one of the game's by hand.
		if( !m_card.m_ours ) {
			if( !m_sources.m_open_folder || !m_sources.m_open_folder( m_sources.m_context, chosen->m_id ) )
				warn( "The folder couldn't be opened" );

			return;
		}

		if( !m_sources.m_delete || !m_sources.m_delete( m_sources.m_context, chosen->m_id ) )
			tell_deleted( false );
	}

	void WorkshopScreen::cancel_delete( ) {
		if( !m_confirm )
			return;

		m_confirm = false;
		publish( );
	}

	void WorkshopScreen::tell_deleted( bool deleted ) {
		if( deleted )
			notify( "Map deleted", toast_t::success );
		else
			warn( "The map couldn't be deleted" );
	}

	// -- the player's own account --

	// false, and says why, when Steam can't be asked about this map.
	bool WorkshopScreen::asks_steam( const map_t* map ) {
		if( !map )
			return false;

		if( offline( ) )
			notify( m_missing, toast_t::info );
		else if( !map->m_item )
			notify( "This map's page on the Workshop isn't known", toast_t::info );

		return !offline( ) && map->m_item != 0;
	}

	void WorkshopScreen::subscribe( ) {
		const map_t* chosen = map( m_marked );

		if( !asks_steam( chosen ) )
			return;

		const bool subscribe = !chosen->m_subscribed;

		if( !m_sources.m_subscribe || !m_sources.m_subscribe( m_sources.m_context, chosen->m_item, subscribe ) )
			warn( not_taken );
	}

	void WorkshopScreen::press_vote( std::int32_t vote ) {
		if( vote == static_cast< std::int32_t >( vote_t::up ) || vote == static_cast< std::int32_t >( vote_t::down ) )
			this->vote( static_cast< vote_t >( vote ) );
	}

	void WorkshopScreen::vote( vote_t vote ) {
		const map_t* chosen = map( m_marked );

		// the same vote again changes nothing: Steam takes none back.
		if( m_card.m_vote == static_cast< std::int32_t >( vote ) || !asks_steam( chosen ) )
			return;

		if( !m_sources.m_vote || !m_sources.m_vote( m_sources.m_context, chosen->m_item, vote ) )
			warn( not_taken );
	}

	// the vote the player gave the marked map before.
	void WorkshopScreen::read_vote( ) {
		const map_t* chosen = map( m_marked );

		if( chosen && chosen->m_item && !offline( ) && m_sources.m_read_vote )
			m_sources.m_read_vote( m_sources.m_context, chosen->m_item );
	}

	// -- what Steam tells --

	// the row stays in Subscribed until the list is opened again, so a wrong press can be taken back.
	void WorkshopScreen::set_subscribed( std::uint64_t item, bool subscribed ) {
		for( map_t& map : m_maps ) {
			if( map.m_item == item )
				map.m_subscribed = subscribed;
		}

		write_card( );
		publish( );
	}

	void WorkshopScreen::set_vote( std::uint64_t item, vote_t vote ) {
		const map_t* chosen = map( m_marked );

		if( !chosen || chosen->m_item != item )
			return;

		m_card.m_vote = static_cast< std::int32_t >( vote );
		publish( );
	}

	void WorkshopScreen::set_author( std::uint64_t author, const std::string& name ) {
		for( map_t& map : m_maps ) {
			if( map.m_author_id == author )
				map.m_author = clean_line( name, "" );
		}

		write_rows( );
		write_card( );
		publish( );
	}

	void WorkshopScreen::warn( const char* text ) {
		notify( text, toast_t::warning );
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

	void WorkshopScreen::on_key( void* context, const char* const* arguments, std::size_t count ) {
		std::int32_t key{ };
		std::int32_t shift{ };

		argument_number( arguments, count, shift, 1 );

		if( argument_number( arguments, count, key ) )
			static_cast< WorkshopScreen* >( context )->key( key, shift != 0 );
	}

	void WorkshopScreen::key( std::int32_t key, bool shift ) {
		if( m_searching && !acts_in_search( key ) )
			return;

		constexpr auto lists = static_cast< std::int32_t >( list_t::count );

		switch( key ) {
		// the rows.
		case ui_key::up:
			move_mark( -1 );
			break;
		case ui_key::down:
			move_mark( 1 );
			break;
		case ui_key::page_up:
			move_mark( -page_rows );
			break;
		case ui_key::page_down:
			move_mark( page_rows );
			break;
		case ui_key::home:
			move_mark( -m_total );
			break;
		case ui_key::end:
			move_mark( m_total );
			break;

		// the lists, round and round.
		case ui_key::left:
			pick_list( ( m_list + lists - 1 ) % lists );
			break;
		case ui_key::right:
			pick_list( ( m_list + 1 ) % lists );
			break;

		// the marked map.
		case ui_key::enter:
		case ui_key::numpad_enter:
			play( );
			break;
		case ui_key::d:
			if( downloading( ) )
				cancel_download( );
			else
				download( );

			break;
		case ui_key::s:
			subscribe( );
			break;
		case ui_key::t:
			vote( shift ? vote_t::down : vote_t::up );
			break;
		case ui_key::del:
			request_delete( );
			break;

		case ui_key::r:
			retry( );
			break;
		case ui_key::escape:
			if( m_confirm )
				cancel_delete( );
			else
				close( );

			break;

		default:
			break;
		}
	}
}
