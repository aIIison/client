#include "cm_bind.h"
#include "cm_finish_screen.h"
#include "hud/split_pills.h"
#include "screen_input.h"

#include <cstddef>

// the run-finished screen's data model: the values, lists and events its RML
// uses.
namespace p2sr::cm {
	namespace {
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

	bool CmFinishScreen::bind_model( ) {
		model_binder_t bind{ *m_sources.m_ui, m_model, this };
		bind_columns( bind );
		bind_finish( bind );
		bind_events( bind );

		return bind.m_bound;
	}

	// the screen's own state: its columns, the level select and the board.
	void CmFinishScreen::bind_columns( model_binder_t& bind ) {
		bind.value( "can_next", m_can_next );
		bind.value( "can_watch", m_can_watch );
		bind.value( "has_eyebrow", m_has_eyebrow );
		bind.value( "has_fix", m_has_fix );
		bind.value( "column", m_column );
		bind.value( "split_cursor", m_split_cursor );
		bind.value( "cursor", m_cursor );
		bind.value( "current", m_current );
		bind.value( "board_tab", m_board_tab );
		bind.value( "board_cursor", m_board_cursor );
		bind.value( "has_board", m_has_board );
		bind.value( "has_spark", m_has_spark );

		bind.list( "levels", chamber_row_fields, m_levels.data( ), m_level_count );
		bind.list( "chapters", choice_fields, &m_choice, m_choice_count );
		bind.list( "compare_rows", choice_fields, &m_compare_row, m_compare_count );
		bind.list( "board_rows", board_fields, m_board_rows.data( ), m_board_count );
		bind.list( "bars", spark_fields, m_spark.data( ), m_spark_count );

		bind.value( "picking", m_picking );
		bind.value( "can_practice", m_can_practice );
		bind.value( "board_coop", m_board_coop );
		bind.value( "details", m_details );
		bind.value( "picked", m_picked );
		bind.value( "friends_only", m_friends_only );
		bind.value( "has_pb", m_has_pb );
		bind.value( "can_wr", m_can_wr );
		bind.value( "steam", m_steam );
		bind.value( "nearest", m_nearest );
		bind.value( "compare_turned", m_compare_turned );

		bind.value( "board_first", m_first );
		bind.value( "board_total", m_total );
		bind.value( "board_serial", m_serial );
		bind.value( "board_capacity", m_capacity );
		bind.value( "board_note", m_board_note );
		bind.value( "spark_note", m_spark_note );
	}

	// the finished attempt.
	void CmFinishScreen::bind_finish( model_binder_t& bind ) {
		bind.value( "eyebrow", m_view.m_eyebrow );
		bind.value( "name", m_view.m_name );
		bind.value( "time", m_view.m_time );
		bind.value( "delta", m_view.m_delta );
		bind.value( "pb_label", m_view.m_pb_label );
		bind.value( "pb", m_view.m_pb );
		bind.value( "golds", m_view.m_golds );
		bind.value( "sum_of_best", m_view.m_sum_of_best );
		bind.value( "rank", m_view.m_rank );
		bind.value( "world_record", m_view.m_world_record );
		bind.value( "gap_label", m_view.m_gap_label );
		bind.value( "gap", m_view.m_gap );
		bind.value( "status", m_view.m_status );
		bind.value( "fix", m_view.m_fix );
		bind.value( "boards", m_view.m_boards );
		bind.value( "next_label", m_view.m_next_label );
		bind.value( "partner_wait", m_view.m_partner_wait );

		bind.value( "has_delta", m_view.m_has_delta );
		bind.value( "behind", m_view.m_behind );
		bind.value( "has_gap", m_view.m_has_gap );
		bind.value( "gap_behind", m_view.m_gap_behind );
		bind.value( "board_known", m_view.m_board_known );
		bind.value( "new_pb", m_view.m_new_pb );
		bind.value( "saved", m_view.m_saved );
		bind.value( "golds_shown", m_view.m_golds_shown );
		bind.value( "boards_problem", m_view.m_boards_problem );
		bind.value( "coop_guest", m_view.m_coop_guest );
		bind.value( "partner_waited", m_view.m_partner_waited );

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
		bind.list( "splits", split_fields, m_view.m_splits, m_view.m_split_count );

		const ui_field_t wait_fields[]{
		    { "name", ui_value_t::text, offsetof( finish_wait_t, m_name ), sizeof( finish_wait_t::m_name ) },
		    { "time", ui_value_t::text, offsetof( finish_wait_t, m_time ), sizeof( finish_wait_t::m_time ) },
		    { "waited", ui_value_t::text, offsetof( finish_wait_t, m_waited ), sizeof( finish_wait_t::m_waited ) },
		};

		bind.list( "waits", wait_fields, m_view.m_waits, m_view.m_wait_count );
	}

