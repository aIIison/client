#include "fullgame_screen.h"

#include "client.h"
#include "config.h"
#include "menus/menu_screen.h"
#include "os.h"
#include "recorded_partner/recorded_partner.h"
#include "screen_input.h"
#include "store.h"
#include "text.h"

#include <cstddef>
#include <cstring>

// the Full game screen: its categories and the selected one's card.
namespace p2sr::fullgame {
	namespace {
		// the category whose runs the recorded partner plays.
		constexpr const char* partner_category{ "coop_amc" };

		const ui_field_t category_fields[]{
		    { "index", ui_value_t::integer, offsetof( category_row_t, m_index ), 0 },
		    { "name", ui_value_t::text, offsetof( category_row_t, m_name ), sizeof( category_row_t::m_name ) },
		    { "pb", ui_value_t::text, offsetof( category_row_t, m_pb ), sizeof( category_row_t::m_pb ) },
		};

		const ui_field_t start_fields[]{
		    { "index", ui_value_t::integer, offsetof( start_row_t, m_index ), 0 },
		    { "name", ui_value_t::text, offsetof( start_row_t, m_name ), sizeof( start_row_t::m_name ) },
		    { "available", ui_value_t::toggle, offsetof( start_row_t, m_available ), 0 },
		};

		const ui_field_t board_fields[]{
		    { "run", ui_value_t::integer, offsetof( board_row_t, m_run ), 0 },
		    { "rank", ui_value_t::text, offsetof( board_row_t, m_rank ), sizeof( board_row_t::m_rank ) },
		    { "name", ui_value_t::text, offsetof( board_row_t, m_name ), sizeof( board_row_t::m_name ) },
		    { "runner", ui_value_t::text, offsetof( board_row_t, m_runners ), sizeof( board_row_t::m_runners[ 0 ] ) },
		    { "partner", ui_value_t::text, offsetof( board_row_t, m_runners ) + sizeof( board_row_t::m_runners[ 0 ] ),
		      sizeof( board_row_t::m_runners[ 1 ] ) },
		    { "coop", ui_value_t::toggle, offsetof( board_row_t, m_coop ), 0 },
		    { "you", ui_value_t::toggle, offsetof( board_row_t, m_you ), 0 },
		    { "time", ui_value_t::text, offsetof( board_row_t, m_time ), sizeof( board_row_t::m_time ) },
		    { "date", ui_value_t::text, offsetof( board_row_t, m_date ), sizeof( board_row_t::m_date ) },
		    { "demos", ui_value_t::integer, offsetof( board_row_t, m_demos ), 0 },
		    { "demos_note", ui_value_t::text, offsetof( board_row_t, m_demos_note ),
		      sizeof( board_row_t::m_demos_note ) },
		};

		const ui_field_t window_fields[]{
		    { "first", ui_value_t::integer, offsetof( board_window_t, m_first ), 0 },
		    { "total", ui_value_t::integer, offsetof( board_window_t, m_total ), 0 },
		    { "capacity", ui_value_t::integer, offsetof( board_window_t, m_capacity ), 0 },
		    { "jump", ui_value_t::integer, offsetof( board_window_t, m_jump ), 0 },
		    { "serial", ui_value_t::integer, offsetof( board_window_t, m_serial ), 0 },
		};
	}

	FullgameScreen::FullgameScreen( ) : Screen{ screen_id } {
		needs< menu::MenuScreen >( );
	}

	void FullgameScreen::install( ) {
		// the game's own saves, which Continue loads the newest of, and the run saves bundled with the client. only read.
		m_saves     = folder_of( os::executable_path( ) ) + "/portal2/SAVE";
		m_run_saves = Client::run_saves_folder( );

		Screen::install( );
		if( !installed( ) )
			return;

		// the list that plays a run's demos.
		boards::DemoWatch::sources_t watch{ };
		watch.m_events    = &events( );
		watch.m_play      = member_callback< &FullgameScreen::play_watched >;
		watch.m_back      = member_callback< &FullgameScreen::watch_back >;
		watch.m_context   = this;
		watch.m_demo_ends = member_callback< &FullgameScreen::watch_ends >;
		m_watch.install( watch );

		listen< &FullgameScreen::on_finish >( );
	}

