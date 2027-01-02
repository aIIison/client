// --hud-editor: the HUD layout editor over the sample run, driven into the state asked for.
#include "sample_hud.h"

#include "hud/hud_share.h"

#include <cstdio>

namespace p2sr::sandbox {
	// --hud-editor's state, set up a few frames in.
	void SampleHud::drive_editor( ) {
		// the editor opens once the HUD shows the run's values.
		if( m_edit && m_frame == 5 )
			m_editor.open( );

		if( m_edit_state == "every" && m_frame == 6 )
			show_every_element( );

		if( m_edit_state == "nobar" && m_frame == 6 )
			m_editor.toggle_bar( );

		// the panels and selections each state asks for.
		open_editor_picker( );
		show_share_panel( );
		select_options( );

		if( m_edit_state == "resize" && m_frame == 20 ) {
			resize_timer( );
			return;
		}

		// else the states that move the speed element.
		drag_speed( );
	}

	// picker, search, picker-edit or picker-edit-right: the picker open, searched.
	void SampleHud::open_editor_picker( ) {
		const bool picker_edit = m_edit_state == "picker-edit" || m_edit_state == "picker-edit-right";
		const bool picker      = m_edit_state == "picker" || m_edit_state == "search" || picker_edit;

		if( !picker || m_frame != 10 )
			return;

		m_editor.open_picker( );

		if( m_edit_state == "search" )
			m_editor.search( "speed" );
	}

	// share or import: the Share panel exporting, or previewing a layout that puts the timer at the bottom.
	void SampleHud::show_share_panel( ) {
		if( ( m_edit_state != "share" && m_edit_state != "import" ) || m_frame != 20 )
			return;

		share::SharePanel& panel = m_editor.share_panel( );

		// the export needs nothing but the panel.
		if( m_edit_state == "share" ) {
			panel.open( share::panel_mode_t::exporting );
			return;
		}

		// the made-up shared layout: this one with the timer moved.
		hud::shared_layout_t theirs = hud::share_layout( m_hud.registry( ), m_editor.layout( ), "Centred timer" );

		for( hud::shared_element_t& element : theirs.m_elements ) {
			if( element.m_id == "timer" )
				element.m_setting = "1 top 0 0.1";
		}

		// preview it, as a pasted code.
		panel.open( share::panel_mode_t::importing );
		panel.load( share::encode( share::kind_t::hud_layout, hud::share_version, hud::write_shared( theirs ) ) );
	}

	// options: the element selected once it has a size; with the picker open, the timer, or for
	// picker-edit-right a mod's element in the right half, so the options panel goes past the picker.
	// options-end: its last option focused too, so a long panel scrolls to it. ask: nudged, then Escape.
	void SampleHud::select_options( ) {
		const bool options_end = m_edit_state == "options-end";

		if( options_end && m_frame == 30 && m_editor.option_count( ) > 0 )
			m_editor.focus_option( m_editor.option_count( ) - 1 );

		const bool ask = m_edit_state == "ask";

		if( ask && m_frame == 30 ) {
			m_editor.key( ui_key::right, false );
			m_editor.key( ui_key::escape, false );
		}

		// the states that select an element.
		const bool picker_edit = m_edit_state == "picker-edit" || m_edit_state == "picker-edit-right";

		const bool wanted = m_edit_state == "options" || options_end || picker_edit || ask;

		if( !wanted || m_frame != 20 )
			return;

		// which element that is.
		const std::string selected = m_edit_state == "picker-edit-right" ? "mod1_element_2" : m_select;

		for( std::size_t index = 0; index < m_hud.registry( ).count( ); ++index ) {
			if( m_hud.registry( ).element( index )->m_id == selected )
				m_editor.select( static_cast< std::int32_t >( index ) );
		}
	}

	// resize: the timer selected and its handle held, grown until its bottom edge is 4 px short of the screen's
	// middle line, which it snaps to.
	void SampleHud::resize_timer( ) {
		for( std::size_t at = 0; at < m_editor.item_count( ); ++at ) {
			const hud::editor_item_t& item = m_editor.items( )[ at ];

			if( !measured_as( item, "timer" ) )
				continue;

			m_editor.select( item.m_index );
			m_editor.press( item.m_left + item.m_width, item.m_top + item.m_height );
			m_editor.move( item.m_left + item.m_width, m_editor.screen_height( ) * 0.5f - 4.0f, false );
		}
	}

