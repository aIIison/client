#include "chamber_panel.h"

#include "board_submit/board_submit.h"
#include "boards/boards.h"
#include "client.h"
#include "client_callbacks.h"
#include "cm_maps.h"
#include "elements/row_window.h"
#include "find_or_add.h"
#include "match_lobby.h"
#include "run/ghost.h"
#include "run/restart.h"
#include "run/timer.h"
#include "text.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

// the chamber panel: a chamber's numbers, its board's rows, and what their
// buttons do. chamber_panel_focus.cpp has its keys.
namespace p2sr::cm {
	namespace {
		// each toggle's row and its name for "isn't available yet".
		struct toggle_info_t {
			feature_t   m_feature;
			const char* m_name;
		};

		toggle_info_t info_of( std::size_t toggle ) {
			if( toggle == static_cast< std::size_t >( toggle_t::pb_ghost ) )
				return { ghost::Ghost::which( ), "Ghost" };

			return { restart::Restart::which( ), "Restart when behind your PB" };
		}
	}

	std::uint32_t boards_revision( const Client& client ) {
		return client.get< boards::Boards >( ).revision( ) + client.get< board_submit::BoardSubmit >( ).revision( );
	}

	bool compare_with_run( Client& client, const char* map, std::int32_t row ) {
		// the boards need the run's splits first.
		if( !client.get< boards::Boards >( ).compare( map, row ) )
			return false;

		client.get< timer::Timer >( ).set_comparison( timer::comparison_t::board_run );
		return true;
	}

	bool ChamberPanel::bind( Client& client, ui_model_t model ) {
		unbind( );
		m_client    = &client;
		m_model     = model;
		m_has_board = client.get< boards::Boards >( ).works( );

		// open on the tab the player left it on.
		m_tab_setting = find_or_add( client.config( ),
		                             { board_tab_setting, "client", "Menu", "Chamber panel on the board",
		                               "The chamber panel opens on its Board tab while on, else on Your runs.",
		                               setting_type_t::toggle, 1.0, 0.0, 1.0, nullptr, nullptr, 0, setting_store_t::state } );

		if( m_has_board && m_tab_setting != invalid_setting && client.config( ).toggle( m_tab_setting ) )
			m_tab = static_cast< std::int32_t >( panel_tab_t::board );

		m_avatars.set_source( component_callback< &MatchLobby::avatar >, &client );

		return bind_model( );
	}

	void ChamberPanel::unbind( ) {
		// the screen it was bound into.
		m_client = nullptr;
		m_model  = invalid_model;

		// the chamber it showed, and where the player was in it.
		m_index       = -1;
		m_tab         = static_cast< std::int32_t >( panel_tab_t::runs );
		m_tab_setting = invalid_setting;
		m_focus       = static_cast< std::int32_t >( panel_focus_t::none );
		m_detail      = { };
		m_panel       = { };
		m_window      = { };
		m_fresh       = true;

		m_avatars.release( );
		m_avatars.set_source( nullptr, nullptr );
		m_stats.unbind( );
	}

	void ChamberPanel::select( std::int32_t index ) {
		const std::int32_t chamber = index >= 0 && static_cast< std::size_t >( index ) < cm_map_count ? index : -1;

		// another chamber's board has other rows: a row's focus goes back to
		// the list, and the board opens anew.
		if( chamber != m_index ) {
			if( m_focus >= first_row )
				m_focus = static_cast< std::int32_t >( panel_focus_t::none );

			m_fresh = true;
		}

		m_index = chamber;
		build( );
	}

	void ChamberPanel::build( ) {
		m_built_board_revision = boards_revision( *m_client );
		cm::build_detail( *m_client, m_practice, m_index, m_detail );

		// what are the boards still asked for: the numbers, or only the PB history?
		const boards::Boards& boards = m_client->get< boards::Boards >( );
		m_waiting                    = 0;

		if( m_index >= 0 ) {
			const char* map = cm_maps[ m_index ].m_file;

			if( boards.pending( map ) )
				m_waiting = 2;
			else if( boards.pending( map, true ) )
				m_waiting = 1;
		}

		build_board( );
		build_stats( );
	}