	void FullgameScreen::bind_values( model_binder_t& bind ) {
		// the parts every screen has.
		bind_badge( bind );
		bind.also( m_backdrop.bind( ui( ), model( ) ) );

		// the selected category's card.
		bind.value( "name", m_view.m_name );
		bind.value( "pb", m_view.m_pb );
		bind.value( "sum_of_best", m_view.m_sum_of_best );
		bind.value( "has_pb", m_view.m_has_pb );
		bind.value( "has_sum_of_best", m_view.m_has_sum_of_best );
		bind.value( "category", m_view.m_category );
		bind.value( "group", m_view.m_group );

		// how it starts, and the save to go on from.
		bind.value( "start_choice", m_view.m_start_choice );
		bind.value( "start", m_view.m_start );
		bind.value( "has_start_note", m_view.m_has_start_note );
		bind.value( "start_note", m_view.m_start_note );
		bind.value( "offers_betsrighter", m_view.m_offers_betsrighter );
		bind.value( "betsrighter", m_view.m_betsrighter );
		bind.value( "offers_cfg", m_view.m_offers_fly );
		bind.value( "cfg", m_view.m_fly );
		bind.value( "has_continue", m_view.m_has_continue );
		bind.value( "continue", m_view.m_continue );

		// the lists, and the card's stats.
		bind.list( "categories", category_fields, m_view.m_categories.data( ), m_view.m_category_count );
		bind.list( "starts", start_fields, m_view.m_starts.data( ), m_view.m_start_count );
		bind.also( m_stats.bind( ui( ), &store( ), model( ) ) );

		bind_runs( bind );
		bind_board( bind );
		bind_events( bind );
	}

	void FullgameScreen::bind_board( model_binder_t& bind ) {
		bind.value( "board_shown", m_board_shown );
		bind.value( "board_offered", m_board.m_offered );
		bind.value( "board_loading", m_board.m_loading );
		bind.value( "board_head", m_board.m_head );
		bind.value( "board_note", m_board.m_note );

		// a run's demos.
		bind.value( "downloading", m_board.m_downloading );
		bind.value( "download_percent", m_board.m_download_percent );
		bind.value( "download", m_board.m_download );
		bind.value( "can_practise_partner", m_board.m_can_practise_partner );

		// the runs.
		bind.list( "board_rows", board_fields, m_board.m_rows.data( ), m_board.m_count );
		bind.list( "board_window", window_fields, &m_window, m_window_count );
	}

	void FullgameScreen::bind_events( model_binder_t& bind ) {
		// the category's.
		bind.event< &FullgameScreen::select_group >( "group" );
		bind.event< &FullgameScreen::select_category >( "category" );
		bind.event< &FullgameScreen::select_start >( "start" );
		bind.event< &FullgameScreen::select_betsrighter >( "choose_betsrighter" );
		bind.event< &FullgameScreen::select_fly >( "choose_cfg" );
		bind.event< &FullgameScreen::play >( "play" );
		bind.event< &FullgameScreen::practice >( "practice" );
		bind.event< &FullgameScreen::resume >( "resume" );
		bind.event< &FullgameScreen::close >( "back" );

		// the Board tab's.
		bind.event< &FullgameScreen::pick_tab >( "board" );
		bind.event< &FullgameScreen::watch_run >( "watch_run" );
		bind.event< &FullgameScreen::scroll_board >( "scroll_board" );
		bind.event< &FullgameScreen::practise_partner >( "practise_partner" );
		bind.event< &FullgameScreen::cancel_download >( "cancel_download" );

		// and the keys, whichever tab is shown.
		bind.event< &FullgameScreen::key >( "key" );
	}

	void FullgameScreen::remove( ) {
		if( !installed( ) )
			return;

		Screen::remove( );
		m_stats.unbind( );

		// nothing plays or downloads any more.
		stop_fetch( );
		m_watch.remove( );

		get< Timer >( ).stop_watching( );

		// the board is asked for again after the next install.
		m_speedrun.remove( );
		m_board_request = speedrun::invalid_request;
		m_board_category.clear( );
		m_runs.clear( );
		m_window      = { };
		m_board       = { };
		m_board_shown = false;

		m_run_rows     = { };
		m_run_selected = -1;
		m_run_asks     = false;
	}

