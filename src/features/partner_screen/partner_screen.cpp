#include "partner_screen.h"

#include "display_format.h"
#include "screen_input.h"
#include "text.h"

#include <algorithm>
#include <cstdio>
#include <string>

// the screen's values and events, the level picked in it, and what its buttons do.
namespace p2sr::partner_screen {
	namespace {
		using partner_session::start_point_t;
		using partner_session::start_points;
		using partner_sets::phase_t;

		const ui_field_t row_fields[]{
		    { "index", ui_value_t::integer, offsetof( level_row_t, m_index ), 0 },
		    { "number", ui_value_t::text, offsetof( level_row_t, m_number ), sizeof( level_row_t::m_number ) },
		    { "name", ui_value_t::text, offsetof( level_row_t, m_name ), sizeof( level_row_t::m_name ) },
		    { "demos", ui_value_t::text, offsetof( level_row_t, m_demos ), sizeof( level_row_t::m_demos ) },
		    { "ready", ui_value_t::toggle, offsetof( level_row_t, m_ready ), 0 },
		    { "missing", ui_value_t::toggle, offsetof( level_row_t, m_missing ), 0 },
		};

		// a try to download them failed. demos that are there but can't be read keep their level.
		bool failed( const partner_sets::level_t& level ) noexcept {
			return level.m_problem && !level.m_downloaded;
		}

		const char* demos_text( const partner_sets::level_t& level ) noexcept {
			if( level.m_downloaded )
				return level.m_problem ? "Can't be read" : "Ready";

			return level.m_problem ? "Couldn't be downloaded" : "Not downloaded";
		}

		bool all_given( const actions_t& actions ) noexcept {
			const bool demos = actions.m_state && actions.m_level && actions.m_download && actions.m_cancel;

			return demos && actions.m_blocked && actions.m_start;
		}
	}

	PartnerScreen::~PartnerScreen( ) {
		remove( );
	}

	// -- set up --

	bool PartnerScreen::install( const sources_t& sources ) {
		if( !sources.m_ui || !all_given( sources.m_actions ) )
			return false;

		remove( );
		m_sources = sources;

		// the document and the values it shows.
		Ui& ui  = *m_sources.m_ui;
		m_model = ui.create_model( model_name );
		if( m_model == invalid_model )
			return false;

		m_installed = bind_model( ) && ui.add_screen( screen_id, document );
		return m_installed;
	}

	bool PartnerScreen::bind_model( ) {
		Ui&            ui = *m_sources.m_ui;
		model_binder_t bind{ ui, m_model, this };
		bind.also( m_badge.bind( ui, m_model ) );
		bind.also( m_backdrop.bind( ui, m_model ) );

		// where the run starts.
		bind.value( "subtitle", m_subtitle );
		bind.value( "course", m_course );
		bind.value( "selected", m_selected );
		bind.value( "where", m_where );
		bind.value( "name", m_name );
		bind.value( "goes_on", m_goes_on );
		bind.list( "rows", row_fields, m_rows.data( ), m_row_count );

		// who plays it.
		bind.value( "orange", m_orange );
		bind.value( "runners", m_runners );
		bind.value( "time", m_time );

		// its demos, and Start.
		bind.value( "download_state", m_download );
		bind.value( "download_text", m_download_text );
		bind.value( "bar", m_progress.m_percent );
		bind.value( "again", m_again );
		bind.value( "trouble", m_trouble );
		bind.value( "why", m_why );
		bind.value( "can_start", m_can_start );

		// what its buttons and keys do.
		bind.event< &PartnerScreen::select_course >( "pick_course" );
		bind.event< &PartnerScreen::select_level >( "pick" );
		bind.event< &PartnerScreen::pick_robot >( "robot" );
		bind.event< &PartnerScreen::download >( "download" );
		bind.event< &PartnerScreen::cancel >( "cancel" );
		bind.event< &PartnerScreen::start >( "start" );
		bind.event< &PartnerScreen::close >( "back" );
		bind.event< &PartnerScreen::key >( "key" );

		return bind.m_bound;
	}

