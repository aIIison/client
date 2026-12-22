#include "cm_finish_screen.h"

#include "cm_bind.h"
#include "display_format.h"
#include "elements/row_window.h"
#include "screen_input.h"
#include "menus/screen_shared.h"
#include "text.h"
#include "run/timer.h"

#include <algorithm>
#include <cstddef>
#include <cstdio>
#include <cstring>

namespace p2sr::cm {
	namespace {
		constexpr std::int32_t action_count = static_cast< std::int32_t >( finish_action_t::count );
		constexpr std::int32_t column_count = static_cast< std::int32_t >( finish_column_t::count );
		constexpr std::int32_t tab_count    = static_cast< std::int32_t >( finish_board_tab_t::count );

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

		const ui_field_t spark_fields[]{
		    { "height", ui_value_t::integer, offsetof( finish_bar_t, m_height ), 0 },
		    { "pb", ui_value_t::toggle, offsetof( finish_bar_t, m_pb ), 0 },
		    { "time", ui_value_t::text, offsetof( finish_bar_t, m_time ), sizeof( finish_bar_t::m_time ) },
		};

		const ui_field_t board_fields[]{
		    { "gap", ui_value_t::text, offsetof( finish_board_row_t, m_gap ), sizeof( finish_board_row_t::m_gap ) },
		    { "avatar", ui_value_t::text, offsetof( finish_board_row_t, m_avatar ),
		      sizeof( finish_board_row_t::m_avatar ) },
		    { "runner_friend", ui_value_t::toggle, offsetof( finish_board_row_t, m_friends[ 0 ] ), 0 },
		    { "partner_friend", ui_value_t::toggle, offsetof( finish_board_row_t, m_friends[ 1 ] ), 0 },
		    { "runner_avatar", ui_value_t::text, offsetof( finish_board_row_t, m_avatars[ 0 ] ),
		      sizeof( finish_board_row_t::m_avatars[ 0 ] ) },
		    { "partner_avatar", ui_value_t::text, offsetof( finish_board_row_t, m_avatars[ 1 ] ),
		      sizeof( finish_board_row_t::m_avatars[ 1 ] ) },
		    { "rank", ui_value_t::text, offsetof( finish_board_row_t, m_rank ), sizeof( finish_board_row_t::m_rank ) },
		    { "name", ui_value_t::text, offsetof( finish_board_row_t, m_name ), sizeof( finish_board_row_t::m_name ) },
		    { "time", ui_value_t::text, offsetof( finish_board_row_t, m_time ), sizeof( finish_board_row_t::m_time ) },
		    { "is_friend", ui_value_t::toggle, offsetof( finish_board_row_t, m_friend ), 0 },
		    { "you", ui_value_t::toggle, offsetof( finish_board_row_t, m_you ), 0 },
		    { "has_demo", ui_value_t::toggle, offsetof( finish_board_row_t, m_has_demo ), 0 },
		    { "coop", ui_value_t::toggle, offsetof( finish_board_row_t, m_coop ), 0 },
		    { "roles", ui_value_t::toggle, offsetof( finish_board_row_t, m_roles ), 0 },
		    { "runner", ui_value_t::text, offsetof( finish_board_row_t, m_runners[ 0 ] ),
		      sizeof( finish_board_row_t::m_runners[ 0 ] ) },
		    { "partner", ui_value_t::text, offsetof( finish_board_row_t, m_runners[ 1 ] ),
		      sizeof( finish_board_row_t::m_runners[ 1 ] ) },
		    { "place", ui_value_t::integer, offsetof( finish_board_row_t, m_place ), 0 },
		    { "runner_has_demo", ui_value_t::toggle, offsetof( finish_board_row_t, m_has_runner_demo[ 0 ] ), 0 },
		    { "partner_has_demo", ui_value_t::toggle, offsetof( finish_board_row_t, m_has_runner_demo[ 1 ] ), 0 },
		    { "runner_has_video", ui_value_t::toggle, offsetof( finish_board_row_t, m_has_runner_video[ 0 ] ), 0 },
		    { "partner_has_video", ui_value_t::toggle, offsetof( finish_board_row_t, m_has_runner_video[ 1 ] ), 0 },
		};
	}