	// -- the timer's settings --

	// one that isn't there has no text, which is no category and no start.
	const category_t& FullgameScreen::current( ) const noexcept {
		const char*       chosen   = config( ).text( config( ).find( category_setting ) );
		const category_t* category = find_category( chosen, experimental( ) );

		return category ? *category : categories[ 0 ];
	}

	const start_choice_t& FullgameScreen::start( ) const noexcept {
		const start_choice_t* choice = find_start_choice( config( ).text( config( ).find( start_setting ) ) );

		return choice ? *choice : start_choices[ 0 ];
	}

	bool FullgameScreen::experimental( ) const noexcept {
		return config( ).toggle( config( ).find( experimental_setting ) );
	}

	bool FullgameScreen::setup_on( const char* name ) const noexcept {
		const setting_id_t toggle = config( ).find( name );

		return toggle == invalid_setting || config( ).toggle( toggle );
	}

	// -- opening and refreshing --

	bool FullgameScreen::open( ) {
		if( showing( ) )
			read_saves( );

		return Screen::open( );
	}

	void FullgameScreen::prepare( bool ) {
		m_backdrop.place( nullptr );
		read_saves( );
	}

	// the save folders are read once per opening.
	void FullgameScreen::read_saves( ) {
		m_save  = newest_save( m_saves.c_str( ) );
		m_found = find_run_saves( m_run_saves.c_str( ) );
		refresh( );
	}

	void FullgameScreen::closing( ) {
		keep_asked( );

		get< menu::MenuScreen >( ).pictures( ).show_only( picture_kind_t::any );

		// the download's thread ends by itself and is joined later, so closing never waits on the network.
		if( m_fetching )
			m_fetch_cancel.store( true, std::memory_order_relaxed );
	}

	void FullgameScreen::refresh( ) {
		const category_t& category = current( );
		refresh_card( category );

		// the main menu goes through the pictures of the category's game behind this screen.
		const picture_kind_t pictures = category.m_coop ? picture_kind_t::coop : picture_kind_t::single_player;
		get< menu::MenuScreen >( ).pictures( ).show_only( pictures );

		// the Board tab: offered for a category speedrun.com has a fullgame
		// board for, and it follows the selection. its cache lives in the user data folder.
		m_board.m_offered = !client( ).user_data( ).empty( ) && speedrun::board_key( category.m_id );

		// without the partner there is nobody to practise with.
		m_board.m_can_practise_partner = std::strcmp( category.m_id, partner_category ) == 0 &&
		                                 get< recorded_partner::RecordedPartner >( ).installed( );

		if( !m_board.m_offered )
			m_board_shown = false;

		if( m_board_shown ) {
			request_board( );
			fill_rows( );
		}

		publish( );
	}

	void FullgameScreen::refresh_card( const category_t& category ) {
		menu_choices_t choices{ };
		choices.m_category     = &category;
		choices.m_experimental = experimental( );
		choices.m_start        = &start( );
		choices.m_found        = m_found;
		choices.m_save         = m_save;
		choices.m_betsrighter  = setup_on( betsrighter_setting );
		choices.m_fly          = setup_on( fly_setting );
		m_built_revision       = store( ).revision( );
		build_menu_view( store( ), choices, m_view );

		// the runs and the stats, under the key the category's runs are kept under. the stats are read only while the
		// runs page shows.
		char key[ max_store_category ]{ };
		store_category( category, key, sizeof( key ), chapter_setup( category, choices.m_betsrighter, choices.m_fly ) );
		refresh_runs( category.m_first_map, key );

		if( !m_board_shown )
			m_stats.show( category.m_first_map, key );
	}

	void FullgameScreen::notice( const char* text ) {
		ui( ).toast( text, toast_t::info );
	}

	// -- choosing --

	void FullgameScreen::select_group( std::int32_t group ) {
		if( group < 0 || static_cast< std::size_t >( group ) >= group_count || group == m_view.m_group )
			return;

		const std::vector< std::size_t > places = group_categories( static_cast< group_t >( group ), experimental( ) );
		if( !places.empty( ) )
			select_category( static_cast< std::int32_t >( places.front( ) ) );
	}

