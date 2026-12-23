#include "cm_finish_screen.h"

#include "callback.h"
#include "display_format.h"
#include "elements/row_window.h"
#include "find_or_add.h"
#include "screen_input.h"
#include "menus/screen_shared.h"
#include "text.h"
#include "run/timer.h"

#include <algorithm>
#include <cstddef>
#include <cstdio>
#include <cstring>

// the run-finished screen: opening over the chamber, moving between its columns,
// and what its actions do. cm_finish_details.cpp has its board column.
namespace p2sr::cm {
	namespace {
		constexpr auto column_count = static_cast< std::int32_t >( finish_column_t::count );
		constexpr auto tab_count    = static_cast< std::int32_t >( finish_board_tab_t::count );

		// "1 · The Courtesy Call".
		void chapter_label( std::size_t index, char ( &label )[ 64 ] ) {
			const auto& chapter = cm_chapters[ index ];
			std::snprintf( label, sizeof( label ), "%u \xC2\xB7 %s", static_cast< unsigned >( chapter.m_number ),
			               chapter.m_name );
		}

		// where the mode's chapters start in cm_chapters.
		std::size_t first_chapter( cm_mode_t mode ) noexcept {
			std::size_t index{ };
			while( cm_chapters[ index ].m_mode != mode )
				++index;

			return index;
		}
	}

	CmFinishScreen::~CmFinishScreen( ) {
		remove( );
	}

	bool CmFinishScreen::install( const sources_t& sources ) {
		if( !sources.m_ui )
			return false;

		remove( );
		m_sources = sources;

		// where its board starts.
		if( auto* config = sources.m_config ) {
			m_start = find_or_add( *config, board_start_setting( ) );
			if( m_start == invalid_setting )
				return false;
		}

		m_avatars.set_source( sources.m_actions.m_avatar, sources.m_actions.m_context );

		// the screen and its data model.
		Ui& ui  = *m_sources.m_ui;
		m_model = ui.create_model( model_name );
		if( m_model == invalid_model )
			return false;

		m_installed = bind_model( ) && ui.add_screen( screen_id, document );
		return m_installed;
	}

	void CmFinishScreen::remove( ) {
		m_dropdown.close( );
		m_avatars.release( );

		if( m_sources.m_events )
			m_sources.m_events->remove_listeners( this );

		if( m_sources.m_ui && m_model != invalid_model ) {
			m_sources.m_ui->close( screen_id );
			m_sources.m_ui->destroy_model( m_model );
		}

		m_model     = invalid_model;
		m_open      = false;
		m_installed = false;
		m_holding   = false;
		m_leaving   = false;
		m_sources   = { };
	}

	bool CmFinishScreen::can( finish_action_t action ) const noexcept {
		switch( action ) {
		case finish_action_t::next:
			return m_can_next;

		case finish_action_t::restart:
		case finish_action_t::menu:
			return true;
		case finish_action_t::watch:
			return m_can_watch;
		default:
			return false;
		}
	}

	bool CmFinishScreen::open( const finish_view_t& view, bool can_watch ) {
		if( !m_installed )
			return false;

		// the finished run and what surrounds it.
		show_finish( view, can_watch );
		read_comparison( );
		read_board_start( );
		m_board_tab      = static_cast< std::int32_t >( finish_board_tab_t::leaderboard );
		m_built_revision = revision( );

		build_levels( );

		if( m_current < 0 )
			m_cursor = -1;

		build_board( );
		publish( );

		if( m_open )
			return true;

		// the map ending or loading closes it, so it watches frames only while open.
		m_open = show_screen( *m_sources.m_ui, m_sources.m_events, screen_id,
		                      member_callback< &CmFinishScreen::on_frame >, this );
		if( !m_open )
			return false;

		// the game pauses behind it, as behind the stock scoreboard.
		const finish_actions_t& actions = m_sources.m_actions;
		m_holding                       = actions.m_pause && actions.m_pause( actions.m_context );
		m_pause_seen                    = false;

		return true;
	}

