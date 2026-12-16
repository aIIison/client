#include "hud_editor.h"

#include "display_format.h"
#include "hud_share.h"
#include "number_steps.h"
#include "screen_input.h"
#include "text.h"
#include "ui_scale.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <utility>
#include <vector>

namespace p2sr::hud {
	namespace {
		bool measure_ui( void* context, const char* id, float& width, float& height, float& screen_width, float& screen_height ) {
			return static_cast< Ui* >( context )->hud_element_size( id, width, height, screen_width, screen_height );
		}

		bool same( const editor_item_t& a, const editor_item_t& b ) noexcept {
			return a.m_index == b.m_index && std::strcmp( a.m_label, b.m_label ) == 0 && a.m_left == b.m_left && a.m_top == b.m_top && a.m_width == b.m_width && a.m_height == b.m_height &&
			       a.m_shown == b.m_shown && a.m_selected == b.m_selected && a.m_measured == b.m_measured;
		}

		// a frame's width or height after the UI's measure: a new measure
		// tweens from the size shown, or only puts the end right when the
		// frame goes within half a pixel of it already (resize( ) started it
		// with the element's scale). the same measure again changes nothing,
		// so the old one, until the UI measures the new size, never undoes
		// what resize( ) started.
		void follow( screen_fade_t& size, float& seen, float measured, double now ) noexcept {
			if( measured == seen )
				return;

			seen = measured;
			if( std::fabs( measured - size.m_to ) > 0.5f )
				size.tween( measured, now );
			else
				size.m_to = measured;
		}

		// a text setting's value; empty for none.
		std::string name_text( const Config* config, setting_id_t setting ) {
			const char* text = config && setting != invalid_setting ? config->text( setting ) : nullptr;
			return text ? text : "";
		}

		// a modifier flag from the event's arguments ("1" or "0").
		bool flag( const char* const* arguments, std::size_t count, std::size_t index ) noexcept {
			std::int32_t value{ };
			return argument_number( arguments, count, value, index ) && value != 0;
		}

		// x and y, the event's first two arguments after skip.
		bool point( const char* const* arguments, std::size_t count, float& x, float& y, std::size_t skip = 0 ) noexcept {
			std::int32_t left{ }, top{ };
			if( !argument_number( arguments, count, left, skip ) || !argument_number( arguments, count, top, skip + 1 ) )
				return false;

			x = static_cast< float >( left );
			y = static_cast< float >( top );
			return true;
		}
	}

	float editor_bar_strip( float screen_width, float screen_height ) noexcept {
		const bool wrapped = screen_height > 0.0f && screen_width < editor_bar_wrap_aspect * screen_height;
		return ( wrapped ? editor_bar_wrapped_dp : editor_bar_dp ) * ui_dp_ratio( screen_height );
	}

	bool editor_bar_bottom( const box_t& element, float screen_width, float screen_height ) noexcept {
		return element.m_height > 0.0f && element.m_y < editor_bar_strip( screen_width, screen_height );
	}

	bool editor_bar_bottom( const box_t* boxes, std::size_t count, float screen_width, float screen_height ) noexcept {
		// how much of each strip the boxes cover, in square pixels.
		const float strip = editor_bar_strip( screen_width, screen_height );
		float       top{ }, bottom{ };
		for( std::size_t index = 0; boxes && index < count; ++index ) {
			const box_t& box = boxes[ index ];
			if( !( box.m_width > 0.0f ) || !( box.m_height > 0.0f ) )
				continue;
			const float width = std::max( 0.0f, std::min( box.m_x + box.m_width, screen_width ) - std::max( box.m_x, 0.0f ) );
			top += width * std::max( 0.0f, std::min( box.m_y + box.m_height, strip ) - std::max( box.m_y, 0.0f ) );
			bottom += width * std::max( 0.0f, std::min( box.m_y + box.m_height, screen_height ) - std::max( box.m_y, screen_height - strip ) );
		}
		return top > bottom;
	}

	bool editor_handle_hit( const box_t& box, float x, float y, float size ) noexcept {
		const float right = box.m_x + box.m_width, bottom = box.m_y + box.m_height, half = size * 0.5f;
		return box.m_width > 0.0f && box.m_height > 0.0f && std::fabs( x - right ) <= half && std::fabs( y - bottom ) <= half;
	}

	bool editor_options_left( const box_t& element, float screen_width ) noexcept {
		return element.m_width > 0.0f && element.m_x + element.m_width * 0.5f > screen_width * 0.5f;
	}

	HudEditor::~HudEditor( ) {
		remove( );
	}