	void FullgameScreen::select_category( std::int32_t index ) {
		if( index < 0 || static_cast< std::size_t >( index ) >= category_count )
			return;

		config( ).set_text( config( ).find( category_setting ), categories[ index ].m_id );
		refresh( );
	}

	bool FullgameScreen::select_start( std::int32_t index ) {
		if( index < 0 || static_cast< std::size_t >( index ) >= start_choice_count )
			return false;

		// a save the client doesn't have can't start a run.
		if( !m_found[ static_cast< std::size_t >( index ) ] ) {
			notice( m_view.m_start_note );
			return false;
		}

		// kept as a setting; the timer reads it there.
		config( ).set_text( config( ).find( start_setting ), start_choices[ index ].m_id );
		refresh( );

		return true;
	}

	bool FullgameScreen::next_start( ) {
		const std::size_t selected = static_cast< std::size_t >( &start( ) - start_choices );

		for( std::size_t step = 1; step < start_choice_count; ++step ) {
			const std::size_t index = ( selected + step ) % start_choice_count;
			if( m_found[ index ] )
				return select_start( static_cast< std::int32_t >( index ) );
		}

		return false;
	}

	bool FullgameScreen::select_betsrighter( std::int32_t on ) {
		return m_view.m_offers_betsrighter && choose_setup( betsrighter_setting, on != 0 );
	}

	bool FullgameScreen::select_fly( std::int32_t on ) {
		return m_view.m_offers_fly && choose_setup( fly_setting, on != 0 );
	}

	bool FullgameScreen::choose_setup( const char* name, bool on ) {
		// kept as a setting, which the timer reads when the next run starts. the PBs are that choice's now.
		if( !config( ).set_toggle( config( ).find( name ), on ) )
			return false;

		refresh( );

		return true;
	}

	// -- the keyboard and the frames --

	void FullgameScreen::key( std::int32_t key ) {
		if( run_key( key ) )
			return;

		// the selected category's row; past them all when it isn't listed.
		std::size_t row = 0;
		while( row < m_view.m_category_count && m_view.m_categories[ row ].m_index != m_view.m_category )
			++row;

		switch( key ) {
		// up and down go through the rows, left and right through the groups.
		case ui_key::up:
			if( row > 0 && row < m_view.m_category_count )
				select_category( m_view.m_categories[ row - 1 ].m_index );

			break;
		case ui_key::down:
			if( row + 1 < m_view.m_category_count )
				select_category( m_view.m_categories[ row + 1 ].m_index );

			break;
		case ui_key::left:
			select_group( m_view.m_group - 1 );
			break;
		case ui_key::right:
			select_group( m_view.m_group + 1 );
			break;

		// the buttons.
		case ui_key::enter:
		case ui_key::numpad_enter:
			play( );
			break;
		case ui_key::p:
			practice( );
			break;
		case ui_key::c:
			resume( );
			break;

		// the next start, or the other way to start a chapter.
		case ui_key::tab:
			if( m_view.m_start_choice )
				next_start( );
			else
				select_betsrighter( !m_view.m_betsrighter );

			break;
		case ui_key::f:
			select_fly( !m_view.m_fly );
			break;
		case ui_key::escape:
			// a download first, then the board, then the screen.
			if( m_fetching )
				cancel_download( );
			else if( m_board_shown )
				show_board( false );
			else
				close( );

			break;
		default:
			// B switches between the tabs, and R opens the partner screen.
			if( ui_key::character( key ) == 'b' )
				show_board( !m_board_shown );
			else if( key == ui_key::r )
				practise_partner( );

			break;
		}
	}

	void FullgameScreen::frame( const frame_event_t& event ) {
		if( map_started( event ) ) {
			close( );
			return;
		}

		// the main menu's picture, so it is the same one when this screen closes.
		const bool picture = m_backdrop.show( nullptr );
		const bool board   = poll_board( );
		const bool fetched = poll_fetch( );

		// what the store wrote since: a run that was deleted, or one that just ended.
		const bool written = store( ).revision( ) != m_built_revision;
		if( written )
			refresh_card( current( ) );

		if( picture || board || fetched || written )
			publish( );
	}
}
