#include "hud_editor.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <string>
#include <utility>
#include <vector>

// what the HUD editor's buttons do to elements and layouts: show, hide, reset, copy and undo.
// Setting the editor up and its frames are in hud_editor.cpp, the mouse and the keys in hud_editor_input.cpp.
namespace p2sr::hud {
	// -- every layout kept, for Cancel and Undo --

	void HudEditor::capture( layouts_t& layouts ) const {
		const HudRegistry& elements = registry( );
		layouts.m_elements.clear( );

		for( std::size_t index = 0; index < elements.count( ); ++index ) {
			saved_t element{ elements.element( index )->m_id, { }, {} };

			for( std::size_t layout = 0; layout < layout_count; ++layout ) {
				element.m_places[ layout ] = elements.placement( index, static_cast< layout_id_t >( layout ) );
				element.m_values[ layout ] = elements.values( index, static_cast< layout_id_t >( layout ) );
			}

			layouts.m_elements.push_back( element );
		}

		for( std::size_t layout = 0; layout < layout_count; ++layout )
			layouts.m_names[ layout ] = elements.name( static_cast< layout_id_t >( layout ) );
	}

	void HudEditor::restore( const layouts_t& layouts ) {
		HudRegistry& elements = registry( );

		for( std::size_t index = 0; index < elements.count( ); ++index ) {
			const saved_t* element = find( layouts, elements.element( index )->m_id );
			if( !element )
				continue;

			// only what differs: the registry shows an element again at every write.
			bool changed = false;

			for( std::size_t at = 0; at < layout_count; ++at ) {
				const auto layout = static_cast< layout_id_t >( at );

				if( !same_placement( elements.placement( index, layout ), element->m_places[ at ] ) )
					changed = elements.set_placement( index, layout, element->m_places[ at ] ) || changed;

				if( elements.values( index, layout ) != element->m_values[ at ] )
					changed = elements.set_values( index, layout, element->m_values[ at ] ) || changed;
			}

			// the editor shows one that the registry holds hidden too, like the full game timer in a demo.
			if( changed && m_open )
				show_element( index );
		}

		for( std::size_t layout = 0; layout < layout_count; ++layout )
			elements.set_name( static_cast< layout_id_t >( layout ), layouts.m_names[ layout ] );
	}

	const HudEditor::saved_t* HudEditor::find( const layouts_t& layouts, const std::string& id ) noexcept {
		for( const saved_t& element : layouts.m_elements ) {
			if( element.m_id == id )
				return &element;
		}

		return nullptr;
	}

	bool HudEditor::same_layouts( const layouts_t& a, const layouts_t& b ) noexcept {
		for( const saved_t& element : a.m_elements ) {
			const saved_t* other = find( b, element.m_id );

			for( std::size_t layout = 0; other && layout < layout_count; ++layout ) {
				if( !same_placement( element.m_places[ layout ], other->m_places[ layout ] ) ||
				    element.m_values[ layout ] != other->m_values[ layout ] )
					return false;
			}
		}

		return std::equal( std::begin( a.m_names ), std::end( a.m_names ), std::begin( b.m_names ) );
	}

	void HudEditor::keep_undo( merge_t merge, std::size_t option ) {
		// what is done to a previewed import is one step with it, once it is kept.
		if( !m_open || m_previewing )
			return;

		// the same change going on, such as the next press of an arrow?
		const bool goes_on = merge != merge_t::none && merge == m_merge && option == m_merge_option;
		if( !goes_on )
			m_undo.push_back( { std::move( m_now ), m_selected } );

		m_merge        = merge;
		m_merge_option = option;
		capture( m_now );

		// everything is as before: that is no step.
		if( same_layouts( m_now, m_undo.back( ).m_layouts ) ) {
			m_undo.pop_back( );
			seal( );
		}

		// the oldest step goes when there are too many.
		if( m_undo.size( ) > max_undo )
			m_undo.erase( m_undo.begin( ) );

		m_can_undo = !m_undo.empty( );
	}

