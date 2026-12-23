#include "hud_editor.h"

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
	// ---- the picker ---------------------------------------------------------------

	void HudEditor::bind_picker_events( model_binder_t& bind ) {
		// the bar's Add element opens the picker, or closes it; picker('close') is the picker's own Close.
		bind.event( "picker", []( void* context, const char* const* arguments, std::size_t count ) {
			auto* editor = static_cast< HudEditor* >( context );
			if( editor->m_picker_open ||
			    ( count > 0 && arguments[ 0 ] && std::strcmp( arguments[ 0 ], "close" ) == 0 ) )
				editor->close_picker( );
			else
				editor->open_picker( );
		} );

		// picker_searching(focused): the picker's search took the focus (1) or lost it (0).
		bind.event( "picker_searching", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t focused{ };
			static_cast< HudEditor* >( context )->searching( argument_number( arguments, count, focused ) &&
			                                                 focused != 0 );
		} );
		bind.event( "picker_search", []( void* context, const char* const* arguments, std::size_t count ) {
			static_cast< HudEditor* >( context )->search( count > 0 ? arguments[ 0 ] : "" );
		} );

		// picker_toggle(element): an element row's switch, in the edited layout or, with Edit all layouts, in every
		// one.
		bind.event( "picker_toggle", []( void* context, const char* const* arguments, std::size_t count ) {
			auto*        editor = static_cast< HudEditor* >( context );
			std::int32_t element{ };
			if( argument_number( arguments, count, element ) && element >= 0 )
				editor->set_shown( static_cast< std::size_t >( element ),
				                   !editor->registry( ).visible( static_cast< std::size_t >( element ) ) );
		} );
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

			entries.push_back( { element->m_source.empty( ) ? client_source : element->m_source, element->m_label,
			                     index, elements.visible( index ) } );
		}

		m_picker.set_entries( std::move( entries ) );
	}

	void HudEditor::open_picker( ) {
		if( !m_open || m_dragging )
			return;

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
		// option_focus(index), option_step(index, direction, shift, alt),
		// option_set(index, text) and option_pick(index, choice).
		bind.event( "option_focus", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t option{ };
			if( argument_number( arguments, count, option ) && option >= 0 )
				static_cast< HudEditor* >( context )->focus_option( static_cast< std::size_t >( option ) );
		} );
		bind.event( "option_step", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t option{ };
			if( argument_number( arguments, count, option ) && option >= 0 )
				static_cast< HudEditor* >( context )->step_option( static_cast< std::size_t >( option ),
				                                                   argument_steps( arguments, count, 1 ) );
		} );
		bind.event( "option_set", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t option{ };
			if( argument_number( arguments, count, option ) && option >= 0 && count > 1 )
				static_cast< HudEditor* >( context )->type_option( static_cast< std::size_t >( option ),
				                                                   arguments[ 1 ] );
		} );
		bind.event( "option_pick", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t option{ }, choice{ };
			if( argument_number( arguments, count, option ) && argument_number( arguments, count, choice, 1 ) &&
			    option >= 0 )
				static_cast< HudEditor* >( context )->pick_option( static_cast< std::size_t >( option ), choice );
		} );
	}

	void HudEditor::describe_options( ) {
		const HudRegistry& elements = registry( );
		const auto         index    = static_cast< std::size_t >( m_selected );
		const bool         any      = m_has_selection;
		m_options_shown             = any && !m_dragging && !m_bar_hidden;

		if( !any ) {
			m_option_count = 0;
			return;
		}

		const option_table_t  table  = elements.options( index );
		const option_values_t values = elements.values( index );

		m_option_count = std::min( table.count( ), m_options.size( ) );
		for( std::size_t option = 0; option < m_option_count; ++option ) {
			const option_t&    info  = *table.at( option );
			const std::int32_t value = values[ option ];
			editor_option_t&   row   = m_options[ option ];
			row                      = { };
			row.m_index              = static_cast< std::int32_t >( option );
			copy_text( row.m_heading, option_heading( table, option ) );
			copy_text( row.m_label, info.m_label );
			row.m_type = static_cast< std::int32_t >( info.m_type );
			row.m_on   = value != 0;
			format_value( info, value, row.m_value, sizeof( row.m_value ) );
			row.m_lowest       = info.m_type == option_type_t::number && step_value( info, value, -1 ) == value;
			row.m_highest      = info.m_type == option_type_t::number && step_value( info, value, 1 ) == value;
			row.m_choice       = value;
			row.m_choice_count = static_cast< std::int32_t >( info.m_type == option_type_t::choice ? info.m_choice_count
			                                                                                       : 0 );
			row.m_focused      = static_cast< std::int32_t >( option ) == m_focused_option;
			char* const choices[]{ row.m_choice_0, row.m_choice_1, row.m_choice_2, row.m_choice_3 };
			static_assert( sizeof( choices ) / sizeof( choices[ 0 ] ) == max_option_choices, "one label per choice" );

			for( std::size_t choice = 0; choice < static_cast< std::size_t >( row.m_choice_count ); ++choice )
				copy_text( choices[ choice ], sizeof( row.m_choice_0 ), info.m_choices[ choice ].m_label );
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
		const auto      index = static_cast< std::size_t >( m_selected );
		const option_t* info  = m_selected >= 0 ? registry( ).options( index ).at( option ) : nullptr;
		if( !info )
			return;

		set_option( option, step_value( *info, registry( ).values( index )[ option ], steps ) );
	}

	void HudEditor::type_option( std::size_t option, const char* text ) {
		const option_t* info =
		    m_selected >= 0 ? registry( ).options( static_cast< std::size_t >( m_selected ) ).at( option ) : nullptr;

		std::int32_t value{ };
		if( info && parse_number( *info, text, value ) )
			set_option( option, value );
		else
			m_sources.m_ui->dirty( m_model, "options" );  // the field shows the value again
	}

	void HudEditor::set_option( std::size_t option, std::int32_t value ) {
		if( m_selected < 0 || m_dragging )
			return;

		const auto  index = static_cast< std::size_t >( m_selected );
		const float scale = scale_of( registry( ).values( index ) );

		if( registry( ).set_value( index, option, value ) )
			spread_option( index, option );

		resize( index, scale );
		refresh( );
		describe( );
		publish( );
	}

	void HudEditor::pick_option( std::size_t option, std::int32_t choice ) {
		const auto index = static_cast< std::size_t >( m_selected );

		if( m_selected < 0 || m_dragging )
			return;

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

	void HudEditor::share_name( void* context, std::string& name ) {
		const auto* editor = static_cast< const HudEditor* >( context );
		name               = editor->layout_name_text( editor->layout( ) );
	}

	bool HudEditor::share_export( void* context, const std::string& name, std::string& payload, std::string& ) {
		const auto* editor = static_cast< const HudEditor* >( context );
		payload            = write_shared( share_layout( editor->registry( ), editor->layout( ), name ) );

		return true;
	}

	bool HudEditor::share_preview( void* context, const std::string& payload, std::string& name, std::string& summary,
	                               std::string& error ) {
		auto*           editor = static_cast< HudEditor* >( context );
		shared_layout_t shared;

		if( !read_shared( payload, shared, error ) ) {
			error = "This HUD layout can't be read: " + error + ".";
			return false;
		}

		// what Cancel in the panel puts back.
		HudRegistry&      elements = editor->registry( );
		const layout_id_t layout   = editor->layout( );
		editor->m_before.clear( );

		for( std::size_t index = 0; index < elements.count( ); ++index )
			editor->m_before.push_back( { elements.placement( index, layout ), elements.values( index, layout ) } );

		const shared_import_t result = import_layout( elements, layout, shared );
		editor->show_all( );

		name = shared.m_name.empty( ) ? editor->layout_name_text( layout ) : shared.m_name;
		char shown[ 24 ];
		display::format_count( result.m_shown, result.m_placed, shown, sizeof( shown ) );
		summary = std::string{ shown } + " of its elements show in the " + layout_label( layout ) + " layout.";

		if( result.m_unknown > 0 )
			summary += " " + std::to_string( result.m_unknown ) + ( result.m_unknown == 1 ? " element" : " elements" ) +
			           " from mods you don't have are left out.";

		if( result.m_held > 0 )
			summary += " Practice-only elements stay hidden outside the Practice layout.";

		return true;
	}

	bool HudEditor::share_keep( void* context, const std::string& name, std::string& ) {
		auto* editor = static_cast< HudEditor* >( context );
		editor->registry( ).set_name( editor->layout( ), name );

		// Done saves it, Cancel puts back the layout from when the editor opened.
		editor->m_before.clear( );
		return true;
	}

	void HudEditor::share_opening( void* context ) {
		static_cast< HudEditor* >( context )->close_picker( );
	}

	void HudEditor::share_drop( void* context ) {
		auto*             editor   = static_cast< HudEditor* >( context );
		HudRegistry&      elements = editor->registry( );
		const layout_id_t layout   = editor->layout( );

		for( std::size_t index = 0; index < editor->m_before.size( ) && index < elements.count( ); ++index ) {
			elements.set_placement( index, layout, editor->m_before[ index ].m_place );
			elements.set_values( index, layout, editor->m_before[ index ].m_values );
		}

		editor->m_before.clear( );

		if( editor->m_open )
			editor->show_all( );
	}
}