	// drag: once the editor has sizes, the speed element taken by its middle and held 200 px up, 5 px right of
	// the centre line, which it snaps to; top: dropped at the top edge on the centre line.
	void SampleHud::drag_speed( ) {
		const bool drag = m_edit_state == "drag";

		const bool holds = drag || m_edit_state == "top";
		const bool ready = m_editor.option_count( ) == 0 && m_frame >= 20;

		// only those two states, and only once.
		if( !holds || !ready )
			return;

		for( std::size_t at = 0; at < m_editor.item_count( ); ++at ) {
			const hud::editor_item_t& item = m_editor.items( )[ at ];

			if( !measured_as( item, "speed" ) )
				continue;

			// take it by its middle.
			const float x = item.m_left + item.m_width * 0.5f;
			const float y = item.m_top + item.m_height * 0.5f;
			m_editor.press( x, y );

			if( drag ) {
				m_editor.move( m_editor.screen_width( ) * 0.5f + 5.0f, y - 200.0f, false );
				continue;
			}

			// top: all the way up on the centre line, and let go.
			m_editor.move( m_editor.screen_width( ) * 0.5f, item.m_height * 0.5f, true );
			m_editor.release( m_editor.screen_width( ) * 0.5f, item.m_height * 0.5f, true );
		}
	}

	// is it the element with that id, its size known?
	bool SampleHud::measured_as( const hud::editor_item_t& item, const std::string& id ) {
		return m_hud.registry( ).element( static_cast< std::size_t >( item.m_index ) )->m_id == id && item.m_measured;
	}

	bool SampleHud::element_centre( const std::string& id, float& x, float& y ) {
		for( std::size_t at = 0; m_edit && at < m_editor.item_count( ); ++at ) {
			const hud::editor_item_t& item = m_editor.items( )[ at ];

			if( !measured_as( item, id ) || !item.m_shown )
				continue;

			x = item.m_left + item.m_width * 0.5f;
			y = item.m_top + item.m_height * 0.5f;

			return true;
		}

		return false;
	}

	bool SampleHud::edit( const std::string& state ) {
		m_edit_state = state;

		// the editor over the sample run.
		m_client.components( ).install( m_editor );
		if( !m_editor.works( ) )
			return false;

		m_state.m_demo_recording = true;

		// then what the state adds before it opens.
		if( state == "hidden" )
			hide_attempt( );

		const bool picker = state == "picker" || state == "search" || state == "picker-edit";

		if( ( picker || state == "picker-edit-right" ) && !add_sample_mods( ) )
			return false;

		m_edit = true;

		return true;
	}

	// every: all elements in the practice layout, side by side in columns.
	void SampleHud::show_every_element( ) {
		hud::HudRegistry& registry = m_hud.registry( );
		m_editor.pick_layout( hud::layout_id_t::practice );

		for( std::size_t index = 0; index < registry.count( ); ++index ) {
			const float column = static_cast< float >( index % 4 );
			const float row    = static_cast< float >( index / 4 );

			registry.set_placement(
			    index, hud::layout_id_t::practice,
			    { { hud::anchor_t::top_left, 0.02f + 0.245f * column, 0.05f + 0.23f * row }, true } );
		}
	}

	void SampleHud::hide_attempt( ) {
		for( std::size_t index = 0; index < m_hud.registry( ).count( ); ++index ) {
			if( m_hud.registry( ).element( index )->m_id == "attempt" )
				m_hud.registry( ).set_visible( index, false );
		}
	}

	// six made-up mods with twenty elements each; two shown, in the middle of the screen.
	bool SampleHud::add_sample_mods( ) {
		const char* const mods[]{ "Route notes", "Speed tools", "Coop helpers",
		                          "Input display", "Practice aids", "Stream overlay" };
		const char* const stems[]{ "Route marker", "Speed graph", "Partner panel",
		                           "Key overlay", "Practice note", "Stream label" };

		// the mods take turns with the two name lists.
		for( std::size_t mod = 0; mod < 6; ++mod ) {
			for( std::size_t number = 1; number <= 20; ++number ) {
				char label[ 48 ];
				std::snprintf( label, sizeof( label ), "%s %02u", stems[ mod ], static_cast< unsigned >( number ) );
				const bool         shown = mod == 1 && number <= 2;
				hud::hud_element_t element{ "mod" + std::to_string( mod ) + "_element_" + std::to_string( number ),
				                            "test/hud_element.rml",
				                            label,
				                            0.45f + 0.12f * static_cast< float >( number - 1 ),
				                            0.45f,
				                            shown };
				element.m_source = mods[ mod ];

				// a mod's id is its element's source.
				if( !m_hud.registry( ).add( element ) )
					return false;
			}
		}

		return true;
	}
}