	// takes over the finished attempt, and starts every column on it.
	void CmFinishScreen::show_finish( const finish_view_t& view, bool can_watch ) {
		// a finish means no demo this screen played is still on.
		m_watch_list = chamber_list_t::browser;

		m_view        = view;
		m_has_eyebrow = view.m_eyebrow[ 0 ] != '\0';
		m_has_fix     = view.m_fix[ 0 ] != '\0';
		m_run_rank    = 0;

		// a coop guest's host picks the next chamber; either player restarts, the
		// guest as its Restart key does.
		m_can_next  = view.m_next >= 0 && !view.m_coop_guest;
		m_can_watch = can_watch;

		// practice with a partner from the board, when the client offers it.
		const cm_actions_t& browser = m_sources.m_browser;
		const bool partners = browser.m_partner_ready && browser.m_practice_partner && browser.m_partner_offered;
		m_can_practice      = !view.m_coop_guest && partners && browser.m_partner_offered( browser.m_context );
		m_practice_demo     = 0;

		// the level select opens at the chamber just run; Enter restarts it.
		m_current = view.m_index;
		m_cursor  = view.m_index;

		const cm_mode_t   mode    = view.m_coop ? cm_mode_t::coop : cm_mode_t::single_player;
		const std::size_t chapter = view.m_index >= 0 ? chapter_of( cm_maps[ view.m_index ].m_file )
		                                              : first_chapter( mode );
		m_chapter                 = static_cast< std::int32_t >( chapter );
		m_dropdown.close( );

		// Enter restarts, so the summary has the focus; a problem opens its details.
		focus( finish_column_t::summary );
		m_details      = view.m_boards_problem;
		m_split_cursor = 0;
	}

	// the Splits tab starts at the timer's comparison.
	void CmFinishScreen::read_comparison( ) {
		auto chosen = timer::comparison_t::personal_best;

		if( m_sources.m_config )
			timer::comparison_named( m_sources.m_config->text( m_sources.m_config->find( timer::compare_setting ) ),
			                         chosen );

		m_comparison = static_cast< std::int32_t >( chosen );
		compare_splits( );
	}

	// which board the leaderboard starts as: the friends', and at the PB or the WR.
	void CmFinishScreen::read_board_start( ) {
		// the player's friends, when Steam is there.
		const finish_actions_t& actions = m_sources.m_actions;
		m_friends.clear( );
		m_steam = m_sources.m_boards && actions.m_friend_ids && actions.m_friend_ids( actions.m_context, m_friends );
		std::sort( m_friends.begin( ), m_friends.end( ) );

		const char* start = m_sources.m_config ? m_sources.m_config->text( m_start ) : "pb";
		m_start_wr        = std::strcmp( start, "wr" ) == 0;
		m_friends_only    = m_steam && std::strcmp( start, "friends" ) == 0;
	}

	// closed by the player or an action: the game runs again.
	void CmFinishScreen::close( ) {
		m_dropdown.close( );

		// the rows let go of their pictures first.
		if( m_avatars.ready( ) ) {
			for( auto& row : m_board_rows )
				row.m_avatar[ 0 ] = row.m_avatars[ 0 ][ 0 ] = row.m_avatars[ 1 ][ 0 ] = '\0';

			publish( );
		}

		m_avatars.release( );
		hide_screen( m_installed && m_open ? m_sources.m_ui : nullptr, m_sources.m_events, screen_id,
		             member_callback< &CmFinishScreen::on_frame >, this );
		m_open = false;

		resume( );
	}

	void CmFinishScreen::resume( ) {
		if( !m_holding )
			return;

		m_holding                       = false;
		const finish_actions_t& actions = m_sources.m_actions;
		if( actions.m_resume )
			actions.m_resume( actions.m_context );
	}

	void CmFinishScreen::publish( ) {
		if( m_sources.m_ui && m_model != invalid_model )
			m_sources.m_ui->dirty_all( m_model );
	}

	// a scroll or an arrived picture changes the board's rows and window
	// only: the rest of the model isn't read again.
	void CmFinishScreen::publish_rows( ) {
		if( !m_sources.m_ui || m_model == invalid_model )
			return;

		m_sources.m_ui->dirty( m_model, "board_rows" );
		m_sources.m_ui->dirty( m_model, "board_first" );
	}

	void CmFinishScreen::notice( const char* text ) {
		if( m_sources.m_ui )
			m_sources.m_ui->toast( text, toast_t::info );
	}