	bool HudEditor::undo( ) {
		// under the Share panel the layout holds still.
		if( !m_open || m_dragging || m_share.showing( ) || m_undo.empty( ) )
			return false;

		// take the last step, and put everything back as it says.
		const undo_t step = std::move( m_undo.back( ) );
		m_undo.pop_back( );
		m_can_undo = !m_undo.empty( );
		restore( step.m_layouts );
		capture( m_now );

		// the picker, the frames, the selection and the bar follow.
		sync_picker( );
		refresh( );
		select( step.m_selected );

		return true;
	}

	// -- showing, hiding and resetting --

	bool HudEditor::set_shown( std::size_t index, bool shown ) {
		if( m_all_layouts )
			return set_shown_all( index, shown );

		if( !m_open || m_dragging || index >= registry( ).count( ) )
			return false;

		if( registry( ).visible( index ) == shown || !registry( ).set_visible( index, shown ) )
			return false;

		shown_changed( index, shown );
		return true;
	}

	void HudEditor::shown_changed( std::size_t index, bool shown ) {
		keep_undo( );
		show_element( index );
		m_picker.set_on( index, shown );
		describe_picker( );

		// one shown gets its frame now, and is selected; one hidden is no longer.
		refresh( );

		if( shown )
			select( static_cast< std::int32_t >( index ) );
		else if( m_selected == static_cast< std::int32_t >( index ) )
			select( -1 );

		describe( );
		publish( );
	}

	bool HudEditor::set_shown_all( std::size_t index, bool shown ) {
		if( !m_open || m_dragging || index >= registry( ).count( ) )
			return false;

		HudRegistry&          elements      = registry( );
		const layout_id_t     from          = layout( );
		const placement_t     source        = elements.placement( index, from );
		const option_values_t values        = elements.values( index, from );
		const bool            practice_only = elements.element( index )->m_practice_only;

		for( std::size_t layout = 0; layout < layout_count; ++layout ) {
			placement_t target = elements.placement( index, static_cast< layout_id_t >( layout ) );

			// shown: as it is in the edited layout, where it is allowed. hidden: the rest stays.
			if( shown ) {
				target           = source;
				target.m_visible = !practice_only || layout == static_cast< std::size_t >( layout_id_t::practice );
				elements.set_values( index, static_cast< layout_id_t >( layout ), values );
			}
			else
				target.m_visible = false;

			elements.set_placement( index, static_cast< layout_id_t >( layout ), target );
		}

		shown_changed( index, shown );
		return true;
	}

	void HudEditor::remove_selected( ) {
		if( m_selected >= 0 )
			set_shown( static_cast< std::size_t >( m_selected ), false );
	}

	void HudEditor::reset_selected( ) {
		if( m_selected < 0 || m_dragging )
			return;

		const auto index = static_cast< std::size_t >( m_selected );
		reset_element( index );
		keep_undo( );
		show_again( index );
	}

	void HudEditor::reset_all( ) {
		m_dragging = false;
		m_resizing = false;

		// every element, here and with all layouts on everywhere.
		for( std::size_t index = 0; index < registry( ).count( ); ++index )
			reset_element( index );

		keep_undo( );
		show_all( );
	}

	void HudEditor::reset_element( std::size_t index ) {
		if( !m_all_layouts ) {
			registry( ).reset( index );
			return;
		}

		// with all layouts on, each one's own defaults.
		for( std::size_t layout = 0; layout < layout_count; ++layout )
			registry( ).reset( index, static_cast< layout_id_t >( layout ) );
	}

	void HudEditor::show_again( std::size_t index ) {
		show_element( index );
		sync_picker( );
		refresh( );
		describe( );
		publish( );
	}

	void HudEditor::show_all( ) {
		for( std::size_t index = 0; index < registry( ).count( ); ++index )
			show_element( index );

		sync_picker( );
		refresh( );
		describe( );
		publish( );
	}

