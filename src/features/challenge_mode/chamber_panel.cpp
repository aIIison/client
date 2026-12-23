#include "chamber_panel.h"

#include "cm_maps.h"
#include "elements/row_window.h"
#include "find_or_add.h"
#include "text.h"
#include "run/timer.h"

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

		constexpr toggle_info_t toggles[]{
		    { feature_t::pb_ghost, "Ghost" },
		    { feature_t::auto_restart, "Auto-restart" },
		    { feature_t::auto_demos, "Record demo" },
		};
		static_assert( sizeof( toggles ) / sizeof( toggles[ 0 ] ) == static_cast< std::size_t >( toggle_t::count ),
		               "one row per toggle" );

		// the entries a choice setting offers now: its list ends early at a null id.
		std::size_t offered( const setting_info_t& info ) noexcept {
			std::size_t count{ };
			while( info.m_choices && count < info.m_choice_count && info.m_choices[ count ].m_id )
				++count;

			return count;
		}

		// the entry the setting holds; count when it holds none of them.
		std::size_t current_entry( const Config& config, setting_id_t setting, const setting_info_t& info ) noexcept {
			const char* value = config.text( setting );
			if( !value )
				return offered( info );

			const std::size_t count = offered( info );
			for( std::size_t index = 0; index < count; ++index ) {
				if( std::strcmp( info.m_choices[ index ].m_id, value ) == 0 )
					return index;
			}

			return count;
		}
	}

	bool ChamberPanel::bind( const sources_t& sources, ui_model_t model ) {
		if( !sources.m_ui || model == invalid_model )
			return false;

		unbind( );
		m_sources     = sources;
		m_model       = model;
		m_has_board   = m_sources.m_actions.m_board_panel != nullptr;
		m_can_compare = m_sources.m_actions.m_compare_run != nullptr;

		// open on the tab the player left it on.
		if( Config* config = m_sources.m_config ) {
			m_tab_setting = find_or_add(
			    *config, { board_tab_setting, "client", "Menu", "Chamber panel on the board",
			               "The chamber panel opens on its Board tab while on, else on Your runs.",
			               setting_type_t::toggle, 0.0, 0.0, 1.0, nullptr, nullptr, 0, setting_store_t::state } );

			if( m_has_board && m_tab_setting != invalid_setting && config->toggle( m_tab_setting ) )
				m_tab = static_cast< std::int32_t >( panel_tab_t::board );
		}

		m_avatars.set_source( m_sources.m_actions.m_avatar, m_sources.m_actions.m_context );

		return bind_model( );
	}

	void ChamberPanel::unbind( ) {
		m_dropdown.close( );

		// the screen it was bound into.
		m_sources = { };
		m_model   = invalid_model;

		// the chamber it showed, and where the player was in it.
		m_index         = -1;
		m_tab           = static_cast< std::int32_t >( panel_tab_t::runs );
		m_tab_setting   = invalid_setting;
		m_focus         = static_cast< std::int32_t >( panel_focus_t::none );
		m_detail        = { };
		m_panel         = { };
		m_window        = { };
		m_fresh         = true;
		m_practice_demo = 0;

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

			m_fresh         = true;
			m_practice_demo = 0;
		}

		m_index = chamber;
		build( );
	}

	void ChamberPanel::build( ) {
		m_built_board_revision = board_revision( );

		// the numbers.
		if( m_sources.m_store )
			cm::build_detail( *m_sources.m_store, m_sources.m_attempts, m_practice, m_index, board( ), m_detail );
		else
			m_detail = { };

		// what are the boards still asked for: the numbers, or only the PB history?
		const cm_actions_t& actions = m_sources.m_actions;
		m_waiting                   = 0;

		if( m_index >= 0 && actions.m_board_pending ) {
			const char* map = cm_maps[ m_index ].m_file;

			if( actions.m_board_pending( actions.m_context, map, false ) )
				m_waiting = 2;
			else if( actions.m_board_pending( actions.m_context, map, true ) )
				m_waiting = 1;
		}

		build_board( );
		build_stats( );
	}

	// the board, which is asked for only while its tab shows. a rebuild keeps the
	// places in view.
	void ChamberPanel::build_board( ) {
		const cm_actions_t& actions = m_sources.m_actions;
		if( !board_shown( ) || !actions.m_board_panel || m_index < 0 ) {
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
		if( m_fresh )
			read_friends( );

		fill_board( m_fresh ? 0 : m_panel.m_first );

		if( m_fresh && m_panel.m_total > 0 ) {
			m_fresh = false;
			jump_to( m_panel.m_own >= 0 ? m_panel.m_own : 0, false );
		}

		// what its rows offer.
		const bool partners = actions.m_practice_partner && actions.m_partner_ready && actions.m_partner_offered;
		m_can_practice      = partners && actions.m_partner_offered( actions.m_context );
		m_board_coop        = m_panel.m_count > 0 && m_panel.m_rows[ 0 ].m_coop;

		keep_focus( );
	}

	// the board's places from first on, their friends' badges and pictures.
	void ChamberPanel::fill_board( std::int32_t first ) {
		const cm_actions_t& actions = m_sources.m_actions;
		m_panel.m_first             = first;
		actions.m_board_panel( actions.m_context, cm_maps[ m_index ].m_file, m_panel );
		show_window_values( );
		mark_friends( );

		// the pictures of the bound rows, which reach past the view on both
		// sides, are asked for over the next frames; the rest are kept.
		request_row_avatars( m_avatars, m_panel.m_rows.data( ), m_panel.m_count );
		show_avatars( );
	}

	// the row window bound from first on, as the list scrolled.
	void ChamberPanel::show_window( std::int32_t first ) {
		if( !board_shown( ) || m_index < 0 || !m_sources.m_actions.m_board_panel )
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
		if( board_revision( ) == m_built_board_revision )
			return false;

		build( );

		// practice waits for the boards to say who was which robot.
		if( m_practice_demo > 0 )
			start_practice( m_practice_demo );

		return true;
	}

	// the player's Steam friends, sorted, read as the board opens.
	void ChamberPanel::read_friends( ) {
		const cm_actions_t& actions = m_sources.m_actions;
		m_friends.clear( );

		if( actions.m_friend_ids && actions.m_friend_ids( actions.m_context, m_friends ) )
			std::sort( m_friends.begin( ), m_friends.end( ) );
		else
			m_friends.clear( );
	}

	// the rows' runners who are Steam friends get their badge.
	void ChamberPanel::mark_friends( ) {
		for( std::size_t row = 0; row < m_panel.m_count; ++row ) {
			boards::board_row_t& shown = m_panel.m_rows[ row ];

			for( std::size_t runner = 0; runner < 2; ++runner ) {
				const std::uint64_t id    = shown.m_ids[ runner ];
				shown.m_friends[ runner ] = id != 0 && std::binary_search( m_friends.begin( ), m_friends.end( ), id );
			}
		}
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

	std::uint32_t ChamberPanel::board_revision( ) const {
		const cm_actions_t& actions = m_sources.m_actions;
		return actions.m_board_revision ? actions.m_board_revision( actions.m_context ) : 0;
	}

	void ChamberPanel::read_settings( ) {
		read_toggles( );
		read_comparison( );
	}

	void ChamberPanel::read_toggles( ) {
		const cm_actions_t& actions = m_sources.m_actions;

		for( std::size_t index = 0; index < m_toggles.size( ); ++index ) {
			bool available{ };
			m_toggles[ index ] = actions.m_feature &&
			                     actions.m_feature( actions.m_context, toggles[ index ].m_feature, available ) != 0;
			m_toggles_available[ index ] = available;
		}
	}

	const setting_info_t* ChamberPanel::comparison_setting( setting_id_t& setting ) const {
		const Config* config = m_sources.m_config;
		setting              = config ? config->find( timer::compare_setting ) : invalid_setting;
		if( setting == invalid_setting )
			return nullptr;

		const setting_info_t* info = config->info( setting );
		return info && info->m_type == setting_type_t::choice ? info : nullptr;
	}

	void ChamberPanel::read_comparison( ) {
		setting_id_t          setting{ };
		const setting_info_t* info = comparison_setting( setting );
		m_compare_count            = info ? 1 : 0;

		if( !info )
			return;

		// a value the list doesn't offer shows as it is.
		const std::size_t current = current_entry( *m_sources.m_config, setting, *info );
		const bool        listed  = current < offered( *info );
		m_compare.m_id            = static_cast< std::int32_t >( setting );
		m_compare.m_entry         = listed ? static_cast< std::int32_t >( current ) : -1;
		copy_text( m_compare.m_value,
		           listed ? info->m_choices[ current ].m_label : m_sources.m_config->text( setting ) );
	}

	bool ChamberPanel::choose_comparison( std::size_t index ) {
		setting_id_t          setting{ };
		const setting_info_t* info = comparison_setting( setting );
		if( !info || index >= offered( *info ) )
			return false;

		if( !m_sources.m_config->set_text( setting, info->m_choices[ index ].m_id ) )
			return false;

		read_comparison( );
		build_board( );
		publish( );

		return true;
	}

	// Compare against: the timer's setting, picked from a dropdown as in Settings.
	bool ChamberPanel::fill_comparisons( std::int32_t, Dropdown& list ) {
		setting_id_t          setting{ };
		const setting_info_t* info = comparison_setting( setting );
		if( !info )
			return false;

		const std::size_t count   = offered( *info );
		const std::size_t current = current_entry( *m_sources.m_config, setting, *info );

		for( std::size_t index = 0; index < count; ++index )
			list.add( info->m_choices[ index ].m_label, index == current );

		return count > 0;
	}

	void ChamberPanel::step_comparison( std::int32_t, std::int32_t direction ) {
		setting_id_t          setting{ };
		const setting_info_t* info = comparison_setting( setting );

		const std::size_t count = info ? offered( *info ) : 0;
		if( count == 0 )
			return;

		// from a value outside the list, Left goes to the last entry and Right to the first.
		const std::size_t current = current_entry( *m_sources.m_config, setting, *info );
		const bool        back    = direction < 0;

		if( current == count )
			choose_comparison( back ? count - 1 : 0 );
		else
			choose_comparison( ( current + ( back ? count - 1 : 1 ) ) % count );
	}

	void ChamberPanel::pick_comparison( std::int32_t, std::size_t index ) {
		choose_comparison( index );
	}

	void ChamberPanel::publish( ) {
		if( m_sources.m_ui && m_model != invalid_model )
			m_sources.m_ui->dirty_all( m_model );
	}

	// a scroll or an arrived picture changes the board's rows and window
	// only: the rest of the screen's model isn't read again.
	void ChamberPanel::publish_rows( ) {
		if( !m_sources.m_ui || m_model == invalid_model )
			return;

		m_sources.m_ui->dirty( m_model, "board_rows" );
		m_sources.m_ui->dirty( m_model, "panel_window" );
	}

	void ChamberPanel::notice( const char* text ) {
		if( m_sources.m_ui )
			m_sources.m_ui->toast( text, toast_t::info );
	}

	bool ChamberPanel::flip_comparison( ) {
		if( m_compare_count == 0 )
			return false;

		const auto personal_best = static_cast< std::int32_t >( timer::comparison_t::personal_best );
		const auto world_record  = static_cast< std::int32_t >( timer::comparison_t::world_record );
		const auto next          = m_compare.m_entry == personal_best ? world_record : personal_best;

		return choose_comparison( static_cast< std::size_t >( next ) );
	}

	void ChamberPanel::close( ) {
		m_dropdown.close( );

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
		if( m_sources.m_config && m_tab_setting != invalid_setting )
			m_sources.m_config->set_toggle( m_tab_setting, tab == panel_tab_t::board );

		build_board( );
		build_stats( );
		publish( );
	}

	void ChamberPanel::show_board( bool board ) {
		show_tab( board ? panel_tab_t::board : panel_tab_t::runs );
	}

	bool ChamberPanel::watch_run( std::int32_t row, std::int32_t runner ) {
		const cm_actions_t& actions = m_sources.m_actions;
		if( m_index < 0 || !actions.m_watch_run )
			return false;

		const bool started = actions.m_watch_run( actions.m_context, cm_maps[ m_index ].m_file, row, runner );
		if( !started )
			notice( m_panel.m_downloading ? "Another demo is still downloading" : "This run has no demo to watch" );

		build_board( );
		publish( );

		return started;
	}

	// the run becomes what the timer compares against; the panel's line
	// says whose it is and how far its splits got.
	bool ChamberPanel::compare_run( std::int32_t row ) {
		const cm_actions_t& actions = m_sources.m_actions;
		if( m_index < 0 || !actions.m_compare_run )
			return false;

		const bool chosen = actions.m_compare_run( actions.m_context, cm_maps[ m_index ].m_file, row );
		if( !chosen )
			notice( "That run can't be compared against" );

		read_comparison( );
		build_board( );
		publish( );

		return chosen;
	}

	// the run is the one the partner plays, with this runner as the
	// partner, and the chamber starts with it.
	bool ChamberPanel::practice_partner( std::int32_t row, std::int32_t runner ) {
		const boards::board_row_t* bound = bound_row( row );
		if( !bound || runner < 0 || runner > 1 || !bound->m_coop ) {
			notice( "The chamber couldn't start with this partner" );
			return false;
		}

		m_practice_demo = 0;
		return start_practice( bound->m_demos[ runner ] );
	}

	// an older run doesn't say which robot each player was: practice waits
	// for their demo to say (update asks again as the boards answer).
	bool ChamberPanel::start_practice( std::int64_t demo ) {
		const cm_actions_t& actions = m_sources.m_actions;
		const bool          waited  = m_practice_demo == demo;
		m_practice_demo             = 0;

		if( m_index < 0 || !m_can_practice || !actions.m_partner_ready || demo <= 0 )
			return false;

		// does the client know which robot they were?
		const char* map = cm_maps[ m_index ].m_file;
		switch( actions.m_partner_ready( actions.m_context, map, demo ) ) {
		case partner_ready_t::ready:
			break;
		case partner_ready_t::waiting:
			m_practice_demo = demo;

			if( !waited )
				notice( "Reading this player's demo to see which robot they were" );

			return false;
		default:
			notice( "Couldn't tell which robot this player was" );
			return false;
		}

		// their run is the chamber's chosen one from now on.
		const bool started = actions.m_practice_partner( actions.m_context, map, demo );
		if( !started )
			notice( "The chamber couldn't start with this partner" );

		read_comparison( );
		build_board( );
		publish( );

		return started;
	}

	bool ChamberPanel::watch_video( std::int32_t row, std::int32_t runner ) {
		const cm_actions_t& actions = m_sources.m_actions;
		if( m_index < 0 || !actions.m_watch_video )
			return false;

		if( !actions.m_watch_video( actions.m_context, cm_maps[ m_index ].m_file, row, runner ) ) {
			notice( "The video couldn't be opened" );
			return false;
		}

		notice( "The video opens in your browser" );
		return true;
	}

	void ChamberPanel::toggle( toggle_t which ) {
		const auto          index   = static_cast< std::size_t >( which );
		const cm_actions_t& actions = m_sources.m_actions;

		if( index >= m_toggles.size( ) )
			return;

		// flip it from what it is now.
		read_toggles( );

		if( !actions.m_set_feature ||
		    !actions.m_set_feature( actions.m_context, toggles[ index ].m_feature, m_toggles[ index ] ? 0 : 1 ) ) {
			char text[ 64 ];
			std::snprintf( text, sizeof( text ), "%s isn't available yet", toggles[ index ].m_name );
			notice( text );
		}

		// show what it became.
		read_toggles( );
		publish( );
	}
}
