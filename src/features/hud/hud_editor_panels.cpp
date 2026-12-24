#include "hud_editor.h"

#include "callback.h"
#include "display_format.h"
#include "elements/number_steps.h"
#include "hud_share.h"
#include "screen_input.h"
#include "text.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

// the HUD editor's panels: the element picker, the selected element's options and the Share panel.
// The bar, the frames and the mouse are in hud_editor.cpp.
namespace p2sr::hud {
	namespace {
		// an option's index from the event's first argument.
		bool option_of( const char* const* arguments, std::size_t count, std::size_t& option ) noexcept {
			std::int32_t index{ };
			if( !argument_number( arguments, count, index ) || index < 0 )
				return false;

			option = static_cast< std::size_t >( index );
			return true;
		}

		// an option and its value as the panel shows them.
		void fill_row( const option_t& info, std::int32_t value, editor_option_t& row ) {
			copy_text( row.m_label, info.m_label );
			row.m_type = static_cast< std::int32_t >( info.m_type );
			row.m_on   = value != 0;
			format_value( info, value, row.m_value, sizeof( row.m_value ) );

			// a number at an end can't step any further.
			if( info.m_type == option_type_t::number ) {
				row.m_lowest  = step_value( info, value, -1 ) == value;
				row.m_highest = step_value( info, value, 1 ) == value;
			}

			row.m_choice = value;
			if( info.m_type != option_type_t::choice )
				return;

			// a choice's labels, one member each.
			char* const choices[]{ row.m_choice_0, row.m_choice_1, row.m_choice_2, row.m_choice_3 };
			static_assert( sizeof( choices ) / sizeof( choices[ 0 ] ) == max_option_choices, "one label per choice" );
			row.m_choice_count = static_cast< std::int32_t >( info.m_choice_count );

			for( std::size_t choice = 0; choice < info.m_choice_count; ++choice )
				copy_text( choices[ choice ], sizeof( row.m_choice_0 ), info.m_choices[ choice ].m_label );
		}
	}

	// ---- the picker ---------------------------------------------------------------

	void HudEditor::bind_picker_events( model_binder_t& bind ) {
		bind.event( "picker", member_callback< &HudEditor::on_picker > );
		bind.event( "picker_searching", member_callback< &HudEditor::on_picker_searching > );
		bind.event( "picker_search", member_callback< &HudEditor::on_picker_search > );
		bind.event< &HudEditor::on_picker_toggle >( "picker_toggle" );
		bind.event( "picker_scroll", member_callback< &HudEditor::on_picker_scroll > );
	}

	// the bar's Add element opens the picker, or closes it; picker('close') is the picker's own Close.
	void HudEditor::on_picker( const char* const* arguments, std::size_t count ) {
		const bool close = count > 0 && arguments[ 0 ] && std::strcmp( arguments[ 0 ], "close" ) == 0;

		if( m_picker_open || close )
			close_picker( );
		else
			open_picker( );
	}

	// picker_searching(focused): the picker's search took the focus (1) or lost it (0).
	void HudEditor::on_picker_searching( const char* const* arguments, std::size_t count ) {
		std::int32_t focused{ };
		searching( argument_number( arguments, count, focused ) && focused != 0 );
	}

	void HudEditor::on_picker_search( const char* const* arguments, std::size_t count ) {
		search( count > 0 ? arguments[ 0 ] : "" );
	}

	// picker_toggle(element): an element row's switch, in the edited layout or, with Edit all layouts, in every one.
	void HudEditor::on_picker_toggle( std::int32_t element ) {
		if( element < 0 )
			return;

		const auto index = static_cast< std::size_t >( element );
		set_shown( index, !registry( ).visible( index ) );
	}

	// picker_scroll(wheel): the wheel's notches, down positive; two rows each way.
	void HudEditor::on_picker_scroll( const char* const* arguments, std::size_t count ) {
		if( count == 0 || !arguments[ 0 ] )
			return;

		const float notches = std::strtof( arguments[ 0 ], nullptr );
		if( notches > 0.0f )
			scroll_picker( 2 );
		else if( notches < 0.0f )
			scroll_picker( -2 );
	}

	void HudEditor::describe_picker( ) {
		m_picker_scrolls    = m_picker.scrolls( );
		m_picker_empty      = m_picker.empty( );
		m_picker_thumb_top  = m_picker.thumb_top( );
		m_picker_thumb_size = m_picker.thumb_size( );
		copy_text( m_picker_query, m_picker.query( ) );
		display::format_count( m_picker.on_count( ), m_picker.count( ), m_picker_total, sizeof( m_picker_total ) );
	}