	// -- the layouts --

	void HudEditor::pick_layout( layout_id_t layout ) {
		if( !m_open || m_dragging || static_cast< std::size_t >( layout ) >= layout_count )
			return;

		// an import being previewed belongs to the layout left, and so does a run of changes.
		m_share.close( );
		seal( );

		// the HUD fades to the other one.
		m_layout = static_cast< std::int32_t >( layout );
		registry( ).select( layout, m_sources.m_hud->clock( ), true );

		// the practice layout lists the practice-only elements too.
		list_elements( );
		sync_picker( );
		refresh( );
		describe( );
		publish( );
	}

	std::string HudEditor::layout_name_text( layout_id_t layout ) const {
		const auto        index = static_cast< std::size_t >( layout );
		const std::string name  = index < layout_count ? registry( ).name( layout ) : std::string{ };
		if( !name.empty( ) || index >= layout_count )
			return name;

		return std::string{ layout_label( layout ) } + " layout";
	}

	void HudEditor::set_all_layouts( bool all ) {
		if( all == m_all_layouts )
			return;

		// the next change lands in other layouts than the last, so it isn't more of that one.
		seal( );
		m_all_layouts = all;

		if( !m_open )
			return;

		describe( );
		publish( );
	}

	void HudEditor::spread_place( std::size_t index ) {
		if( !m_all_layouts )
			return;

		HudRegistry&      elements = registry( );
		const layout_id_t from     = layout( );
		const layout_t    place    = elements.layout( index );

		for( std::size_t at = 0; at < layout_count; ++at ) {
			const auto  id     = static_cast< layout_id_t >( at );
			placement_t target = elements.placement( index, id );
			target.m_layout    = place;

			if( id != from )
				elements.set_placement( index, id, target );
		}
	}

	void HudEditor::spread_option( std::size_t index, std::size_t option ) {
		if( !m_all_layouts )
			return;

		HudRegistry&       elements = registry( );
		const layout_id_t  from     = layout( );
		const std::int32_t value    = elements.values( index )[ option ];

		for( std::size_t at = 0; at < layout_count; ++at ) {
			const auto      id     = static_cast< layout_id_t >( at );
			option_values_t values = elements.values( index, id );
			values[ option ]       = value;

			if( id != from )
				elements.set_values( index, id, values );
		}
	}

	bool HudEditor::apply_all( ) {
		if( !m_open || m_dragging || m_selected < 0 )
			return false;

		const auto index = static_cast< std::size_t >( m_selected );
		if( index >= registry( ).count( ) )
			return false;

		copy_element( index );
		keep_undo( );
		show_again( index );

		if( m_sources.m_ui )
			m_sources.m_ui->toast( "Applied to all three layouts", toast_t::success );

		return true;
	}

	bool HudEditor::copy_to_all( ) {
		if( !m_open || m_dragging )
			return false;

		for( std::size_t index = 0; index < registry( ).count( ); ++index )
			copy_element( index );

		keep_undo( );
		show_all( );

		if( m_sources.m_ui )
			m_sources.m_ui->toast( "Copied to all three layouts", toast_t::success );

		return true;
	}

	void HudEditor::copy_element( std::size_t index ) {
		HudRegistry&          elements      = registry( );
		const layout_id_t     from          = layout( );
		const placement_t     place         = elements.placement( index, from );
		const option_values_t values        = elements.values( index, from );
		const bool            practice_only = elements.element( index )->m_practice_only;

		for( std::size_t layout = 0; layout < layout_count; ++layout ) {
			if( layout == static_cast< std::size_t >( from ) )
				continue;

			placement_t target = place;

			// hidden where it isn't allowed.
			if( practice_only && layout != static_cast< std::size_t >( layout_id_t::practice ) )
				target.m_visible = false;

			elements.set_placement( index, static_cast< layout_id_t >( layout ), target );
			elements.set_values( index, static_cast< layout_id_t >( layout ), values );
		}
	}
}