	// the chapter's chambers with their times, the cursor kept where it is
	// listed, else on the chamber just run, else the first.
	void CmFinishScreen::build_levels( ) {
		chapter_label( chapter( ), m_choice.m_value );
		m_levels.fill( { } );
		m_level_count = 0;

		if( m_sources.m_store )
			m_level_count = build_rows( *m_sources.m_store, chapter( ), nullptr, { }, m_levels.data( ),
			                            m_levels.size( ) );

		bool found{ };
		bool current_listed{ };

		for( std::size_t row = 0; row < m_level_count; ++row ) {
			auto& level = m_levels[ row ];

			// the store may not have this run's PB yet.
			if( level.m_index == m_current && m_view.m_new_pb ) {
				level.m_has_pb = true;
				copy_text( level.m_pb, m_view.m_time );
			}

			found          = found || level.m_index == m_cursor;
			current_listed = current_listed || level.m_index == m_current;
		}

		if( found )
			return;

		if( !m_level_count || current_listed )
			m_cursor = m_current;
		else
			m_cursor = m_levels[ 0 ].m_index;
	}

	void CmFinishScreen::set_column( std::int32_t column ) {
		if( column < 0 || column >= column_count || column == m_column )
			return;

		m_column = column;
		publish( );
	}

	void CmFinishScreen::move_column( std::int32_t step ) {
		set_column( std::clamp( m_column + step, 0, column_count - 1 ) );
	}

	// the chapter, and the Splits tab's comparison: the timer's Compare
	// against entries, as in Settings and the CM browser.
	bool CmFinishScreen::fill_dropdown( std::int32_t owner, Dropdown& list ) {
		if( owner == compare_owner ) {
			for( std::size_t index = 0; index < timer::comparison_count; ++index )
				list.add( timer::comparison_choices( )[ index ].m_label,
				          index == static_cast< std::size_t >( m_comparison ) );

			return true;
		}

		// the chapters of this mode, which follow each other.
		const cm_mode_t mode = cm_chapters[ chapter( ) ].m_mode;
		for( std::size_t index = first_chapter( mode ); index < chapter_count; ++index ) {
			if( cm_chapters[ index ].m_mode != mode )
				break;

			char label[ 64 ];
			chapter_label( index, label );
			list.add( label, index == chapter( ) );
		}

		return true;
	}

	void CmFinishScreen::pick_dropdown( std::int32_t owner, std::size_t index ) {
		if( owner == compare_owner ) {
			choose_comparison( static_cast< std::int32_t >( index ) );
			return;
		}

		const std::size_t first = first_chapter( cm_chapters[ chapter( ) ].m_mode );
		select_chapter( static_cast< std::int32_t >( first + index ) );
	}

	void CmFinishScreen::select_chapter( std::int32_t chapter ) {
		if( chapter < 0 || static_cast< std::size_t >( chapter ) >= chapter_count || chapter == m_chapter )
			return;

		// the finished chamber's mode only.
		if( cm_chapters[ chapter ].m_mode != cm_chapters[ m_chapter ].m_mode )
			return;

		m_chapter = chapter;
		m_cursor  = -1;
		build_levels( );
		select_level( m_cursor );
	}

	void CmFinishScreen::select_level( std::int32_t index ) {
		m_cursor    = index;
		m_board_tab = static_cast< std::int32_t >( finish_board_tab_t::leaderboard );
		focus( finish_column_t::levels );
		build_board( );
		publish( );
	}

	void CmFinishScreen::pick_level( std::int32_t index ) {
		for( std::size_t row = 0; row < m_level_count; ++row ) {
			if( m_levels[ row ].m_index == index ) {
				select_level( index );
				return;
			}
		}
	}

	void CmFinishScreen::set_board_tab( std::int32_t tab ) {
		if( tab < 0 || tab >= tab_count || tab == m_board_tab )
			return;

		m_board_tab    = tab;
		m_split_cursor = 0;
		focus( finish_column_t::board );
		build_board( );
		publish( );
	}

	void CmFinishScreen::pick_split( std::int32_t index ) {
		if( index < 0 || static_cast< std::size_t >( index ) >= m_view.m_split_count )
			return;

		m_split_cursor = index;
		focus( finish_column_t::board );
		publish( );
	}

	void CmFinishScreen::choose_comparison( std::int32_t entry ) {
		if( entry < 0 || static_cast< std::size_t >( entry ) >= timer::comparison_count || entry == m_comparison )
			return;

		m_comparison     = entry;
		m_compare_turned = !m_compare_turned;
		compare_splits( );
		publish( );
	}