	// the picker's switches after a change it didn't make: a reset, another layout.
	void HudEditor::sync_picker( ) {
		for( std::size_t index = 0; index < registry( ).count( ); ++index )
			m_picker.set_on( index, registry( ).visible( index ) );

		describe_picker( );
	}

	void HudEditor::list_elements( ) {
		const HudRegistry&            elements = registry( );
		const bool                    practice = elements.selected( ) == layout_id_t::practice;
		std::vector< picker_entry_t > entries;
		entries.reserve( elements.count( ) );

		for( std::size_t index = 0; index < elements.count( ); ++index ) {
			const hud_element_t* element = elements.element( index );
			if( element->m_practice_only && !practice )
				continue;

			picker_entry_t entry{ };
			entry.m_source  = element->m_source.empty( ) ? client_source : element->m_source;
			entry.m_label   = element->m_label;
			entry.m_element = index;
			entry.m_on      = elements.visible( index );
			entries.push_back( std::move( entry ) );
		}

		m_picker.set_entries( std::move( entries ) );
	}

	void HudEditor::open_picker( ) {
		if( !m_open || m_dragging )
			return;

		// every element afresh, with an empty search.
		m_share.close( );
		list_elements( );
		m_picker.set_query( "" );
		m_picker_open = true;
		describe_picker( );
		describe( );
		publish( );
	}

	void HudEditor::close_picker( ) {
		if( !m_picker_open )
			return;

		m_picker_open = false;
		m_searching   = false;
		describe( );
		publish( );
	}

	void HudEditor::search( const char* query ) {
		if( !m_picker_open || std::strcmp( query ? query : "", m_picker.query( ) ) == 0 )
			return;

		m_picker.set_query( query );
		describe_picker( );
		publish( );
	}

	void HudEditor::scroll_picker( std::int32_t rows ) {
		const std::size_t first = m_picker.first( );
		m_picker.scroll( rows );

		if( !m_picker_open || m_picker.first( ) == first )
			return;

		describe_picker( );
		publish( );
	}

	// ---- the selected element's options ---------------------------------------------

	void HudEditor::bind_option_events( model_binder_t& bind ) {
		bind.event< &HudEditor::on_option_focus >( "option_focus" );
		bind.event( "option_step", member_callback< &HudEditor::on_option_step > );
		bind.event( "option_set", member_callback< &HudEditor::on_option_set > );
		bind.event( "option_pick", member_callback< &HudEditor::on_option_pick > );
	}

	// option_focus(index).
	void HudEditor::on_option_focus( std::int32_t option ) {
		if( option >= 0 )
			focus_option( static_cast< std::size_t >( option ) );
	}

	// option_step(index, direction, shift, alt).
	void HudEditor::on_option_step( const char* const* arguments, std::size_t count ) {
		std::size_t option{ };
		if( option_of( arguments, count, option ) )
			step_option( option, argument_steps( arguments, count, 1 ) );
	}

	// option_set(index, text).
	void HudEditor::on_option_set( const char* const* arguments, std::size_t count ) {
		std::size_t option{ };
		if( count > 1 && option_of( arguments, count, option ) )
			type_option( option, arguments[ 1 ] );
	}

	// option_pick(index, choice).
	void HudEditor::on_option_pick( const char* const* arguments, std::size_t count ) {
		std::size_t  option{ };
		std::int32_t choice{ };
		if( option_of( arguments, count, option ) && argument_number( arguments, count, choice, 1 ) )
			pick_option( option, choice );
	}

	void HudEditor::describe_options( ) {
		m_options_shown = m_has_selection && !m_dragging && !m_bar_hidden;

		// the panel fades out with the rows it had.
		if( !m_has_selection )
			return;

		const auto            index  = static_cast< std::size_t >( m_selected );
		const option_table_t  table  = registry( ).options( index );
		const option_values_t values = registry( ).values( index );

		// one row for each option.
		m_option_count = std::min( table.count( ), m_options.size( ) );
		for( std::size_t at = 0; at < m_option_count; ++at ) {
			const std::size_t option = option_in_row( table, at );
			editor_option_t&  row    = m_options[ at ];
			row                      = { };
			row.m_index              = static_cast< std::int32_t >( option );
			row.m_focused            = row.m_index == m_focused_option;
			copy_text( row.m_heading, row_heading( table, at ) );
			fill_row( *table.at( option ), values[ option ], row );
		}
	}