	void PartnerScreen::remove( ) {
		if( m_sources.m_events )
			m_sources.m_events->remove_listeners( this );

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

	bool PartnerScreen::open( ) {
		if( !m_installed || !m_enabled.load( std::memory_order_relaxed ) )
			return false;

		build( );

		if( m_open )
			return true;

		// a level that starts closes it, so it watches frames only while open.
		m_open = show_screen( *m_sources.m_ui, m_sources.m_events, screen_id,
		                      member_callback< &PartnerScreen::on_frame >, this );

		return m_open;
	}

	void PartnerScreen::close( ) {
		Ui* const shown_in = m_installed && m_open ? m_sources.m_ui : nullptr;
		hide_screen( shown_in, m_sources.m_events, screen_id, member_callback< &PartnerScreen::on_frame >, this );
		m_open = false;
	}

	// the run is always in practice, so the badge says so whatever the mode is now.
	void PartnerScreen::set_badge( const run_mode::badge_t& badge ) {
		run_mode::badge_t shown = badge;
		shown.m_level           = run_mode::badge_level_t::practice;
		shown.m_text            = "Practice";
		shown.m_reasons |= run_mode::reason_bit( run_mode::reason_t::practice );

		if( m_badge.set( shown ) )
			publish( );
	}

	void PartnerScreen::on_frame( const frame_event_t& event ) {
		if( !m_enabled.load( std::memory_order_relaxed ) || map_started( event ) ) {
			close( );
			return;
		}

		const bool picture = m_backdrop.tick( event.m_frame_time );

		// the demos come in on their own thread.
		const partner_sets::state_t state = m_sources.m_actions.m_state( m_sources.m_actions.m_context );
		if( !( progress_of( state ) == m_progress ) )
			build( );
		else if( picture )
			publish( );
	}

	// -- what it shows --

	bool PartnerScreen::progress_t::operator==( const progress_t& other ) const noexcept {
		const bool same_runs = m_runs == other.m_runs && m_finished == other.m_finished;

		return same_runs && m_phase == other.m_phase && m_downloaded == other.m_downloaded &&
		       m_percent == other.m_percent;
	}

	// each run counts the same: a folder's size isn't known before its files are.
	PartnerScreen::progress_t PartnerScreen::progress_of( const partner_sets::state_t& state ) noexcept {
		progress_t progress{ state.m_phase, state.m_downloaded, state.m_runs, state.m_finished, 0 };
		if( state.m_phase != phase_t::downloading || state.m_runs == 0 )
			return progress;

		const double current = state.m_total == 0 ? 0.0
		                                          : static_cast< double >( state.m_received ) /
		                                                static_cast< double >( state.m_total );
		const double done    = static_cast< double >( state.m_finished ) + ( std::min )( current, 1.0 );
		const double share   = 100.0 * done / static_cast< double >( state.m_runs );

		progress.m_percent = static_cast< std::int32_t >( ( std::min )( share, 100.0 ) );
		return progress;
	}

	const start_point_t* PartnerScreen::selected_level( ) const noexcept {
		const std::vector< start_point_t >& points = start_points( );
		const std::size_t                   index  = static_cast< std::size_t >( m_selected );

		return index < points.size( ) ? &points[ index ] : nullptr;
	}

	void PartnerScreen::build( ) {
		build_download( );
		build_rows( );
		build_level( );
		publish( );
	}

	// the levels of the course in the run's order.
	void PartnerScreen::build_rows( ) {
		const actions_t&                    actions = m_sources.m_actions;
		const std::vector< start_point_t >& points  = start_points( );

		m_row_count = 0;
		for( std::size_t index = 0; index < points.size( ) && m_row_count < m_rows.size( ); ++index ) {
			if( points[ index ].m_course != m_course )
				continue;

			const partner_sets::level_t level = actions.m_level( actions.m_context, points[ index ].m_map, 0 );
			level_row_t&                row   = m_rows[ m_row_count++ ];

			row.m_index = static_cast< std::int32_t >( index );
			display::format_chamber_number( m_row_count, row.m_number, sizeof( row.m_number ) );
			copy_text( row.m_name, points[ index ].m_name );
			copy_text( row.m_demos, demos_text( level ) );
			row.m_ready   = level.m_downloaded && !level.m_problem;
			row.m_missing = failed( level );
		}
	}

	// the picked level's card.
	void PartnerScreen::build_level( ) {
		const actions_t&           actions = m_sources.m_actions;
		const start_point_t* const point   = selected_level( );
		if( !point )
			return;

		// where it is, and how far the run goes from there.
		const bool whole = point->m_course == 0;
		copy_text( m_name, point->m_name );

		if( whole ) {
			copy_text( m_subtitle, "The whole run" );
			copy_text( m_where, "The whole run" );
			copy_text( m_goes_on, "Goes through the hub and all five courses, to the end of the run." );
		}
		else {
			std::snprintf( m_subtitle, sizeof( m_subtitle ), "Course %u%s%s", point->m_course, display::middle_dot,
			               point->m_course_name );
			copy_text( m_where, m_subtitle );
			std::snprintf( m_goes_on, sizeof( m_goes_on ), "Goes on to the end of %s.", point->m_course_name );
		}

		// the runners of its run: the partner is one of them.
		const partner_sets::level_t level = actions.m_level( actions.m_context, point->m_map, 0 );
		std::string                 names;

		if( level.m_run ) {
			for( const auto& runner : level.m_run->m_runners )
				names += ( names.empty( ) ? "" : " & " ) + runner.m_name;
		}

		copy_text( m_runners, names.empty( ) ? display::missing_text : names.c_str( ) );
		display::format_time( level.m_segment ? level.m_segment->m_ticks : no_time, m_time, sizeof( m_time ) );

		m_orange = actions.m_robot && actions.m_robot( actions.m_context ) == robot_t::orange;
		m_backdrop.select( point->m_map );

		// whether it can start there.
		const char* const why = failed( level ) ? level.m_problem : actions.m_blocked( actions.m_context, *point );
		m_can_start           = !why;
		copy_text( m_why, why ? why : "" );
	}

	std::size_t PartnerScreen::missing_levels( const char*& trouble ) const {
		const actions_t& actions = m_sources.m_actions;
		std::size_t      count{ };

		for( const start_point_t& point : start_points( ) ) {
			const partner_sets::level_t level = actions.m_level( actions.m_context, point.m_map, 0 );
			if( !failed( level ) )
				continue;

			if( count++ == 0 )
				trouble = level.m_problem;
		}

		return count;
	}

	// one line on the run's demos, and the bar.
	void PartnerScreen::build_download( ) {
		const actions_t&            actions = m_sources.m_actions;
		const partner_sets::state_t state   = actions.m_state( actions.m_context );
		const char*                 trouble = "";
		const std::size_t           missing = missing_levels( trouble );

		m_progress = progress_of( state );
		m_again    = missing > 0;
		copy_text( m_trouble, trouble );

		if( state.m_phase == phase_t::checking ) {
			m_download = static_cast< std::int32_t >( download_t::checking );
			copy_text( m_download_text, "Looking for the demos on this PC" );
			return;
		}

		if( state.m_phase == phase_t::downloading ) {
			m_download = static_cast< std::int32_t >( download_t::downloading );
			std::snprintf( m_download_text, sizeof( m_download_text ), "Run %zu of %zu%s%d%%",
			               ( std::min )( state.m_finished + 1, state.m_runs ), state.m_runs, display::middle_dot,
			               m_progress.m_percent );
			return;
		}

		if( state.m_runs == 0 ) {
			m_download = static_cast< std::int32_t >( download_t::ready );
			copy_text( m_download_text, "All demos are on this PC" );
			return;
		}

		// what is left, and how big it is.
		char size[ 24 ];
		display::format_size( static_cast< std::int64_t >( state.m_bytes ), size, sizeof( size ) );

		const std::string left = missing > 0
		                             ? display::count_text( missing, "level", "levels" ) + " couldn't be downloaded"
		                             : display::count_text( state.m_runs, "run", "runs" ) + " to download";

		m_download = static_cast< std::int32_t >( download_t::needed );
		copy_text( m_download_text, ( left + display::middle_dot + size ).c_str( ) );
	}

	void PartnerScreen::publish( ) {
		if( m_sources.m_ui && m_model != invalid_model )
			m_sources.m_ui->dirty_all( m_model );
	}

	// -- where the run starts --

	void PartnerScreen::select_course( std::int32_t course ) {
		if( course < 0 || static_cast< std::size_t >( course ) >= course_count || course == m_course )
			return;

		m_course = course;
		build_rows( );

		// its first level when none of them can be picked.
		std::size_t row = 0;
		while( row < m_row_count && m_rows[ row ].m_missing )
			++row;

		m_selected = m_rows[ row < m_row_count ? row : 0 ].m_index;
		build_level( );
		publish( );
	}

	void PartnerScreen::select_level( std::int32_t index ) {
		for( std::size_t row = 0; row < m_row_count; ++row ) {
			if( m_rows[ row ].m_index != index || m_rows[ row ].m_missing )
				continue;

			m_selected = index;
			build_level( );
			publish( );
			return;
		}
	}

	// the next level up or down that can be picked.
	void PartnerScreen::step_level( std::int32_t step ) {
		const std::int32_t count = static_cast< std::int32_t >( m_row_count );
		std::int32_t       row{ };
		while( row < count && m_rows[ row ].m_index != m_selected )
			++row;

		for( row += step; row >= 0 && row < count; row += step ) {
			if( m_rows[ row ].m_missing )
				continue;

			select_level( m_rows[ row ].m_index );
			return;
		}
	}

	// -- its buttons --

	void PartnerScreen::pick_robot( std::int32_t orange ) {
		set_robot( orange != 0 ? robot_t::orange : robot_t::blue );
	}

	void PartnerScreen::set_robot( robot_t robot ) {
		const actions_t& actions = m_sources.m_actions;
		if( !actions.m_set_robot || robot == robot_t::none )
			return;

		actions.m_set_robot( actions.m_context, robot );
		build_level( );
		publish( );
	}

	void PartnerScreen::download( ) {
		if( !m_installed )
			return;

		m_sources.m_actions.m_download( m_sources.m_actions.m_context );
		build( );
	}

	// it stops with the part it is at, and the screen follows then.
	void PartnerScreen::cancel( ) {
		if( m_installed )
			m_sources.m_actions.m_cancel( m_sources.m_actions.m_context );
	}

	bool PartnerScreen::start( ) {
		const actions_t&           actions = m_sources.m_actions;
		const start_point_t* const point   = selected_level( );
		if( !m_installed || !point )
			return false;

		const robot_t     robot = m_orange ? robot_t::orange : robot_t::blue;
		const char* const why   = m_can_start ? actions.m_start( actions.m_context, robot, *point ) : m_why;

		if( why )
			m_sources.m_ui->toast( why, toast_t::info );

		return !why;
	}

	void PartnerScreen::key( std::int32_t key ) {
		switch( key ) {
		case ui_key::up:
			step_level( -1 );
			break;
		case ui_key::down:
			step_level( 1 );
			break;
		case ui_key::left:
			select_course( m_course - 1 );
			break;
		case ui_key::right:
			select_course( m_course + 1 );
			break;
		case ui_key::tab:
			set_robot( m_orange ? robot_t::blue : robot_t::orange );
			break;
		case ui_key::d:
			if( download_state( ) == download_t::downloading )
				cancel( );
			else if( download_state( ) == download_t::needed )
				download( );

			break;
		case ui_key::enter:
		case ui_key::numpad_enter:
			start( );
			break;
		case ui_key::escape:
			close( );
			break;
		default:
			break;
		}
	}
}