	bool HudEditor::install( const sources_t& sources ) {
		if( !sources.m_ui || !sources.m_hud )
			return false;

		remove( );
		m_sources = sources;
		m_items.assign( max_items, editor_item_t{ } );
		m_sizes.assign( max_items, frame_size_t{ } );
		Ui& ui  = *sources.m_ui;
		m_model = ui.create_model( model_name );
		if( m_model == invalid_model )
			return false;

		const ui_field_t item_fields[]{
		    { "index", ui_value_t::integer, offsetof( editor_item_t, m_index ), 0 },
		    { "label", ui_value_t::text, offsetof( editor_item_t, m_label ), sizeof( editor_item_t::m_label ) },
		    { "left", ui_value_t::decimal, offsetof( editor_item_t, m_left ), 0 },
		    { "top", ui_value_t::decimal, offsetof( editor_item_t, m_top ), 0 },
		    { "width", ui_value_t::decimal, offsetof( editor_item_t, m_width ), 0 },
		    { "height", ui_value_t::decimal, offsetof( editor_item_t, m_height ), 0 },
		    { "shown", ui_value_t::toggle, offsetof( editor_item_t, m_shown ), 0 },
		    { "selected", ui_value_t::toggle, offsetof( editor_item_t, m_selected ), 0 },
		    { "measured", ui_value_t::toggle, offsetof( editor_item_t, m_measured ), 0 },
		};
		const ui_field_t option_fields[]{
		    { "index", ui_value_t::integer, offsetof( editor_option_t, m_index ), 0 },
		    { "heading", ui_value_t::text, offsetof( editor_option_t, m_heading ), sizeof( editor_option_t::m_heading ) },
		    { "label", ui_value_t::text, offsetof( editor_option_t, m_label ), sizeof( editor_option_t::m_label ) },
		    { "type", ui_value_t::integer, offsetof( editor_option_t, m_type ), 0 },
		    { "on", ui_value_t::toggle, offsetof( editor_option_t, m_on ), 0 },
		    { "value", ui_value_t::text, offsetof( editor_option_t, m_value ), sizeof( editor_option_t::m_value ) },
		    { "lowest", ui_value_t::toggle, offsetof( editor_option_t, m_lowest ), 0 },
		    { "highest", ui_value_t::toggle, offsetof( editor_option_t, m_highest ), 0 },
		    { "choice", ui_value_t::integer, offsetof( editor_option_t, m_choice ), 0 },
		    { "choice_count", ui_value_t::integer, offsetof( editor_option_t, m_choice_count ), 0 },
		    { "choice_0", ui_value_t::text, offsetof( editor_option_t, m_choice_0 ), sizeof( editor_option_t::m_choice_0 ) },
		    { "choice_1", ui_value_t::text, offsetof( editor_option_t, m_choice_1 ), sizeof( editor_option_t::m_choice_1 ) },
		    { "choice_2", ui_value_t::text, offsetof( editor_option_t, m_choice_2 ), sizeof( editor_option_t::m_choice_2 ) },
		    { "choice_3", ui_value_t::text, offsetof( editor_option_t, m_choice_3 ), sizeof( editor_option_t::m_choice_3 ) },
		    { "focused", ui_value_t::toggle, offsetof( editor_option_t, m_focused ), 0 },
		};
		const ui_field_t picker_fields[]{
		    { "element", ui_value_t::integer, offsetof( picker_row_t, m_element ), 0 },
		    { "heading", ui_value_t::toggle, offsetof( picker_row_t, m_heading ), 0 },
		    { "on", ui_value_t::toggle, offsetof( picker_row_t, m_on ), 0 },
		    { "label", ui_value_t::text, offsetof( picker_row_t, m_label ), sizeof( picker_row_t::m_label ) },
		    { "count", ui_value_t::text, offsetof( picker_row_t, m_count ), sizeof( picker_row_t::m_count ) },
		};
		const ui_field_t guide_fields[]{
		    { "vertical", ui_value_t::toggle, offsetof( editor_guide_t, m_vertical ), 0 },
		    { "position", ui_value_t::decimal, offsetof( editor_guide_t, m_position ), 0 },
		};
		bool bound = ui.bind_list( m_model, "items", item_fields, sizeof( item_fields ) / sizeof( item_fields[ 0 ] ), m_items.data( ), sizeof( editor_item_t ), &m_item_count ) &&
		             ui.bind_list( m_model, "guides", guide_fields, sizeof( guide_fields ) / sizeof( guide_fields[ 0 ] ), m_guides.data( ), sizeof( editor_guide_t ), &m_guide_count ) &&
		             ui.bind_list( m_model, "options", option_fields, sizeof( option_fields ) / sizeof( option_fields[ 0 ] ), m_options.data( ), sizeof( editor_option_t ), &m_option_count ) &&
		             ui.bind_toggle( m_model, "options_shown", &m_options_shown ) && ui.bind_toggle( m_model, "options_left", &m_options_left ) &&
		             ui.bind_integer( m_model, "options_serial", &m_options_serial ) &&
		             ui.bind_toggle( m_model, "has_selection", &m_has_selection ) && ui.bind_toggle( m_model, "bar_bottom", &m_bar_bottom ) &&
		             ui.bind_toggle( m_model, "bar_hidden", &m_bar_hidden ) && ui.bind_toggle( m_model, "bar_passive", &m_bar_passive ) &&
		             ui.bind_integer( m_model, "layout", &m_layout ) && ui.bind_integer( m_model, "active_layout", &m_active_layout ) &&
		             ui.bind_text( m_model, "selected_label", m_selected_label, sizeof( m_selected_label ) ) &&
		             ui.bind_text( m_model, "selected_detail", m_selected_detail, sizeof( m_selected_detail ) ) &&
		             ui.bind_list( m_model, "picker_rows", picker_fields, sizeof( picker_fields ) / sizeof( picker_fields[ 0 ] ), m_picker.rows( ), sizeof( picker_row_t ), m_picker.row_count( ) ) &&
		             ui.bind_toggle( m_model, "picker_shown", &m_picker_shown ) && ui.bind_toggle( m_model, "all_layouts", &m_all_layouts ) &&
		             ui.bind_toggle( m_model, "can_undo", &m_can_undo ) &&
		             ui.bind_toggle( m_model, "picker_scrolls", &m_picker_scrolls ) &&
		             ui.bind_toggle( m_model, "picker_empty", &m_picker_empty ) && ui.bind_decimal( m_model, "picker_thumb_top", &m_picker_thumb_top ) &&
		             ui.bind_decimal( m_model, "picker_thumb_size", &m_picker_thumb_size ) && ui.bind_text( m_model, "picker_query", m_picker_query, sizeof( m_picker_query ) ) &&
		             ui.bind_text( m_model, "picker_total", m_picker_total, sizeof( m_picker_total ) );

		const auto event = [ & ]( const char* name, ui_event_fn_t callback ) {
			bound = bound && ui.bind_event( m_model, name, callback, this );
		};
		event( "press", []( void* context, const char* const* arguments, std::size_t count ) {
			float x{ }, y{ };
			if( point( arguments, count, x, y ) )
				static_cast< HudEditor* >( context )->press( x, y );
		} );
		event( "move", []( void* context, const char* const* arguments, std::size_t count ) {
			float x{ }, y{ };
			if( point( arguments, count, x, y ) )
				static_cast< HudEditor* >( context )->move( x, y, flag( arguments, count, 2 ) );
		} );
		event( "release", []( void* context, const char* const* arguments, std::size_t count ) {
			float x{ }, y{ };
			if( point( arguments, count, x, y ) )
				static_cast< HudEditor* >( context )->release( x, y, flag( arguments, count, 2 ) );
		} );
		event( "key", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t key{ };
			if( argument_number( arguments, count, key ) )
				static_cast< HudEditor* >( context )->key( key, flag( arguments, count, 1 ), flag( arguments, count, 2 ) );
		} );
		event( "undo", []( void* context, const char* const*, std::size_t ) {
			static_cast< HudEditor* >( context )->undo( );
		} );
		event( "remove", []( void* context, const char* const*, std::size_t ) {
			static_cast< HudEditor* >( context )->remove_selected( );
		} );
		// the bar's Add element opens the picker, or closes it; picker('close') is the picker's own Close.
		event( "picker", []( void* context, const char* const* arguments, std::size_t count ) {
			auto* editor = static_cast< HudEditor* >( context );
			if( editor->m_picker_open || ( count > 0 && arguments[ 0 ] && std::strcmp( arguments[ 0 ], "close" ) == 0 ) )
				editor->close_picker( );
			else
				editor->open_picker( );
		} );
		// picker_searching(focused): the picker's search took the focus (1) or lost it (0).
		event( "picker_searching", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t focused{ };
			static_cast< HudEditor* >( context )->searching( argument_number( arguments, count, focused ) && focused != 0 );
		} );
		event( "picker_search", []( void* context, const char* const* arguments, std::size_t count ) {
			static_cast< HudEditor* >( context )->search( count > 0 ? arguments[ 0 ] : "" );
		} );
		// picker_toggle(element): an element row's switch, in the edited layout or, with Edit all layouts, in every one.
		event( "picker_toggle", []( void* context, const char* const* arguments, std::size_t count ) {
			auto*        editor = static_cast< HudEditor* >( context );
			std::int32_t element{ };
			if( argument_number( arguments, count, element ) && element >= 0 )
				editor->set_shown( static_cast< std::size_t >( element ), !editor->registry( ).visible( static_cast< std::size_t >( element ) ) );
		} );
		// the bar's Edit all layouts switch.
		event( "toggle_all_layouts", []( void* context, const char* const*, std::size_t ) {
			auto* editor = static_cast< HudEditor* >( context );
			editor->set_all_layouts( !editor->all_layouts( ) );
		} );
		event( "copy_to_all", []( void* context, const char* const*, std::size_t ) {
			static_cast< HudEditor* >( context )->copy_to_all( );
		} );
		// picker_scroll(wheel): the wheel's notches, down positive; two rows each.
		event( "picker_scroll", []( void* context, const char* const* arguments, std::size_t count ) {
			if( count > 0 && arguments[ 0 ] ) {
				const float notches = std::strtof( arguments[ 0 ], nullptr );
				static_cast< HudEditor* >( context )->scroll_picker( notches > 0.0f ? 2 : notches < 0.0f ? -2
				                                                                                         : 0 );
			}
		} );
		event( "reset", []( void* context, const char* const*, std::size_t ) {
			static_cast< HudEditor* >( context )->reset_selected( );
		} );
		event( "apply_all", []( void* context, const char* const*, std::size_t ) {
			static_cast< HudEditor* >( context )->apply_all( );
		} );
		event( "reset_all", []( void* context, const char* const*, std::size_t ) {
			static_cast< HudEditor* >( context )->reset_all( );
		} );
		// option_focus(index), option_step(index, direction, shift, alt),
		// option_set(index, text) and option_pick(index, choice).
		event( "option_focus", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t option{ };
			if( argument_number( arguments, count, option ) && option >= 0 )
				static_cast< HudEditor* >( context )->focus_option( static_cast< std::size_t >( option ) );
		} );
		event( "option_step", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t option{ };
			if( argument_number( arguments, count, option ) && option >= 0 )
				static_cast< HudEditor* >( context )->step_option( static_cast< std::size_t >( option ), argument_steps( arguments, count, 1 ) );
		} );
		event( "option_set", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t option{ };
			if( argument_number( arguments, count, option ) && option >= 0 && count > 1 )
				static_cast< HudEditor* >( context )->type_option( static_cast< std::size_t >( option ), arguments[ 1 ] );
		} );
		event( "option_pick", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t option{ }, choice{ };
			if( argument_number( arguments, count, option ) && argument_number( arguments, count, choice, 1 ) && option >= 0 )
				static_cast< HudEditor* >( context )->pick_option( static_cast< std::size_t >( option ), choice );
		} );
		event( "pick_layout", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t layout{ };
			if( argument_number( arguments, count, layout ) && layout >= 0 && static_cast< std::size_t >( layout ) < layout_count )
				static_cast< HudEditor* >( context )->pick_layout( static_cast< layout_id_t >( layout ) );
		} );
		event( "toggle_bar", []( void* context, const char* const*, std::size_t ) {
			static_cast< HudEditor* >( context )->toggle_bar( );
		} );
		event( "done", []( void* context, const char* const*, std::size_t ) {
			static_cast< HudEditor* >( context )->done( );
		} );
		event( "cancel", []( void* context, const char* const*, std::size_t ) {
			static_cast< HudEditor* >( context )->cancel( );
		} );

		share::SharePanel::sources_t share_sources{ &ui, m_model, share::kind_t::hud_layout, share_version, sources.m_user_data, nullptr, nullptr, nullptr, { share_name, share_export, share_preview, share_keep, share_drop, share_opening, this } };
		bound = bound && m_share.bind( share_sources );

		// each layout's name, hidden from Settings like the layouts' places.
		for( std::size_t index = 0; sources.m_config && index < layout_count; ++index ) {
			const auto        layout = static_cast< layout_id_t >( index );
			const std::string name   = std::string{ "hud_name." } + layout_name( layout );
			m_name_settings[ index ] = sources.m_config->find( name.c_str( ) );
			if( m_name_settings[ index ] == invalid_setting ) {
				const std::string label  = std::string{ "Layout name (" } + layout_label( layout ) + ")";
				m_name_settings[ index ] = sources.m_config->add( { keep_text( name ), "client", "HUD", keep_text( label ), "The name this HUD layout is shared under. Set in the HUD layout editor.",
				                                                    setting_type_t::text, 0.0, 0.0, 0.0, "" } );
			}
		}

		bound       = bound && ui.add_screen( screen_id, document );
		m_installed = bound;

		return bound;
	}

	void HudEditor::remove( ) {
		// going away, not closing for someone: nothing is called back.
		m_closed = nullptr;
		if( m_open )
			close( false );
		m_share.unbind( );
		for( setting_id_t& setting : m_name_settings )
			setting = invalid_setting;
		if( m_sources.m_ui && m_model != invalid_model )
			m_sources.m_ui->destroy_model( m_model );
		m_model     = invalid_model;
		m_installed = false;
		m_sources   = { };
		m_saved.clear( );
		m_undo.clear( );
		m_slot_of.clear( );
		m_picker.set_entries( { } );
	}

	bool HudEditor::open( closed_fn_t closed, void* context ) {
		if( !m_installed )
			return false;
		if( m_open )
			return true;

		// what Cancel goes back to: every layout. nothing to undo yet.
		HudRegistry& elements = registry( );
		capture( m_saved );
		m_undo.clear( );
		m_can_undo = false;
		for( std::size_t layout = 0; layout < layout_count; ++layout )
			m_saved_names[ layout ] = name_text( m_sources.m_config, m_name_settings[ layout ] );

		m_closed         = closed;
		m_closed_context = context;
		m_selected       = -1;
		m_dragging       = false;
		m_resizing       = false;
		m_guide_count    = 0;
		m_item_count     = 0;
		m_bar_hidden     = false;
		m_picker_open    = false;
		m_searching      = false;
		m_all_layouts    = false;
		m_slot_of.clear( );
		// on the layout in use.
		m_sources.m_hud->set_preview( true );
		m_active_layout = static_cast< std::int32_t >( m_sources.m_hud->layout( ) );
		m_layout        = m_active_layout;
		elements.select( m_sources.m_hud->layout( ), m_sources.m_hud->clock( ), false );

		Ui& ui = *m_sources.m_ui;
		if( !ui.open( screen_id ) && !ui.showing( screen_id ) ) {
			m_sources.m_hud->set_preview( false );
			elements.apply( );
			return false;
		}
		m_open = true;
		// sizes arrive from the UI's next frames and follow any resize, so
		// it measures every frame, but only while open.
		if( m_sources.m_events )
			m_sources.m_events->add_listener< frame_event_t >( &on_frame, this );
		refresh( );
		describe( );
		publish( );

		return true;
	}

	void HudEditor::done( ) {
		if( !m_open )
			return;

		// an import not kept isn't saved.
		m_share.close( );
		if( m_sources.m_config )
			m_sources.m_config->save( );
		close( true );
	}

	void HudEditor::cancel( ) {
		if( !m_open )
			return;

		m_share.close( );
		for( std::size_t layout = 0; m_sources.m_config && layout < layout_count; ++layout ) {
			if( m_name_settings[ layout ] != invalid_setting )
				m_sources.m_config->set_text( m_name_settings[ layout ], m_saved_names[ layout ].c_str( ) );
		}
		restore( m_saved );
		if( m_sources.m_config )
			m_sources.m_config->save( );
		close( false );
	}

	void HudEditor::capture( std::vector< saved_t >& saved ) const {
		const HudRegistry& elements = registry( );
		saved.clear( );
		for( std::size_t index = 0; index < elements.count( ); ++index ) {
			saved_t element{ elements.element( index )->m_id, { }, {} };
			for( std::size_t layout = 0; layout < layout_count; ++layout ) {
				element.m_places[ layout ] = elements.placement( index, static_cast< layout_id_t >( layout ) );
				element.m_values[ layout ] = elements.values( index, static_cast< layout_id_t >( layout ) );
			}
			saved.push_back( element );
		}
	}

	void HudEditor::restore( const std::vector< saved_t >& saved ) {
		HudRegistry& elements = registry( );
		for( const saved_t& element : saved ) {
			for( std::size_t index = 0; index < elements.count( ); ++index ) {
				if( elements.element( index )->m_id != element.m_id )
					continue;

				for( std::size_t layout = 0; layout < layout_count; ++layout ) {
					elements.set_placement( index, static_cast< layout_id_t >( layout ), element.m_places[ layout ] );
					elements.set_values( index, static_cast< layout_id_t >( layout ), element.m_values[ layout ] );
				}
			}
		}
	}

	void HudEditor::keep_undo( ) {
		if( m_undo.size( ) == max_undo )
			m_undo.erase( m_undo.begin( ) );
		m_undo.push_back( { { }, m_selected } );
		capture( m_undo.back( ).m_layouts );
		m_can_undo = true;
	}

	bool HudEditor::undo( ) {
		if( !m_open || m_dragging || m_undo.empty( ) )
			return false;

		const undo_t step = std::move( m_undo.back( ) );
		m_undo.pop_back( );
		m_can_undo = !m_undo.empty( );
		restore( step.m_layouts );
		show_all( );
		select( step.m_selected );
		return true;
	}

	void HudEditor::close( bool saved ) {
		if( m_sources.m_events )
			m_sources.m_events->remove_listener< frame_event_t >( &on_frame, this );
		if( m_installed )
			m_sources.m_ui->close( screen_id );
		m_open        = false;
		m_dragging    = false;
		m_resizing    = false;
		m_picker_open = false;
		m_searching   = false;
		// back to the layout in use.
		m_sources.m_hud->set_preview( false );
		registry( ).apply( );

		const closed_fn_t closed = m_closed;
		m_closed                 = nullptr;
		if( closed )
			closed( m_closed_context, saved );
	}

	void HudEditor::publish( ) {
		if( m_sources.m_ui && m_model != invalid_model )
			m_sources.m_ui->dirty_all( m_model );
	}

	void HudEditor::show_element( std::size_t index ) {
		const HudRegistry& elements = registry( );
		const bool         live     = m_dragging && static_cast< std::int32_t >( index ) == m_selected;
		registry( ).show( index, live ? m_live : elements.layout( index ), elements.visible( index ) );
	}

	std::int32_t HudEditor::slot( std::size_t index ) const noexcept {
		return index < m_slot_of.size( ) ? m_slot_of[ index ] : -1;
	}

	const editor_item_t* HudEditor::item( std::size_t index ) const noexcept {
		const std::int32_t at = slot( index );
		return at >= 0 ? &m_items[ static_cast< std::size_t >( at ) ] : nullptr;
	}

	box_t HudEditor::item_box( std::size_t slot ) const noexcept {
		if( slot >= m_item_count || !m_items[ slot ].m_measured || !m_items[ slot ].m_shown )
			return { };

		const editor_item_t& item = m_items[ slot ];
		return { item.m_left, item.m_top, item.m_width, item.m_height };
	}

	// where the element goes: at the size it tweens to, not the one shown.
	box_t HudEditor::target_box( std::size_t slot ) const noexcept {
		const box_t shown = item_box( slot );
		if( shown.m_width <= 0.0f )
			return shown;

		const std::int32_t index = m_items[ slot ].m_index;
		const layout_t     place = m_dragging && index == m_selected ? m_live : registry( ).layout( static_cast< std::size_t >( index ) );
		return layout_box( place, m_sizes[ slot ].m_width.m_to, m_sizes[ slot ].m_height.m_to, m_screen_width, m_screen_height );
	}

	bool HudEditor::gather( ) {
		const HudRegistry& elements = registry( );
		const std::size_t  count    = elements.count( );
		bool               changed  = false;
		if( count != m_slot_of.size( ) ) {
			m_slot_of.assign( count, -1 );
			m_item_count = 0;
			changed      = true;
		}
		for( std::size_t index = 0; index < count; ++index ) {
			if( m_slot_of[ index ] >= 0 || !elements.visible( index ) )
				continue;
			if( m_item_count == max_items )
				compact( );
			if( m_item_count == max_items )
				break;

			m_slot_of[ index ]              = static_cast< std::int32_t >( m_item_count );
			m_items[ m_item_count ]         = { };
			m_items[ m_item_count ].m_index = static_cast< std::int32_t >( index );
			m_sizes[ m_item_count ]         = { };
			++m_item_count;
			changed = true;
		}

		return changed;
	}

	// only the frames of elements shown stay, in their order.
	void HudEditor::compact( ) {
		std::size_t kept = 0;
		for( std::size_t at = 0; at < m_item_count; ++at ) {
			const auto index = static_cast< std::size_t >( m_items[ at ].m_index );
			if( !registry( ).visible( index ) ) {
				m_slot_of[ index ] = -1;
				continue;
			}

			m_items[ kept ]    = m_items[ at ];
			m_sizes[ kept ]    = m_sizes[ at ];
			m_slot_of[ index ] = static_cast< std::int32_t >( kept );
			++kept;
		}
		m_item_count = kept;
	}

	void HudEditor::refresh( ) {
		const HudRegistry& elements = registry( );
		const double       now      = m_sources.m_hud->clock( );
		bool               changed  = gather( );
		for( std::size_t at = 0; at < m_item_count; ++at ) {
			const auto           index   = static_cast< std::size_t >( m_items[ at ].m_index );
			const hud_element_t* element = elements.element( index );
			editor_item_t        item    = m_items[ at ];
			copy_text( item.m_label, element->m_label );
			item.m_shown    = elements.visible( index );
			item.m_selected = static_cast< std::int32_t >( index ) == m_selected;

			// a hidden element's frame stays where it was while it fades out.
			float width{ }, height{ }, screen_width{ }, screen_height{ };
			if( item.m_shown && ( m_measure ? m_measure( m_measure_context, element->m_id.c_str( ), width, height, screen_width, screen_height )
			                                : measure_ui( m_sources.m_ui, element->m_id.c_str( ), width, height, screen_width, screen_height ) ) ) {
				// the UI measures the element as drawn, scaled by its size
				// option about its anchor, which layout_box keeps in place;
				// so a size between two is the drawn box while the scale
				// tweens. the dragged element and one measured for the
				// first time, or since it came back, take their size at once.
				m_screen_width  = screen_width;
				m_screen_height = screen_height;
				// the resize handle sets the resized frame's box itself.
				if( m_resizing && item.m_selected ) {
					item.m_measured = true;
					if( !same( item, m_items[ at ] ) ) {
						m_items[ at ] = item;
						changed       = true;
					}
					continue;
				}
				const bool     live  = m_dragging && item.m_selected;
				const layout_t place = live ? m_live : elements.layout( index );
				frame_size_t&  size  = m_sizes[ at ];
				if( live || !m_items[ at ].m_measured || !m_items[ at ].m_shown ) {
					size.m_width.settle( width, now );
					size.m_height.settle( height, now );
					size.m_measured_width  = width;
					size.m_measured_height = height;
				}
				follow( size.m_width, size.m_measured_width, width, now );
				follow( size.m_height, size.m_measured_height, height, now );
				const box_t box = layout_box( place, size.m_width.opacity( now ), size.m_height.opacity( now ), screen_width, screen_height );
				item.m_left     = box.m_x;
				item.m_top      = box.m_y;
				item.m_width    = box.m_width;
				item.m_height   = box.m_height;
				item.m_measured = true;
			}
			if( !same( item, m_items[ at ] ) ) {
				m_items[ at ] = item;
				changed       = true;
			}
		}
		if( m_selected >= 0 && !elements.visible( static_cast< std::size_t >( m_selected ) ) )
			select( -1 );

		// the picker marks the layout in use, which a mode change may move.
		const auto active = static_cast< std::int32_t >( m_sources.m_hud->layout( ) );
		changed           = changed || active != m_active_layout;
		m_active_layout   = active;
		if( !changed )
			return;

		describe( );
		publish( );
	}

	void HudEditor::describe( ) {
		const std::int32_t at  = m_selected >= 0 ? slot( static_cast< std::size_t >( m_selected ) ) : -1;
		const bool         any = at >= 0;
		m_has_selection        = any;
		m_picker_shown         = m_picker_open && !m_dragging && !m_bar_hidden;
		if( !any ) {
			// the bar starts on the edge the elements cover less (#875).
			std::array< box_t, max_items > boxes{ };
			for( std::size_t frame = 0; frame < m_item_count; ++frame )
				boxes[ frame ] = item_box( frame );
			m_selected_label[ 0 ]  = '\0';
			m_selected_detail[ 0 ] = '\0';
			m_bar_bottom           = editor_bar_bottom( boxes.data( ), m_item_count, m_screen_width, m_screen_height );
			m_bar_passive          = m_bar_hidden;
			describe_options( );
			return;
		}

		// the anchor it is measured from and how far from it, in pixels.
		const auto           index = static_cast< std::size_t >( m_selected );
		const auto           frame = static_cast< std::size_t >( at );
		const editor_item_t& item  = m_items[ frame ];
		const layout_t       place = m_dragging ? m_live : registry( ).layout( index );
		copy_text( m_selected_label, item.m_label );
		std::snprintf( m_selected_detail, sizeof( m_selected_detail ), "%s \xC2\xB7 %+.0f, %+.0f px%s", anchor_label( place.m_anchor ), place.m_x * m_screen_width,
		               place.m_y * m_screen_height, m_all_layouts ? " \xC2\xB7 all layouts" : "" );

		m_bar_bottom   = editor_bar_bottom( item_box( frame ), m_screen_width, m_screen_height );
		m_bar_passive  = m_dragging || m_bar_hidden;
		m_options_left = editor_options_left( item_box( frame ), m_screen_width );
		describe_options( );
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

			entries.push_back( { element->m_source.empty( ) ? client_source : element->m_source, element->m_label, index, elements.visible( index ) } );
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

	bool HudEditor::set_shown( std::size_t index, bool shown ) {
		if( m_all_layouts )
			return set_shown_all( index, shown );
		if( !m_open || m_dragging || index >= registry( ).count( ) || registry( ).visible( index ) == shown || !registry( ).set_visible( index, shown ) )
			return false;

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

		return true;
	}

	void HudEditor::remove_selected( ) {
		if( m_selected < 0 || m_dragging )
			return;

		keep_undo( );
		if( !set_shown( static_cast< std::size_t >( m_selected ), false ) ) {
			m_undo.pop_back( );
			m_can_undo = !m_undo.empty( );
		}
	}

	bool HudEditor::apply_all( ) {
		if( !m_open || m_dragging || m_selected < 0 || static_cast< std::size_t >( m_selected ) >= registry( ).count( ) )
			return false;

		const auto index = static_cast< std::size_t >( m_selected );
		keep_undo( );
		copy_element( index );
		show_element( index );
		sync_picker( );
		refresh( );
		describe( );
		publish( );
		if( m_sources.m_ui )
			m_sources.m_ui->toast( "Applied to all three layouts", toast_t::success );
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
			if( practice_only && layout != static_cast< std::size_t >( layout_id_t::practice ) )
				target.m_visible = false;
			elements.set_placement( index, static_cast< layout_id_t >( layout ), target );
			elements.set_values( index, static_cast< layout_id_t >( layout ), values );
		}
	}

	bool HudEditor::copy_to_all( ) {
		if( !m_open || m_dragging )
			return false;

		keep_undo( );
		for( std::size_t index = 0; index < registry( ).count( ); ++index )
			copy_element( index );
		show_all( );
		if( m_sources.m_ui )
			m_sources.m_ui->toast( "Copied to all three layouts", toast_t::success );
		return true;
	}

	void HudEditor::set_all_layouts( bool all ) {
		if( all == m_all_layouts )
			return;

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

	void HudEditor::reset_element( std::size_t index ) {
		if( !m_all_layouts ) {
			registry( ).reset( index );
			return;
		}

		for( std::size_t layout = 0; layout < layout_count; ++layout )
			registry( ).reset( index, static_cast< layout_id_t >( layout ) );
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
			if( shown ) {
				target           = source;
				target.m_visible = !practice_only || layout == static_cast< std::size_t >( layout_id_t::practice );
				elements.set_values( index, static_cast< layout_id_t >( layout ), values );
			} else
				target.m_visible = false;
			elements.set_placement( index, static_cast< layout_id_t >( layout ), target );
		}

		show_element( index );
		m_picker.set_on( index, shown );
		describe_picker( );
		refresh( );
		if( shown )
			select( static_cast< std::int32_t >( index ) );
		else if( m_selected == static_cast< std::int32_t >( index ) )
			select( -1 );
		describe( );
		publish( );
		return true;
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
		m_option_count               = std::min( table.count( ), m_options.size( ) );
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
			row.m_choice_count = static_cast< std::int32_t >( info.m_type == option_type_t::choice ? info.m_choice_count : 0 );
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
		const option_t* info = m_selected >= 0 ? registry( ).options( static_cast< std::size_t >( m_selected ) ).at( option ) : nullptr;
		std::int32_t    value{ };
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

	// hiding the bar takes the picker with it.
	void HudEditor::toggle_bar( ) {
		m_bar_hidden  = !m_bar_hidden;
		m_picker_open = m_picker_open && !m_bar_hidden;
		describe( );
		publish( );
	}

	void HudEditor::select( std::int32_t index ) {
		const std::int32_t at = index >= 0 ? slot( static_cast< std::size_t >( index ) ) : -1;
		if( at < 0 || !m_items[ static_cast< std::size_t >( at ) ].m_shown )
			index = -1;
		if( index != m_selected ) {
			++m_options_serial;
			m_focused_option = -1;
		}
		m_selected = index;
		m_dragging = false;
		m_resizing = false;
		for( std::size_t item = 0; item < m_item_count; ++item )
			m_items[ item ].m_selected = index >= 0 && m_items[ item ].m_index == index;
		describe( );
		publish( );
	}

	void HudEditor::press( float x, float y ) {
		// the Share panel is over the stage: the layout holds still under it.
		if( m_share.showing( ) )
			return;

		std::array< box_t, max_items > boxes{ };
		for( std::size_t at = 0; at < m_item_count; ++at )
			boxes[ at ] = item_box( at );

		// the selected element's resize handle, over everything.
		const std::int32_t selected = m_selected >= 0 ? slot( static_cast< std::size_t >( m_selected ) ) : -1;
		if( selected >= 0 && editor_handle_hit( boxes[ static_cast< std::size_t >( selected ) ], x, y, editor_handle_dp * ui_hud_dp_ratio( m_screen_height ) ) ) {
			const box_t& box = boxes[ static_cast< std::size_t >( selected ) ];
			m_dragging       = true;
			m_resizing       = true;
			m_resize_from    = box;
			m_resize_size    = registry( ).values( static_cast< std::size_t >( m_selected ) )[ option_size ];
			m_grab_x         = x - ( box.m_x + box.m_width );
			m_grab_y         = y - ( box.m_y + box.m_height );
			m_live           = registry( ).layout( static_cast< std::size_t >( m_selected ) );
			describe( );
			publish( );
			return;
		}

		const std::int32_t hit = hit_box( boxes.data( ), m_item_count, x, y );
		select( hit >= 0 ? m_items[ static_cast< std::size_t >( hit ) ].m_index : -1 );
		if( hit < 0 )
			return;

		const box_t& box = boxes[ static_cast< std::size_t >( hit ) ];
		m_dragging       = true;
		m_grab_x         = x - box.m_x;
		m_grab_y         = y - box.m_y;
		m_live           = registry( ).layout( static_cast< std::size_t >( m_selected ) );
		// a size still tweening ends: the dragged frame follows the pointer directly.
		refresh( );
	}

	void HudEditor::move( float x, float y, bool free ) {
		if( !m_dragging || m_selected < 0 )
			return;
		if( m_resizing ) {
			resize_move( x, y, free );
			return;
		}

		const auto  index = static_cast< std::size_t >( m_selected );
		const auto  frame = static_cast< std::size_t >( slot( index ) );
		const box_t held  = item_box( frame );
		const box_t moved{ x - m_grab_x, y - m_grab_y, held.m_width, held.m_height };

		std::array< box_t, max_items > others{ };
		std::size_t                    other_count{ };
		for( std::size_t other = 0; other < m_item_count; ++other ) {
			const box_t box = item_box( other );
			if( other != frame && box.m_width > 0.0f )
				others[ other_count++ ] = box;
		}

		const float  margin   = free ? 0.0f : safe_margin_share * m_screen_height;
		const float  distance = free ? 0.0f : snap_distance_share * m_screen_height;
		const snap_t snap     = snap_box( moved, others.data( ), other_count, m_screen_width, m_screen_height, margin, distance );
		m_live                = box_layout( snap.m_box, nearest_anchor( snap.m_box, m_screen_width, m_screen_height ), m_screen_width, m_screen_height );
		registry( ).show( index, m_live, true );

		m_items[ frame ].m_left = snap.m_box.m_x;
		m_items[ frame ].m_top  = snap.m_box.m_y;
		m_guide_count           = snap.m_guide_count;
		for( std::size_t guide = 0; guide < snap.m_guide_count; ++guide )
			m_guides[ guide ] = { snap.m_guides[ guide ].m_vertical, snap.m_guides[ guide ].m_position };
		describe( );
		publish( );
	}

	void HudEditor::release( float x, float y, bool free ) {
		if( !m_dragging || m_selected < 0 )
			return;

		move( x, y, free );
		const auto  index = static_cast< std::size_t >( m_selected );
		const box_t box   = item_box( static_cast< std::size_t >( slot( index ) ) );
		if( m_resizing ) {
			// the size the handle left, saved with the place that keeps its corner.
			const std::int32_t size = nearest_value( *common_options( ), m_resize_size * box.m_width / m_resize_from.m_width );
			if( registry( ).set_value( index, option_size, size ) )
				spread_option( index, option_size );
		}
		m_dragging    = false;
		m_resizing    = false;
		m_guide_count = 0;
		commit( index, box );
	}

	// the resize handle held at x, y: the frame and the element take the
	// size at once, its top-left corner kept; the size option is set on
	// release, so a drag saves once.
	void HudEditor::resize_move( float x, float y, bool free ) {
		const auto index = static_cast< std::size_t >( m_selected );
		const auto frame = static_cast< std::size_t >( slot( index ) );

		std::array< box_t, max_items > others{ };
		std::size_t                    other_count{ };
		for( std::size_t other = 0; other < m_item_count; ++other ) {
			const box_t box = item_box( other );
			if( other != frame && box.m_width > 0.0f )
				others[ other_count++ ] = box;
		}

		// the scale within the size option's range, on its whole percents.
		const option_t&    size_option = *common_options( );
		const float        least       = static_cast< float >( size_option.m_minimum ) / static_cast< float >( m_resize_size );
		const float        most        = static_cast< float >( size_option.m_maximum ) / static_cast< float >( m_resize_size );
		const float        margin      = free ? 0.0f : safe_margin_share * m_screen_height;
		const float        distance    = free ? 0.0f : snap_distance_share * m_screen_height;
		const snap_t       snap        = snap_resize( m_resize_from, x - m_grab_x, y - m_grab_y, least, most, others.data( ), other_count, m_screen_width, m_screen_height, margin, distance );
		const std::int32_t size        = nearest_value( size_option, m_resize_size * snap.m_box.m_width / m_resize_from.m_width );
		const float        scale       = static_cast< float >( size ) / static_cast< float >( m_resize_size );
		const box_t        box{ m_resize_from.m_x, m_resize_from.m_y, m_resize_from.m_width * scale, m_resize_from.m_height * scale };

		// shown at once: the place that keeps the corner, and the scale.
		const option_values_t values = registry( ).values( index );
		m_live                       = box_layout( box, nearest_anchor( box, m_screen_width, m_screen_height ), m_screen_width, m_screen_height );
		registry( ).show( index, m_live, true );
		m_sources.m_ui->set_hud_element_style( registry( ).element( index )->m_id.c_str( ), static_cast< float >( size ) / 100.0f, opacity_of( values ), panel_of( values ) );

		const double now = m_sources.m_hud->clock( );
		m_sizes[ frame ].m_width.settle( box.m_width, now );
		m_sizes[ frame ].m_height.settle( box.m_height, now );
		m_items[ frame ].m_left   = box.m_x;
		m_items[ frame ].m_top    = box.m_y;
		m_items[ frame ].m_width  = box.m_width;
		m_items[ frame ].m_height = box.m_height;
		m_guide_count             = snap.m_guide_count;
		for( std::size_t guide = 0; guide < snap.m_guide_count; ++guide )
			m_guides[ guide ] = { snap.m_guides[ guide ].m_vertical, snap.m_guides[ guide ].m_position };
		describe( );
		publish( );
	}

	void HudEditor::commit( std::size_t index, const box_t& box ) {
		const box_t inside = clamp_box( box, m_screen_width, m_screen_height );
		registry( ).set_layout( index, box_layout( inside, nearest_anchor( inside, m_screen_width, m_screen_height ), m_screen_width, m_screen_height ) );
		spread_place( index );
		show_element( index );
		refresh( );
		describe( );
		publish( );
	}

	// a size option changed from scale_before. the frame tweens to the size
	// the element grows or shrinks to from now, with the element's scale,
	// not once the UI has measured it a few frames later. the element moves
	// back on the screen if the new size would leave it, its anchor kept:
	// before the UI draws the new size, so the scale tweens there and never
	// through a place off the screen.
	void HudEditor::resize( std::size_t index, float scale_before ) {
		const float        scale = scale_of( registry( ).values( index ) );
		const std::int32_t at    = slot( index );
		if( scale == scale_before || at < 0 || item_box( static_cast< std::size_t >( at ) ).m_width <= 0.0f || scale_before <= 0.0f )
			return;

		const double  now  = m_sources.m_hud->clock( );
		const float   grow = scale / scale_before;
		frame_size_t& size = m_sizes[ static_cast< std::size_t >( at ) ];
		size.m_width.tween( size.m_width.m_to * grow, now );
		size.m_height.tween( size.m_height.m_to * grow, now );

		const layout_t place  = registry( ).layout( index );
		const box_t    box    = layout_box( place, size.m_width.m_to, size.m_height.m_to, m_screen_width, m_screen_height );
		const box_t    inside = clamp_box( box, m_screen_width, m_screen_height );
		if( inside.m_x == box.m_x && inside.m_y == box.m_y )
			return;

		registry( ).set_layout( index, box_layout( inside, place.m_anchor, m_screen_width, m_screen_height ) );
		show_element( index );
	}

	void HudEditor::key( std::int32_t key, bool shift, bool control ) {
		// the Share panel's name field takes the keys; Escape closes it.
		if( m_share.key( key ) )
			return;
		// Escape closes the picker first; its search, while it has the
		// focus, takes every other key.
		if( m_picker_open && key == ui_key::escape ) {
			close_picker( );
			return;
		}
		if( m_searching )
			return;
		if( control ) {
			if( key == ui_key::z )
				undo( );
			return;
		}
		if( ui_key::character( key ) == 'h' ) {
			toggle_bar( );
			return;
		}

		const float step = shift ? nudge_step_large : nudge_step;
		float       x{ }, y{ };
		switch( key ) {
		case ui_key::escape:
			cancel( );
			return;
		case ui_key::enter:
			done( );
			return;
		case ui_key::tab: {
			// the next element drawn, round to the first.
			const std::int32_t at = m_selected >= 0 ? slot( static_cast< std::size_t >( m_selected ) ) : -1;
			for( std::size_t step_count = 1; step_count <= m_item_count; ++step_count ) {
				const std::size_t next = ( static_cast< std::size_t >( at + 1 ) + step_count - 1 ) % m_item_count;
				if( m_items[ next ].m_shown ) {
					select( m_items[ next ].m_index );
					break;
				}
			}
			return;
		}
		case ui_key::r:
			reset_selected( );
			return;
		case ui_key::del:
			remove_selected( );
			return;
		case ui_key::left:
			x = -step;
			break;
		case ui_key::right:
			x = step;
			break;
		case ui_key::up:
			y = -step;
			break;
		case ui_key::down:
			y = step;
			break;
		default:
			return;
		}

		const std::int32_t at  = m_selected >= 0 ? slot( static_cast< std::size_t >( m_selected ) ) : -1;
		const box_t        box = at >= 0 ? target_box( static_cast< std::size_t >( at ) ) : box_t{ };
		if( m_dragging || box.m_width <= 0.0f )
			return;

		commit( static_cast< std::size_t >( m_selected ), { box.m_x + x, box.m_y + y, box.m_width, box.m_height } );
	}

	void HudEditor::pick_layout( layout_id_t layout ) {
		if( !m_open || m_dragging || static_cast< std::size_t >( layout ) >= layout_count )
			return;

		m_share.close( );
		m_layout = static_cast< std::int32_t >( layout );
		registry( ).select( layout, m_sources.m_hud->clock( ), true );
		// the practice layout lists the practice-only elements too.
		list_elements( );
		sync_picker( );
		refresh( );
		describe( );
		publish( );
	}

	void HudEditor::reset_selected( ) {
		if( m_selected < 0 || m_dragging )
			return;

		const auto index = static_cast< std::size_t >( m_selected );
		keep_undo( );
		reset_element( index );
		show_element( index );
		sync_picker( );
		refresh( );
		describe( );
		publish( );
	}

	void HudEditor::reset_all( ) {
		if( m_open )
			keep_undo( );
		m_dragging = false;
		m_resizing = false;
		for( std::size_t index = 0; index < registry( ).count( ); ++index )
			reset_element( index );
		show_all( );
	}

	void HudEditor::show_all( ) {
		for( std::size_t index = 0; index < registry( ).count( ); ++index )
			show_element( index );
		sync_picker( );
		refresh( );
		describe( );
		publish( );
	}

	std::string HudEditor::layout_name_text( layout_id_t layout ) const {
		const auto        index = static_cast< std::size_t >( layout );
		const std::string name  = index < layout_count ? name_text( m_sources.m_config, m_name_settings[ index ] ) : std::string{ };
		if( !name.empty( ) || index >= layout_count )
			return name;

		return std::string{ layout_label( layout ) } + " layout";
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

	bool HudEditor::share_preview( void* context, const std::string& payload, std::string& name, std::string& summary, std::string& error ) {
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
			summary += " " + std::to_string( result.m_unknown ) + ( result.m_unknown == 1 ? " element" : " elements" ) + " from mods you don't have are left out.";
		if( result.m_held > 0 )
			summary += " Practice-only elements stay hidden outside the Practice layout.";

		return true;
	}

	bool HudEditor::share_keep( void* context, const std::string& name, std::string& error ) {
		auto*              editor  = static_cast< HudEditor* >( context );
		const auto         index   = static_cast< std::size_t >( editor->layout( ) );
		Config*            config  = editor->m_sources.m_config;
		const setting_id_t setting = index < layout_count ? editor->m_name_settings[ index ] : invalid_setting;
		if( config && setting != invalid_setting && !config->set_text( setting, name.c_str( ) ) ) {
			error = "The name couldn't be kept.";
			return false;
		}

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

	void HudEditor::on_frame( void* context, const frame_event_t& ) {
		static_cast< HudEditor* >( context )->refresh( );
	}
}