	// the comparison's splits as the timer has them now; a board run's
	// arrive later, and refresh_boards asks again.
	void CmFinishScreen::compare_splits( ) {
		const auto                              comparison = static_cast< timer::comparison_t >( m_comparison );
		const finish_actions_t&                 actions    = m_sources.m_actions;
		std::array< split_t, max_store_splits > splits{ };
		std::int32_t                            final_ticks = no_time;
		std::size_t                             count{ };

		if( actions.m_comparison )
			count = actions.m_comparison( actions.m_context, comparison, splits.data( ), splits.size( ), final_ticks );

		compare_finish( comparison, splits.data( ), count, final_ticks, m_view );

		// the dropdown's row shows which one it is.
		m_compare_row.m_entry = m_comparison;
		copy_text( m_compare_row.m_value, timer::comparison_choices( )[ m_comparison ].m_label );
	}

	void CmFinishScreen::pick_board( std::int32_t place ) {
		if( place < m_first || place >= m_first + static_cast< std::int32_t >( m_board_count ) )
			return;

		m_board_cursor = place;
		focus( finish_column_t::board );
		publish( );
	}

	// Up and Down within the focused column; the summary has nothing to move.
	void CmFinishScreen::step( std::int32_t step ) {
		switch( column( ) ) {
		case finish_column_t::levels:
			step_level( step );
			break;
		case finish_column_t::board:
			if( board_tab( ) == finish_board_tab_t::splits ) {
				pick_split( m_split_cursor + step );
				break;
			}

			focus_place( m_board_cursor + step, true );
			publish( );
			break;
		default:
			break;
		}
	}

	void CmFinishScreen::step_level( std::int32_t step ) {
		for( std::size_t row = 0; row < m_level_count; ++row ) {
			const std::size_t next = row + static_cast< std::size_t >( step );
			if( m_levels[ row ].m_index == m_cursor && next < m_level_count ) {
				select_level( m_levels[ next ].m_index );
				return;
			}
		}
	}

	// Enter: the focused column's default, which for the summary is Restart.
	void CmFinishScreen::act_on_column( std::int32_t runner ) {
		switch( column( ) ) {
		case finish_column_t::levels:
			if( m_cursor == m_current )
				activate( finish_action_t::restart );
			else if( m_view.m_coop_guest )
				notice( "Your host picks the next chamber" );
			else if( m_cursor < 0 )
				notice( "No chamber is picked" );
			else
				leave( m_cursor );

			break;
		case finish_column_t::board:
			watch_place( runner );
			break;
		default:
			activate( finish_action_t::restart );
			break;
		}
	}

	// watches the board row the cursor is on: a coop runner's own demo when they
	// have one, else the run's.
	void CmFinishScreen::watch_place( std::int32_t runner ) {
		const finish_board_row_t* row = bound_place( m_board_cursor );
		if( !row )
			return;

		// the run that just finished: its demo is on this computer.
		if( row->m_run && runner < 0 ) {
			activate( finish_action_t::watch );
			return;
		}

		if( !row->m_has_demo || !m_sources.m_actions.m_watch_board ) {
			notice( "This run has no demo to watch" );
			return;
		}

		const bool a_runner = runner >= 0 && runner <= 1;
		const bool own      = a_runner && row->m_coop && row->m_has_runner_demo[ runner ];

		m_watch_map  = m_cursor;
		m_watch_demo = own ? row->m_runner_demo[ runner ] : row->m_demo;
		leave( board_watch_after_leave );
	}

	void CmFinishScreen::key( std::int32_t key ) {
		switch( key ) {
		case ui_key::space: {
			const bool on_splits = column( ) == finish_column_t::board && board_tab( ) == finish_board_tab_t::splits;
			m_dropdown.open( on_splits ? compare_owner : chapter_owner );

			break;
		}
		case ui_key::i:
			toggle_details( );
			break;
		case ui_key::r:
			activate( finish_action_t::restart );
			break;
		case ui_key::n:
			activate( finish_action_t::next );
			break;
		case ui_key::m:
			activate( finish_action_t::menu );
			break;
		case ui_key::w:
			activate( finish_action_t::watch );
			break;
		case ui_key::left:
			move_column( -1 );
			break;
		case ui_key::right:
			move_column( 1 );
			break;
		case ui_key::up:
			step( -1 );
			break;
		case ui_key::down:
			step( 1 );
			break;
		case ui_key::page_up:
			select_chapter( m_chapter - 1 );
			break;
		case ui_key::page_down:
			select_chapter( m_chapter + 1 );
			break;
		case ui_key::tab:
			set_board_tab( ( m_board_tab + 1 ) % tab_count );
			break;
		case ui_key::enter:
		case ui_key::numpad_enter:
			act_on_column( );
			break;
		case ui_key::escape:
			close( );
			break;
		default:
			break;
		}
	}