	void CmFinishScreen::bind_events( model_binder_t& bind ) {
		bind.event< &CmFinishScreen::set_column >( "column" );

		Dropdown::source_t dropdown{ };
		dropdown.m_context = this;
		dropdown.m_fill    = &fill_dropdown;
		dropdown.m_pick    = &pick_dropdown;
		bind.also( m_dropdown.bind( *m_sources.m_ui, m_model, dropdown ) );

		bind.event( "details", []( void* context, const char* const*, std::size_t ) {
			auto* screen      = static_cast< CmFinishScreen* >( context );
			screen->m_details = !screen->m_details;
			screen->publish( );
		} );
		bind.event< &CmFinishScreen::toggle_friends >( "friends" );
		bind.event( "jump", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t wr{ };
			if( argument_number( arguments, count, wr ) )
				static_cast< CmFinishScreen* >( context )->jump_board( wr != 0 );
		} );
		bind.event( "scroll_board", []( void* context, const char* const* arguments, std::size_t count ) {
			auto*        screen = static_cast< CmFinishScreen* >( context );
			std::int32_t first{ };
			if( argument_number( arguments, count, first ) && screen->m_open && first != screen->m_first ) {
				screen->show_window( first );
				screen->publish_rows( );
			}
		} );
		bind.event( "play_selected", []( void* context, const char* const*, std::size_t ) {
			auto* screen     = static_cast< CmFinishScreen* >( context );
			screen->m_column = static_cast< std::int32_t >( finish_column_t::levels );
			screen->act_on_column( );
		} );
		bind.event< &CmFinishScreen::pick_level >( "pick" );
		bind.event( "load", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t index{ };
			auto*        screen = static_cast< CmFinishScreen* >( context );

			if( argument_number( arguments, count, index ) ) {
				screen->pick_level( index );
				screen->act_on_column( );
			}
		} );
		bind.event< &CmFinishScreen::set_board_tab >( "tab" );
		bind.event< &CmFinishScreen::pick_split >( "pick_split" );
		bind.event< &CmFinishScreen::pick_board >( "pick_board" );

		// watch_board(place) plays the place's demo; a coop row's players
		// pass their own runner, watch_board(place, runner).
		bind.event( "watch_board", []( void* context, const char* const* arguments, std::size_t count ) {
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
		bind.event( "video_board", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t place{ };
			std::int32_t runner{ };
			if( argument_number( arguments, count, place ) && argument_number( arguments, count, runner, 1 ) )
				static_cast< CmFinishScreen* >( context )->video_board( place, runner );
		} );
		bind.event( "practice_board", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t place{ };
			std::int32_t runner{ };
			if( argument_number( arguments, count, place ) && argument_number( arguments, count, runner, 1 ) )
				static_cast< CmFinishScreen* >( context )->practice_board( place, runner );
		} );
		bind.event( "select", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t action{ };
			if( argument_number( arguments, count, action ) && action >= 0 &&
			    action < static_cast< std::int32_t >( finish_action_t::count ) )
				static_cast< CmFinishScreen* >( context )->activate( static_cast< finish_action_t >( action ) );
		} );
		bind.event< &CmFinishScreen::key >( "key" );
	}
}