	CmFinishScreen::~CmFinishScreen( ) {
		remove( );
	}

	bool CmFinishScreen::install( const sources_t& sources ) {
		if( !sources.m_ui )
			return false;

		remove( );
		m_sources = sources;
		if( auto* config = sources.m_config ) {
			const auto& info = board_start_setting( );
			m_start          = config->find( info.m_name );
			if( m_start == invalid_setting )
				m_start = config->add( info );
			if( m_start == invalid_setting )
				return false;
		}
		m_avatars.set_source( sources.m_actions.m_avatar, sources.m_actions.m_context );

		Ui& ui  = *m_sources.m_ui;
		m_model = ui.create_model( model_name );
		if( m_model == invalid_model )
			return false;

		finish_view_t& view  = m_view;
		bool           bound = ui.bind_toggle( m_model, "can_next", &m_can_next ) &&
		             ui.bind_toggle( m_model, "can_watch", &m_can_watch ) &&
		             ui.bind_toggle( m_model, "has_eyebrow", &m_has_eyebrow ) &&
		             ui.bind_toggle( m_model, "has_fix", &m_has_fix ) &&
		             ui.bind_integer( m_model, "column", &m_column ) &&
		             ui.bind_integer( m_model, "split_cursor", &m_split_cursor ) &&
		             ui.bind_integer( m_model, "cursor", &m_cursor ) &&
		             ui.bind_integer( m_model, "current", &m_current ) &&
		             ui.bind_integer( m_model, "board_tab", &m_board_tab ) &&
		             ui.bind_integer( m_model, "board_cursor", &m_board_cursor ) &&
		             ui.bind_toggle( m_model, "has_board", &m_has_board ) &&
		             ui.bind_toggle( m_model, "has_spark", &m_has_spark ) &&
		             ui.bind_list( m_model, "levels", chamber_row_fields, field_count( chamber_row_fields ),
		                           m_levels.data( ), sizeof( chamber_row_t ), &m_level_count ) &&
		             ui.bind_list( m_model, "chapters", choice_fields, field_count( choice_fields ), &m_choice,
		                           sizeof( choice_row_t ), &m_choice_count ) &&
		             ui.bind_list( m_model, "compare_rows", choice_fields, field_count( choice_fields ), &m_compare_row,
		                           sizeof( choice_row_t ), &m_compare_count ) &&
		             ui.bind_list( m_model, "board_rows", board_fields, field_count( board_fields ),
		                           m_board_rows.data( ), sizeof( finish_board_row_t ), &m_board_count ) &&
		             ui.bind_list( m_model, "bars", spark_fields, field_count( spark_fields ), m_spark.data( ),
		                           sizeof( finish_bar_t ), &m_spark_count );
		const auto text = [ & ]( const char* name, char* buffer, std::size_t size ) {
			bound = bound && ui.bind_text( m_model, name, buffer, size );
		};
		const auto toggle = [ & ]( const char* name, bool* value ) {
			bound = bound && ui.bind_toggle( m_model, name, value );
		};
		toggle( "picking", &m_picking );
		toggle( "can_practice", &m_can_practice );
		toggle( "board_coop", &m_board_coop );
		toggle( "details", &m_details );
		text( "picked", m_picked, sizeof( m_picked ) );
		toggle( "friends_only", &m_friends_only );
		toggle( "has_pb", &m_has_pb );
		toggle( "can_wr", &m_can_wr );
		toggle( "steam", &m_steam );
		toggle( "nearest", &m_nearest );
		toggle( "compare_turned", &m_compare_turned );
		bound = bound && ui.bind_integer( m_model, "board_first", &m_first ) &&
		        ui.bind_integer( m_model, "board_total", &m_total ) &&
		        ui.bind_integer( m_model, "board_serial", &m_serial ) &&
		        ui.bind_integer( m_model, "board_capacity", &m_capacity );
		text( "board_note", m_board_note, sizeof( m_board_note ) );
		text( "spark_note", m_spark_note, sizeof( m_spark_note ) );
		text( "eyebrow", view.m_eyebrow, sizeof( view.m_eyebrow ) );
		text( "name", view.m_name, sizeof( view.m_name ) );
		text( "time", view.m_time, sizeof( view.m_time ) );
		text( "delta", view.m_delta, sizeof( view.m_delta ) );
		text( "pb_label", view.m_pb_label, sizeof( view.m_pb_label ) );
		text( "pb", view.m_pb, sizeof( view.m_pb ) );
		text( "golds", view.m_golds, sizeof( view.m_golds ) );
		text( "sum_of_best", view.m_sum_of_best, sizeof( view.m_sum_of_best ) );
		text( "rank", view.m_rank, sizeof( view.m_rank ) );
		text( "world_record", view.m_world_record, sizeof( view.m_world_record ) );
		text( "gap_label", view.m_gap_label, sizeof( view.m_gap_label ) );
		text( "gap", view.m_gap, sizeof( view.m_gap ) );
		text( "status", view.m_status, sizeof( view.m_status ) );
		text( "fix", view.m_fix, sizeof( view.m_fix ) );
		text( "boards", view.m_boards, sizeof( view.m_boards ) );
		text( "next_label", view.m_next_label, sizeof( view.m_next_label ) );
		text( "partner_wait", view.m_partner_wait, sizeof( view.m_partner_wait ) );
		toggle( "has_delta", &view.m_has_delta );
		toggle( "behind", &view.m_behind );
		toggle( "has_gap", &view.m_has_gap );
		toggle( "gap_behind", &view.m_gap_behind );
		toggle( "board_known", &view.m_board_known );
		toggle( "new_pb", &view.m_new_pb );
		toggle( "saved", &view.m_saved );
		toggle( "golds_shown", &view.m_golds_shown );
		toggle( "boards_problem", &view.m_boards_problem );
		toggle( "coop_guest", &view.m_coop_guest );
		toggle( "partner_waited", &view.m_partner_waited );
		constexpr std::size_t own_fields = 8;
		ui_field_t            split_fields[ own_fields + pill_field_count ]{
            { "name", ui_value_t::text, offsetof( finish_split_t, m_name ), sizeof( finish_split_t::m_name ) },
            { "time", ui_value_t::text, offsetof( finish_split_t, m_time ), sizeof( finish_split_t::m_time ) },
            { "gold", ui_value_t::toggle, offsetof( finish_split_t, m_gold ), 0 },
            { "compare", ui_value_t::text, offsetof( finish_split_t, m_compare ), sizeof( finish_split_t::m_compare ) },
            { "delta", ui_value_t::text, offsetof( finish_split_t, m_delta ), sizeof( finish_split_t::m_delta ) },
            { "compared", ui_value_t::toggle, offsetof( finish_split_t, m_compared ), 0 },
            { "ahead", ui_value_t::toggle, offsetof( finish_split_t, m_ahead ), 0 },
            { "behind", ui_value_t::toggle, offsetof( finish_split_t, m_behind ), 0 },
        };
		pill_fields( offsetof( finish_split_t, m_blue ), offsetof( finish_split_t, m_orange ),
		             split_fields + own_fields );
		bound = bound &&
		        ui.bind_list( m_model, "splits", split_fields, sizeof( split_fields ) / sizeof( split_fields[ 0 ] ),
		                      view.m_splits, sizeof( finish_split_t ), &view.m_split_count );
		const ui_field_t wait_fields[]{
		    { "name", ui_value_t::text, offsetof( finish_wait_t, m_name ), sizeof( finish_wait_t::m_name ) },
		    { "time", ui_value_t::text, offsetof( finish_wait_t, m_time ), sizeof( finish_wait_t::m_time ) },
		    { "waited", ui_value_t::text, offsetof( finish_wait_t, m_waited ), sizeof( finish_wait_t::m_waited ) },
		};
		bound = bound &&
		        ui.bind_list( m_model, "waits", wait_fields, sizeof( wait_fields ) / sizeof( wait_fields[ 0 ] ),
		                      view.m_waits, sizeof( finish_wait_t ), &view.m_wait_count );

		const auto event = [ & ]( const char* name, ui_event_fn_t callback ) {
			bound = bound && ui.bind_event( m_model, name, callback, this );
		};
		event( "column", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t column{ };
			if( argument_number( arguments, count, column ) )
				static_cast< CmFinishScreen* >( context )->set_column( column );
		} );
		Dropdown::source_t dropdown{ };
		dropdown.m_context = this;
		// the chapter, and the Splits tab's comparison: the timer's Compare
		// against entries, as in Settings and the CM browser.
		dropdown.m_fill = []( void* context, std::int32_t owner, Dropdown& list ) {
			const auto* screen = static_cast< CmFinishScreen* >( context );
			if( owner == compare_owner ) {
				for( std::size_t index = 0; index < timer::comparison_count; ++index )
					list.add( timer::comparison_choices( )[ index ].m_label,
					          index == static_cast< std::size_t >( screen->m_comparison ) );
				return true;
			}
			const cm_mode_t mode = cm_chapters[ screen->chapter( ) ].m_mode;
			for( std::size_t index = first_chapter( mode );
			     index < chapter_count && cm_chapters[ index ].m_mode == mode; ++index ) {
				char label[ 64 ];
				chapter_label( index, label );
				list.add( label, index == screen->chapter( ) );
			}
			return true;
		};
		dropdown.m_pick = []( void* context, std::int32_t owner, std::size_t index ) {
			auto* screen = static_cast< CmFinishScreen* >( context );
			if( owner == compare_owner )
				screen->choose_comparison( static_cast< std::int32_t >( index ) );
			else
				screen->select_chapter(
				    static_cast< std::int32_t >( first_chapter( cm_chapters[ screen->chapter( ) ].m_mode ) + index ) );
		};
		bound = bound && m_dropdown.bind( ui, m_model, dropdown );
		event( "details", []( void* context, const char* const*, std::size_t ) {
			auto* screen      = static_cast< CmFinishScreen* >( context );
			screen->m_details = !screen->m_details;
			screen->publish( );
		} );
		event( "friends", []( void* context, const char* const*, std::size_t ) {
			static_cast< CmFinishScreen* >( context )->toggle_friends( );
		} );
		event( "jump", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t wr{ };
			if( argument_number( arguments, count, wr ) )
				static_cast< CmFinishScreen* >( context )->jump_board( wr != 0 );
		} );
		event( "scroll_board", []( void* context, const char* const* arguments, std::size_t count ) {
			auto*        screen = static_cast< CmFinishScreen* >( context );
			std::int32_t first{ };
			if( argument_number( arguments, count, first ) && screen->m_open && first != screen->m_first ) {
				screen->show_window( first );
				screen->publish_rows( );
			}
		} );
		event( "play_selected", []( void* context, const char* const*, std::size_t ) {
			auto* screen     = static_cast< CmFinishScreen* >( context );
			screen->m_column = static_cast< std::int32_t >( finish_column_t::levels );
			screen->act_on_column( );
		} );
		event( "pick", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t index{ };
			if( argument_number( arguments, count, index ) )
				static_cast< CmFinishScreen* >( context )->pick_level( index );
		} );
		event( "load", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t index{ };
			auto*        screen = static_cast< CmFinishScreen* >( context );
			if( argument_number( arguments, count, index ) ) {
				screen->pick_level( index );
				screen->act_on_column( );
			}
		} );
		event( "tab", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t tab{ };
			if( argument_number( arguments, count, tab ) )
				static_cast< CmFinishScreen* >( context )->set_board_tab( tab );
		} );
		event( "pick_split", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t index{ };
			if( argument_number( arguments, count, index ) )
				static_cast< CmFinishScreen* >( context )->pick_split( index );
		} );
		event( "pick_board", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t row{ };
			if( argument_number( arguments, count, row ) )
				static_cast< CmFinishScreen* >( context )->pick_board( row );
		} );
		// watch_board(place) plays the place's demo; a coop row's players
		// pass their own runner, watch_board(place, runner).
		event( "watch_board", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t row{ };
			std::int32_t runner{ -1 };
			auto*        screen = static_cast< CmFinishScreen* >( context );
			if( argument_number( arguments, count, row ) ) {
				argument_number( arguments, count, runner, 1 );
				screen->pick_board( row );
				screen->act_on_column( runner );
			}
		} );
		// a board run's player's video, and practice with them as the
		// recorded partner: video_board(place, runner),
		// practice_board(place, runner).
		event( "video_board", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t place{ };
			std::int32_t runner{ };
			if( argument_number( arguments, count, place ) && argument_number( arguments, count, runner, 1 ) )
				static_cast< CmFinishScreen* >( context )->video_board( place, runner );
		} );
		event( "practice_board", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t place{ };
			std::int32_t runner{ };
			if( argument_number( arguments, count, place ) && argument_number( arguments, count, runner, 1 ) )
				static_cast< CmFinishScreen* >( context )->practice_board( place, runner );
		} );
		event( "select", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t action{ };
			if( argument_number( arguments, count, action ) && action >= 0 && action < action_count )
				static_cast< CmFinishScreen* >( context )->activate( static_cast< finish_action_t >( action ) );
		} );
		event( "key", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t key{ };
			if( argument_number( arguments, count, key ) )
				static_cast< CmFinishScreen* >( context )->key( key );
		} );

		bound       = bound && ui.add_screen( screen_id, document );
		m_installed = bound;
		return bound;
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
		// either coop player restarts.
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

		// a finish means no demo this screen played is still on.
		m_watch_list = chamber_list_t::browser;
		// a coop guest's host picks the next chamber; either player
		// restarts, the guest as its Restart key does.
		m_view        = view;
		m_has_eyebrow = view.m_eyebrow[ 0 ] != '\0';
		m_has_fix     = view.m_fix[ 0 ] != '\0';
		m_can_next    = view.m_next >= 0 && !view.m_coop_guest;
		m_can_watch   = can_watch;

		// the level select opens at the chamber just run; Enter restarts it.
		m_current = view.m_index;
		m_cursor  = view.m_index;
		m_chapter = view.m_index >= 0 ? static_cast< std::int32_t >( chapter_of( cm_maps[ view.m_index ].m_file ) )
		                              : static_cast< std::int32_t >(
		                                    first_chapter( view.m_coop ? cm_mode_t::coop : cm_mode_t::single_player ) );
		m_column  = static_cast< std::int32_t >( finish_column_t::summary );
		m_dropdown.close( );
		m_details      = view.m_boards_problem;
		m_split_cursor = 0;
		m_run_rank     = 0;
		// the Splits tab starts at the timer's comparison.
		auto chosen = timer::comparison_t::personal_best;
		if( m_sources.m_config )
			timer::comparison_named( m_sources.m_config->text( m_sources.m_config->find( timer::compare_setting ) ),
			                         chosen );
		m_comparison = static_cast< std::int32_t >( chosen );
		compare_splits( );
		m_friends.clear( );
		const auto& callbacks = m_sources.m_actions;
		m_steam               = m_sources.m_boards && callbacks.m_friend_ids &&
		          callbacks.m_friend_ids( callbacks.m_context, m_friends );
		std::sort( m_friends.begin( ), m_friends.end( ) );
		const char* start   = m_sources.m_config ? m_sources.m_config->text( m_start ) : "pb";
		m_start_wr          = std::strcmp( start, "wr" ) == 0;
		m_friends_only      = m_steam && std::strcmp( start, "friends" ) == 0;
		m_board_tab         = static_cast< std::int32_t >( finish_board_tab_t::leaderboard );
		m_built_revision    = revision( );
		m_practice_demo     = 0;
		const auto& browser = m_sources.m_browser;
		m_can_practice      = !view.m_coop_guest && browser.m_partner_ready && browser.m_practice_partner &&
		                 browser.m_partner_offered && browser.m_partner_offered( browser.m_context );
		build_levels( );
		if( m_current < 0 )
			m_cursor = -1;
		build_board( );
		publish( );
		if( m_open )
			return true;

		// the map ending or loading closes it, so it watches frames only while open.
		m_open = show_screen( *m_sources.m_ui, m_sources.m_events, screen_id, &on_frame, this );
		if( !m_open )
			return false;

		// the game pauses behind it, as behind the stock scoreboard.
		const finish_actions_t& actions = m_sources.m_actions;
		m_holding                       = actions.m_pause && actions.m_pause( actions.m_context );
		m_pause_seen                    = false;
		return true;
	}

	// closed by the player or an action: the game runs again.
	void CmFinishScreen::close( ) {
		m_dropdown.close( );
		if( m_avatars.ready( ) ) {
			for( auto& row : m_board_rows )
				row.m_avatar[ 0 ] = row.m_avatars[ 0 ][ 0 ] = row.m_avatars[ 1 ][ 0 ] = '\0';
			publish( );
		}
		m_avatars.release( );
		hide_screen( m_installed && m_open ? m_sources.m_ui : nullptr, m_sources.m_events, screen_id, &on_frame, this );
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
		m_level_count = m_sources.m_store ? build_rows( *m_sources.m_store, static_cast< std::size_t >( m_chapter ),
		                                                nullptr, { }, m_levels.data( ), m_levels.size( ) )
		                                  : 0;
		bool found    = false;
		for( std::size_t row = 0; row < m_level_count; ++row ) {
			auto& level = m_levels[ row ];
			if( level.m_index == m_current && m_view.m_new_pb ) {
				level.m_has_pb = true;
				copy_text( level.m_pb, m_view.m_time );
			}
			found = found || level.m_index == m_cursor;
		}
		if( found )
			return;
		if( !m_level_count ) {
			m_cursor = m_current;
			return;
		}

		m_cursor = -1;
		for( std::size_t row = 0; row < m_level_count; ++row ) {
			if( m_levels[ row ].m_index == m_current )
				m_cursor = m_current;
		}
		if( m_cursor < 0 && m_level_count > 0 )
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

	void CmFinishScreen::select_chapter( std::int32_t chapter ) {
		if( chapter < 0 || static_cast< std::size_t >( chapter ) >= chapter_count || chapter == m_chapter ||
		    cm_chapters[ chapter ].m_mode != cm_chapters[ m_chapter ].m_mode )
			return;

		m_chapter = chapter;
		m_cursor  = -1;
		build_levels( );
		select_level( m_cursor );
	}

	void CmFinishScreen::select_level( std::int32_t index ) {
		m_cursor    = index;
		m_column    = static_cast< std::int32_t >( finish_column_t::levels );
		m_board_tab = static_cast< std::int32_t >( finish_board_tab_t::leaderboard );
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
		m_column       = static_cast< std::int32_t >( finish_column_t::board );
		m_split_cursor = 0;
		build_board( );
		publish( );
	}

	void CmFinishScreen::pick_split( std::int32_t index ) {
		if( index < 0 || static_cast< std::size_t >( index ) >= m_view.m_split_count )
			return;

		m_split_cursor = index;
		m_column       = static_cast< std::int32_t >( finish_column_t::board );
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
		const std::size_t                       count       = actions.m_comparison
		                                                          ? actions.m_comparison( actions.m_context, comparison, splits.data( ),
		                                                                                  splits.size( ), final_ticks )
		                                                          : 0;
		compare_finish( comparison, splits.data( ), count, final_ticks, m_view );
		m_compare_row.m_entry = m_comparison;
		copy_text( m_compare_row.m_value, timer::comparison_choices( )[ m_comparison ].m_label );
	}

	void CmFinishScreen::pick_board( std::int32_t place ) {
		if( place < m_first || place >= m_first + static_cast< std::int32_t >( m_board_count ) )
			return;

		m_board_cursor = place;
		m_column       = static_cast< std::int32_t >( finish_column_t::board );
		publish( );
	}

	// Up and Down within the focused column; the summary has nothing to move.
	void CmFinishScreen::step( std::int32_t step ) {
		if( m_column == static_cast< std::int32_t >( finish_column_t::levels ) ) {
			for( std::size_t row = 0; row < m_level_count; ++row ) {
				const std::size_t next = row + static_cast< std::size_t >( step );
				if( m_levels[ row ].m_index == m_cursor && next < m_level_count ) {
					select_level( m_levels[ next ].m_index );
					return;
				}
			}
		} else if( m_column == static_cast< std::int32_t >( finish_column_t::board ) ) {
			if( board_tab( ) == finish_board_tab_t::splits ) {
				const auto next = m_split_cursor + step;
				if( next >= 0 && static_cast< std::size_t >( next ) < m_view.m_split_count ) {
					m_split_cursor = next;
					publish( );
				}
				return;
			}
			focus_place( m_board_cursor + step, true );
			publish( );
		}
	}

	// Enter: the focused column's default, which for the summary is Restart.
	void CmFinishScreen::act_on_column( std::int32_t runner ) {
		switch( static_cast< finish_column_t >( m_column ) ) {
		case finish_column_t::levels:
			if( m_cursor == m_current )
				activate( finish_action_t::restart );
			else if( m_cursor < 0 || m_view.m_coop_guest )
				notice( m_view.m_coop_guest ? "Your host picks the next chamber" : "No chamber is picked" );
			else
				leave( m_cursor );
			break;
		case finish_column_t::board: {
			if( m_board_cursor < m_first || static_cast< std::size_t >( m_board_cursor - m_first ) >= m_board_count )
				break;

			const finish_board_row_t& row = m_board_rows[ row_window_slot( m_board_cursor, m_capacity ) ];
			if( row.m_run && runner < 0 )
				activate( finish_action_t::watch );
			else if( !row.m_has_demo || !m_sources.m_actions.m_watch_board )
				notice( "This run has no demo to watch" );
			else {
				const bool own = runner >= 0 && runner < 2 && row.m_coop && row.m_has_runner_demo[ runner ];
				m_watch_map    = m_cursor;
				m_watch_demo   = own ? row.m_runner_demo[ runner ] : row.m_demo;
				leave( board_watch_after_leave );
			}
			break;
		}
		default:
			activate( finish_action_t::restart );
			break;
		}
	}

	void CmFinishScreen::key( std::int32_t key ) {
		switch( key ) {
		case ui_key::space:
			m_dropdown.open( m_column == static_cast< std::int32_t >( finish_column_t::board ) &&
			                         board_tab( ) == finish_board_tab_t::splits
			                     ? compare_owner
			                     : chapter_owner );
			break;
		case ui_key::i:
			m_details = !m_details;
			publish( );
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
		m_after_leave = next;
		if( m_sources.m_events && !m_leaving ) {
			m_leaving = true;
			m_at_menu = false;
			m_left    = false;
			m_sources.m_events->add_listener< frame_event_t >( &on_leaving, this );
		}
	}

	std::uint32_t CmFinishScreen::revision( ) const {
		const auto& browser = m_sources.m_browser;
		return ( browser.m_board_revision ? browser.m_board_revision( browser.m_context ) : 0 ) +
		       ( m_sources.m_store ? m_sources.m_store->revision( ) : 0 );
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
		if( !row || row->m_entry < 0 || runner < 0 || runner > 1 || !row->m_has_runner_video[ runner ] ||
		    m_cursor < 0 || !browser.m_watch_video ||
		    !browser.m_watch_video( browser.m_context, cm_maps[ m_cursor ].m_file, row->m_entry, runner ) ) {
			notice( "The video couldn't be opened" );
			return;
		}

		notice( "The video opens in your browser" );
	}

	void CmFinishScreen::practice_board( std::int32_t place, std::int32_t runner ) {
		const finish_board_row_t* row = bound_place( place );
		if( !m_can_practice || !row || !row->m_coop || runner < 0 || runner > 1 || !row->m_has_runner_demo[ runner ] ||
		    m_cursor < 0 ) {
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
	void CmFinishScreen::on_frame( void* context, const frame_event_t& event ) {
		auto*                   screen  = static_cast< CmFinishScreen* >( context );
		const finish_actions_t& actions = screen->m_sources.m_actions;
		if( !map_started( event ) ) {
			screen->m_holding = false;
			screen->close( );
			return;
		}
		screen->refresh_boards( );
		// the pictures that arrived show with the next rows the list binds,
		// or once it settles.
		screen->m_avatars.tick( event.m_frame_time );
		if( screen->m_avatars.take_arrivals( ) ) {
			screen->show_avatars( );
			screen->publish_rows( );
		}
		if( !screen->m_holding || !actions.m_paused )
			return;

		const bool paused = actions.m_paused( actions.m_context );
		if( paused )
			screen->m_pause_seen = true;
		else if( screen->m_pause_seen ) {
			screen->m_holding = false;
			screen->close( );
		}
	}

	// after a chamber, Main menu or Watch: a frame after the game reached its
	// menu, where the main menu opens on that first frame, the chamber starts
	// or the demo plays; started before it, they would end up under it.
	// a new map instead ends the wait.
	void CmFinishScreen::on_leaving( void* context, const frame_event_t& event ) {
		auto*      screen  = static_cast< CmFinishScreen* >( context );
		const bool in_map  = map_started( event );
		const bool at_menu = !event.m_state->m_loading && event.m_state->m_map[ 0 ] == '\0';
		const bool ready   = at_menu && screen->m_at_menu;
		const bool new_map = in_map && screen->m_left;
		screen->m_at_menu  = at_menu;
		screen->m_left     = screen->m_left || !in_map;
		if( !ready && !new_map )
			return;

		screen->m_leaving = false;
		screen->m_sources.m_events->remove_listener< frame_event_t >( &on_leaving, context );
		const finish_actions_t& actions = screen->m_sources.m_actions;
		if( !ready )
			return;
		const std::int32_t next = screen->m_after_leave;
		if( next >= 0 && static_cast< std::size_t >( next ) < cm_map_count ) {
			if( !actions.m_next || !actions.m_next( actions.m_context, cm_maps[ next ].m_file ) )
				screen->notice( "The next chamber couldn't start" );
		} else if( next == watch_after_leave ) {
			char title[ 128 ];
			std::snprintf( title, sizeof( title ), "%s \xC2\xB7 this run \xC2\xB7 %s", screen->m_view.m_name,
			               screen->m_view.m_time );
			if( actions.m_watch && actions.m_watch( actions.m_context, title ) )
				screen->m_watch_list = screen->m_chamber_list;
			else
				screen->notice( "The demo couldn't play" );
		} else if( next == board_practice_after_leave ) {
			// the chamber list this screen goes back to stays its own.
			const cm_actions_t&  browser = screen->m_sources.m_browser;
			const chamber_list_t list    = screen->m_chamber_list;
			const bool           started = browser.m_practice_partner &&
			                     browser.m_practice_partner( browser.m_context, cm_maps[ screen->m_watch_map ].m_file,
			                                                 screen->m_watch_demo );
			screen->m_chamber_list = list;
			if( !started )
				screen->notice( "The chamber couldn't start with this partner" );
		} else if( next == board_watch_after_leave ) {
			const char* map    = cm_maps[ screen->m_watch_map ].m_file;
			const bool  played = actions.m_watch_board( actions.m_context, map, screen->m_watch_demo );
			if( played )
				screen->m_watch_list = screen->m_chamber_list;
			else
				screen->notice( "The demo couldn't play" );
		}
	}
}