	void CmFinishScreen::activate( finish_action_t action ) {
		const finish_actions_t& actions = m_sources.m_actions;
		void* const             context = actions.m_context;

		switch( action ) {
		case finish_action_t::restart:
			close( );

			if( !actions.m_restart || !actions.m_restart( context ) )
				notice( "The chamber couldn't restart" );

			break;
		case finish_action_t::next:
			if( !m_can_next ) {
				notice( m_view.m_coop_guest ? "Your host picks the next chamber" : "This is the last chamber" );
				break;
			}

			leave( m_view.m_next );
			break;
		case finish_action_t::menu:
			leave( menu_after_leave );
			break;
		case finish_action_t::watch:
			if( !m_can_watch ) {
				notice( "This attempt's demo wasn't recorded" );
				break;
			}

			// played over the map, the demo stops at once: the chamber's
			// game session closes as the demo starts, and that ends the
			// demo too. from the menu it plays, as from the browser.
			leave( watch_after_leave );
			break;
		default:
			break;
		}
	}

	// a chamber, Main menu and Watch leave the map first; the chamber starts
	// or the demo plays once the game is at its menu.
	void CmFinishScreen::leave( std::int32_t next ) {
		const finish_actions_t& actions = m_sources.m_actions;

		// the pause ends with the map, and the GameUI it raised is the
		// menu's own, as when the stock scoreboard's buttons leave it.
		const bool held = m_holding;
		m_holding       = false;
		close( );

		if( !actions.m_leave || !actions.m_leave( actions.m_context ) ) {
			if( held && actions.m_resume )
				actions.m_resume( actions.m_context );

			notice( "Couldn't leave the chamber" );
			return;
		}

		// wait for the menu, and act there.
		m_after_leave = next;

		if( m_sources.m_events && !m_leaving ) {
			m_leaving = true;
			m_at_menu = false;
			m_left    = false;
			m_sources.m_events->add_listener< frame_event_t >( member_callback< &CmFinishScreen::on_leaving >, this );
		}
	}

	// moves when the boards or the store have something new.
	std::uint32_t CmFinishScreen::revision( ) const {
		const auto&         browser = m_sources.m_browser;
		const std::uint32_t boards  = browser.m_board_revision ? browser.m_board_revision( browser.m_context ) : 0;
		const std::uint32_t store   = m_sources.m_store ? m_sources.m_store->revision( ) : 0;

		return boards + store;
	}

	void CmFinishScreen::refresh_boards( ) {
		const auto current = revision( );
		if( current == m_built_revision )
			return;

		m_built_revision = current;
		compare_splits( );
		build_levels( );
		build_board( true );
		publish( );

		// practice waits for the boards to say who was which robot.
		if( m_practice_demo > 0 )
			start_practice( m_practice_demo );
	}

	const finish_board_row_t* CmFinishScreen::bound_place( std::int32_t place ) const noexcept {
		if( place < m_first || static_cast< std::size_t >( place - m_first ) >= m_board_count )
			return nullptr;

		return &m_board_rows[ row_window_slot( place, m_capacity ) ];
	}

	void CmFinishScreen::video_board( std::int32_t place, std::int32_t runner ) {
		const finish_board_row_t* row     = bound_place( place );
		const cm_actions_t&       browser = m_sources.m_browser;

		// has this runner a video?
		const bool a_runner  = runner >= 0 && runner <= 1;
		const bool has_video = a_runner && row && row->m_entry >= 0 && row->m_has_runner_video[ runner ];
		const bool can_open  = m_cursor >= 0 && browser.m_watch_video;

		// open it.
		const bool opened = has_video && can_open &&
		                    browser.m_watch_video( browser.m_context, cm_maps[ m_cursor ].m_file, row->m_entry,
		                                           runner );
		if( !opened ) {
			notice( "The video couldn't be opened" );
			return;
		}

		notice( "The video opens in your browser" );
	}

	void CmFinishScreen::practice_board( std::int32_t place, std::int32_t runner ) {
		const finish_board_row_t* row      = bound_place( place );
		const bool                a_runner = runner >= 0 && runner <= 1;
		const bool                has_demo = a_runner && row && row->m_coop && row->m_has_runner_demo[ runner ];
		if( !m_can_practice || !has_demo || m_cursor < 0 ) {
			notice( "The chamber couldn't start with this partner" );
			return;
		}

		m_practice_demo = 0;
		m_practice_map  = m_cursor;
		start_practice( row->m_runner_demo[ runner ] );
	}