	// the board, which is asked for only while its tab shows. a rebuild keeps the
	// places in view.
	void ChamberPanel::build_board( ) {
		if( !board_shown( ) || m_index < 0 ) {
			m_panel      = { };
			m_board_coop = false;
			m_fresh      = true;
			show_window_values( );
			m_avatars.release( );

			if( m_focus >= first_row )
				m_focus = static_cast< std::int32_t >( panel_focus_t::none );

			return;
		}

		// a board opened anew starts around the player's place, else at the
		// top, once the boards know it.
		fill_board( m_fresh ? 0 : m_panel.m_first );

		if( m_fresh && m_panel.m_total > 0 ) {
			m_fresh = false;
			jump_to( m_panel.m_own >= 0 ? m_panel.m_own : 0, false );
		}

		// two players a row, or one?
		m_board_coop = m_panel.m_count > 0 && m_panel.m_rows[ 0 ].m_coop;

		keep_focus( );
	}

	// the board's places from first on, and their pictures.
	void ChamberPanel::fill_board( std::int32_t first ) {
		const timer::comparison_t comparison = m_client->get< timer::Timer >( ).comparison( );
		m_panel.m_first                      = first;
		m_client->get< boards::Boards >( ).panel( cm_maps[ m_index ].m_file, m_panel, comparison );
		show_window_values( );

		// the pictures of the bound rows, which reach past the view on both
		// sides, are asked for over the next frames; the rest are kept.
		request_row_avatars( m_avatars, m_panel.m_rows.data( ), m_panel.m_count );
		show_avatars( );
	}

	// the row window bound from first on, as the list scrolled.
	void ChamberPanel::show_window( std::int32_t first ) {
		if( !board_shown( ) || m_index < 0 )
			return;

		fill_board( first );
		publish_rows( );
	}

	// the list scrolls to the place (centred, or just into view when
	// nearest), and binds the window around it first when it is outside.
	void ChamberPanel::jump_to( std::int32_t place, bool nearest ) {
		if( place < 0 || place >= m_panel.m_total )
			return;

		m_window.m_jump    = place;
		m_window.m_nearest = nearest;
		++m_window.m_serial;

		if( nearest && bound_row( place ) )
			return;

		const std::int32_t first = row_window_around( m_panel.m_total,
		                                              static_cast< std::int32_t >( boards::max_window_rows ), place );
		if( first != m_panel.m_first )
			fill_board( first );
	}

	void ChamberPanel::jump_board( bool wr ) {
		if( !board_shown( ) || ( wr ? m_panel.m_total == 0 : m_panel.m_own < 0 ) )
			return;

		jump_to( wr ? 0 : m_panel.m_own, false );
		publish( );
	}

	// the row window's values, from the panel the boards filled.
	void ChamberPanel::show_window_values( ) noexcept {
		m_window.m_first    = m_panel.m_first;
		m_window.m_total    = m_panel.m_total;
		m_window.m_capacity = static_cast< std::int32_t >( boards::max_window_rows );
		m_window.m_has_pb   = m_panel.m_own >= 0;
	}

	const boards::board_row_t* ChamberPanel::bound_row( std::int32_t place ) const noexcept {
		const std::int32_t at = place - m_panel.m_first;
		if( at < 0 || static_cast< std::size_t >( at ) >= m_panel.m_count )
			return nullptr;

		return &m_panel.m_rows[ row_window_slot( place, static_cast< std::int32_t >( boards::max_window_rows ) ) ];
	}

	// the stats are read only while the runs show.
	void ChamberPanel::build_stats( ) {
		if( !board_shown( ) )
			m_stats.show( m_index >= 0 ? cm_maps[ m_index ].m_file : nullptr, timer::cm_category );
	}

	bool ChamberPanel::update( ) {
		if( boards_revision( *m_client ) == m_built_board_revision )
			return false;

		build( );
		return true;
	}

	// the pictures that arrived show with the next rows the list binds, or
	// once it settles: one update of the rows, never one a frame.
	void ChamberPanel::tick( float seconds ) {
		m_avatars.tick( seconds );

		if( !m_avatars.take_arrivals( ) )
			return;

		show_avatars( );
		publish_rows( );
	}

	void ChamberPanel::show_avatars( ) {
		show_row_avatars( m_avatars, m_panel.m_rows.data( ), m_panel.m_count );
	}

	void ChamberPanel::read_settings( ) {
		read_toggles( );
		read_comparison( );
	}