	void HudEditor::focus_option( std::size_t option ) {
		if( m_selected < 0 || option >= m_option_count || m_focused_option == static_cast< std::int32_t >( option ) )
			return;

		m_focused_option = static_cast< std::int32_t >( option );
		describe_options( );
		publish( );
	}

	void HudEditor::step_option( std::size_t option, double steps ) {
		if( m_selected < 0 )
			return;

		const auto      index = static_cast< std::size_t >( m_selected );
		const option_t* info  = registry( ).options( index ).at( option );

		if( info )
			set_option( option, step_value( *info, registry( ).values( index )[ option ], steps ) );
	}

	void HudEditor::type_option( std::size_t option, const char* text ) {
		const auto      index = static_cast< std::size_t >( m_selected );
		const option_t* info  = m_selected >= 0 ? registry( ).options( index ).at( option ) : nullptr;

		std::int32_t value{ };
		if( info && parse_number( *info, text, value ) )
			set_option( option, value );

		// not a number: the field shows the value again.
		else
			m_sources.m_ui->dirty( m_model, "options" );
	}

	void HudEditor::set_option( std::size_t option, std::int32_t value ) {
		if( m_selected < 0 || m_dragging )
			return;

		const auto  index = static_cast< std::size_t >( m_selected );
		const float scale = scale_of( registry( ).values( index ) );

		// into the edited layout, or every one.
		if( registry( ).set_value( index, option, value ) )
			spread_option( index, option );

		// the frame follows a new size.
		resize( index, scale );
		refresh( );
		describe( );
		publish( );
	}

	void HudEditor::pick_option( std::size_t option, std::int32_t choice ) {
		if( m_selected < 0 || m_dragging )
			return;

		const auto  index = static_cast< std::size_t >( m_selected );
		const float scale = scale_of( registry( ).values( index ) );

		if( !registry( ).set_value( index, option, choice ) )
			return;

		spread_option( index, option );
		resize( index, scale );
		refresh( );
		describe( );
		publish( );
	}

	// ---- the Share panel ----------------------------------------------------------

	void HudEditor::share_name( std::string& name ) const {
		name = layout_name_text( layout( ) );
	}

	bool HudEditor::share_export( const std::string& name, std::string& payload, std::string& ) const {
		payload = write_shared( share_layout( registry( ), layout( ), name ) );
		return true;
	}

	bool HudEditor::share_preview( const std::string& payload, std::string& name, std::string& summary,
	                               std::string& error ) {
		shared_layout_t shared;

		if( !read_shared( payload, shared, error ) ) {
			error = "This HUD layout can't be read: " + error + ".";
			return false;
		}

		// what Cancel in the panel puts back.
		HudRegistry&      elements = registry( );
		const layout_id_t edited   = layout( );
		m_before.clear( );

		for( std::size_t index = 0; index < elements.count( ); ++index )
			m_before.push_back( { elements.placement( index, edited ), elements.values( index, edited ) } );

		// show it at once.
		const shared_import_t result = import_layout( elements, edited, shared );
		show_all( );

		// say what it holds.
		name = shared.m_name.empty( ) ? layout_name_text( edited ) : shared.m_name;
		char shown[ 24 ];
		display::format_count( result.m_shown, result.m_placed, shown, sizeof( shown ) );
		summary = std::string{ shown } + " of its elements show in the " + layout_label( edited ) + " layout.";

		// and what of it doesn't show.
		if( result.m_unknown > 0 )
			summary += " " + std::to_string( result.m_unknown ) + ( result.m_unknown == 1 ? " element" : " elements" ) +
			           " from mods you don't have are left out.";

		if( result.m_held > 0 )
			summary += " Practice-only elements stay hidden outside the Practice layout.";

		return true;
	}

	bool HudEditor::share_keep( const std::string& name, std::string& ) {
		registry( ).set_name( layout( ), name );

		// Done saves it, Cancel puts back the layout from when the editor opened.
		m_before.clear( );
		return true;
	}

	void HudEditor::share_drop( ) {
		HudRegistry&      elements = registry( );
		const layout_id_t edited   = layout( );

		for( std::size_t index = 0; index < m_before.size( ) && index < elements.count( ); ++index ) {
			elements.set_placement( index, edited, m_before[ index ].m_place );
			elements.set_values( index, edited, m_before[ index ].m_values );
		}

		m_before.clear( );

		if( m_open )
			show_all( );
	}
}