	// an older run doesn't say which robot each player was: practice waits
	// for their demo to say (refresh_boards asks again as the boards
	// answer), then leaves the map and starts at the menu.
	void CmFinishScreen::start_practice( std::int64_t demo ) {
		const cm_actions_t& browser = m_sources.m_browser;
		const bool          waited  = m_practice_demo == demo;
		m_practice_demo             = 0;

		if( m_practice_map < 0 || !browser.m_partner_ready )
			return;

		// does the client know which robot they were?
		switch( browser.m_partner_ready( browser.m_context, cm_maps[ m_practice_map ].m_file, demo ) ) {
		case partner_ready_t::ready:
			m_watch_map  = m_practice_map;
			m_watch_demo = demo;
			leave( board_practice_after_leave );
			break;
		case partner_ready_t::waiting:
			m_practice_demo = demo;

			if( !waited )
				notice( "Reading this player's demo to see which robot they were" );

			break;
		default:
			notice( "Couldn't tell which robot this player was" );
			break;
		}
	}

	// only while open: the map ending or loading closes it, and so does its
	// pause ending without it (a second Esc the engine took): either way
	// there is nothing left to unpause.
	void CmFinishScreen::on_frame( const frame_event_t& event ) {
		if( !map_started( event ) ) {
			m_holding = false;
			close( );

			return;
		}

		refresh_boards( );

		// the pictures that arrived show with the next rows the list binds,
		// or once it settles.
		m_avatars.tick( event.m_frame_time );

		if( m_avatars.take_arrivals( ) ) {
			show_avatars( );
			publish_rows( );
		}

		// does the pause still hold? it may take a few frames to begin.
		const finish_actions_t& actions = m_sources.m_actions;
		if( !m_holding || !actions.m_paused )
			return;

		if( actions.m_paused( actions.m_context ) )
			m_pause_seen = true;
		else if( m_pause_seen ) {
			m_holding = false;
			close( );
		}
	}

	// after a chamber, Main menu or Watch: waits until a frame after the game
	// reached its menu. the main menu opens on that first frame, and what started
	// before it would end up under it. a new map instead ends the wait.
	void CmFinishScreen::on_leaving( const frame_event_t& event ) {
		const bool in_map  = map_started( event );
		const bool at_menu = !event.m_state->m_loading && event.m_state->m_map[ 0 ] == '\0';
		const bool ready   = at_menu && m_at_menu;
		const bool new_map = in_map && m_left;

		m_at_menu = at_menu;
		m_left    = m_left || !in_map;

		if( !ready && !new_map )
			return;

		m_leaving = false;
		m_sources.m_events->remove_listener< frame_event_t >( member_callback< &CmFinishScreen::on_leaving >, this );

		if( ready )
			act_at_menu( );
	}

	// what leave( ) was asked for, now that the game is at its menu.
	void CmFinishScreen::act_at_menu( ) {
		const finish_actions_t& actions = m_sources.m_actions;

		// a chamber.
		if( m_after_leave >= 0 && static_cast< std::size_t >( m_after_leave ) < cm_map_count ) {
			if( !actions.m_next || !actions.m_next( actions.m_context, cm_maps[ m_after_leave ].m_file ) )
				notice( "The next chamber couldn't start" );

			return;
		}

		switch( m_after_leave ) {
		case watch_after_leave: {
			char title[ 128 ];
			std::snprintf( title, sizeof( title ), "%s \xC2\xB7 this run \xC2\xB7 %s", m_view.m_name, m_view.m_time );
			watch_started( actions.m_watch && actions.m_watch( actions.m_context, title ) );

			break;
		}
		case board_watch_after_leave:
			watch_started( actions.m_watch_board( actions.m_context, cm_maps[ m_watch_map ].m_file, m_watch_demo ) );
			break;
		case board_practice_after_leave: {
			// the chamber list this screen goes back to stays its own.
			const cm_actions_t&  browser = m_sources.m_browser;
			const chamber_list_t list    = m_chamber_list;
			const bool           started = browser.m_practice_partner &&
			                     browser.m_practice_partner( browser.m_context, cm_maps[ m_watch_map ].m_file,
			                                                 m_watch_demo );
			m_chamber_list = list;

			if( !started )
				notice( "The chamber couldn't start with this partner" );

			break;
		}
		default:
			break;
		}
	}

	// a demo that plays comes back to the session's chamber list.
	void CmFinishScreen::watch_started( bool playing ) {
		if( playing )
			m_watch_list = m_chamber_list;
		else
			notice( "The demo couldn't play" );
	}
}