	void ChamberPanel::read_toggles( ) {
		for( std::size_t index = 0; index < m_toggles.size( ); ++index ) {
			const feature_t feature      = info_of( index ).m_feature;
			m_toggles[ index ]           = m_client->feature( feature ) != 0;
			m_toggles_available[ index ] = m_client->feature_available( feature );
		}
	}

	void ChamberPanel::read_comparison( ) {
		const Config&      config  = m_client->config( );
		const setting_id_t setting = config.find( timer::compare_setting );
		m_has_comparison           = setting != invalid_setting;

		timer::comparison_t comparison{ };
		if( m_has_comparison && timer::comparison_named( config.text( setting ), comparison ) )
			m_comparison = static_cast< std::int32_t >( comparison );
	}

	bool ChamberPanel::choose_comparison( timer::comparison_t comparison ) {
		if( !m_has_comparison || comparison >= timer::comparison_t::count )
			return false;

		Config& config = m_client->config( );
		if( !config.set_text( config.find( timer::compare_setting ), timer::comparison_id( comparison ) ) )
			return false;

		read_comparison( );
		build_board( );
		publish( );

		return true;
	}

	void ChamberPanel::step_comparison( std::int32_t direction ) {
		choose_comparison( next_raced( comparison( ), direction ) );
	}

	void ChamberPanel::publish( ) {
		m_client->ui( ).dirty_all( m_model );
	}

	// a scroll or an arrived picture changes the board's rows and window
	// only: the rest of the screen's model isn't read again.
	void ChamberPanel::publish_rows( ) {
		m_client->ui( ).dirty( m_model, "board_rows" );
		m_client->ui( ).dirty( m_model, "panel_window" );
	}

	void ChamberPanel::notice( const char* text ) {
		m_client->ui( ).toast( text, toast_t::info );
	}

	void ChamberPanel::close( ) {
		// the rows let go of the pictures before they are freed: the screen
		// is still drawn while it fades out.
		if( m_avatars.ready( ) > 0 ) {
			for( std::size_t row = 0; row < m_panel.m_count; ++row ) {
				m_panel.m_rows[ row ].m_avatars[ 0 ][ 0 ] = '\0';
				m_panel.m_rows[ row ].m_avatars[ 1 ][ 0 ] = '\0';
			}

			publish( );
		}

		m_avatars.release( );
	}

	// the tabs are one choice; leaving the board goes back to the runs.
	void ChamberPanel::show_tab( panel_tab_t tab ) {
		const auto value = static_cast< std::int32_t >( tab );
		if( value == m_tab || ( tab == panel_tab_t::board && !m_has_board ) )
			return;

		m_tab = value;

		// the panel opens on it the next time.
		if( m_tab_setting != invalid_setting )
			m_client->config( ).set_toggle( m_tab_setting, tab == panel_tab_t::board );

		build_board( );
		build_stats( );
		publish( );
	}

	void ChamberPanel::show_board( bool board ) {
		show_tab( board ? panel_tab_t::board : panel_tab_t::runs );
	}

	bool ChamberPanel::watch_run( std::int32_t row, std::int32_t runner ) {
		if( m_index < 0 )
			return false;

		const bool started = m_client->get< boards::Boards >( ).watch( cm_maps[ m_index ].m_file, row, runner );
		if( !started )
			notice( m_panel.m_downloading ? "Another demo is still downloading" : "This run has no demo to watch" );

		build_board( );
		publish( );

		return started;
	}

	// the run becomes what the timer compares against; the panel's line
	// says whose it is and how far its splits got.
	bool ChamberPanel::compare_run( std::int32_t row ) {
		if( m_index < 0 )
			return false;

		const bool chosen = compare_with_run( *m_client, cm_maps[ m_index ].m_file, row );
		if( !chosen )
			notice( "That run can't be compared against" );

		read_comparison( );
		build_board( );
		publish( );

		return chosen;
	}

	void ChamberPanel::toggle( toggle_t which ) {
		const auto index = static_cast< std::size_t >( which );
		if( index >= m_toggles.size( ) )
			return;

		// flip it from what it is now.
		read_toggles( );

		if( !m_client->set_feature( info_of( index ).m_feature, m_toggles[ index ] ? 0 : 1 ) ) {
			char text[ 64 ];
			std::snprintf( text, sizeof( text ), "%s isn't available yet", info_of( index ).m_name );
			notice( text );
		}

		// show what it became.
		read_toggles( );
		publish( );
	}
}
