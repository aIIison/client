#include "dropdown.h"

#include "screen_input.h"
#include "text.h"

namespace p2sr {
	namespace {
		const ui_field_t item_fields[]{
		    { "index", ui_value_t::integer, offsetof( dropdown_item_t, m_index ), 0 },
		    { "current", ui_value_t::toggle, offsetof( dropdown_item_t, m_current ), 0 },
		    { "highlighted", ui_value_t::toggle, offsetof( dropdown_item_t, m_highlighted ), 0 },
		    { "label", ui_value_t::text, offsetof( dropdown_item_t, m_label ), sizeof( dropdown_item_t::m_label ) },
		};

		Dropdown& dropdown_of( void* context ) {
			return *static_cast< Dropdown* >( context );
		}

		// an event's argument as an index; false for a missing or negative one.
		bool argument_index( const char* const* arguments, std::size_t count, std::size_t& index,
		                     std::size_t position = 0 ) noexcept {
			std::int32_t value{ };
			if( !argument_number( arguments, count, value, position ) || value < 0 )
				return false;

			index = static_cast< std::size_t >( value );
			return true;
		}
	}

	bool Dropdown::bind( Ui& ui, ui_model_t model, const source_t& source ) {
		m_ui     = &ui;
		m_model  = model;
		m_source = source;

		bool bound = ui.bind_integer( model, "dropdown_owner", &m_owner ) &&
		             ui.bind_list( model, "dropdown_items", item_fields,
		                           sizeof( item_fields ) / sizeof( item_fields[ 0 ] ), m_items.data( ),
		                           sizeof( dropdown_item_t ), &m_item_count ) &&
		             ui.bind_toggle( model, "dropdown_scrolls", &m_scrolls ) &&
		             ui.bind_decimal( model, "dropdown_thumb_top", &m_thumb_top ) &&
		             ui.bind_decimal( model, "dropdown_thumb_size", &m_thumb_size );

		const auto event = [ this, &ui, model, &bound ]( const char* name, ui_event_fn_t callback ) {
			bound = bound && ui.bind_event( model, name, callback, this );
		};

		// a click on a row's button (or Enter and Space on it) opens its list;
		// while it is open, a click on the button is outside the list and closes it.
		event( "dropdown_open", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t owner{ };
			if( argument_number( arguments, count, owner ) )
				dropdown_of( context ).open( owner );
		} );
		event( "dropdown_key", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t owner{ };
			std::int32_t key{ };
			if( argument_number( arguments, count, owner ) && argument_number( arguments, count, key, 1 ) )
				dropdown_of( context ).key( owner, key );
		} );
		event( "dropdown_captured", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t key{ };
			std::int32_t button{ -1 };
			std::int32_t wheel{ };
			argument_number( arguments, count, key, 0 );
			argument_number( arguments, count, button, 1 );
			argument_number( arguments, count, wheel, 2 );
			dropdown_of( context ).captured( key, button, wheel );
		} );
		event( "dropdown_hover", []( void* context, const char* const* arguments, std::size_t count ) {
			std::size_t index{ };
			if( argument_index( arguments, count, index ) )
				dropdown_of( context ).hover( index );
		} );
		event( "dropdown_pick", []( void* context, const char* const* arguments, std::size_t count ) {
			std::size_t index{ };
			if( argument_index( arguments, count, index ) )
				dropdown_of( context ).pick( index );
		} );

		return bound;
	}

	bool Dropdown::add( const char* label, bool current ) noexcept {
		if( m_count >= max_items )
			return false;

		copy_text( m_labels[ m_count ].data( ), m_labels[ m_count ].size( ), label );

		if( current )
			m_current = m_count;

		++m_count;

		return true;
	}

	bool Dropdown::open( std::int32_t owner ) {
		m_owner   = no_owner;
		m_count   = 0;
		m_current = max_items;

		if( owner < 0 || !m_source.m_fill || !m_source.m_fill( m_source.m_context, owner, *this ) || m_count == 0 ) {
			m_count = 0;
			publish( );

			return false;
		}

		// the current value first in view, a few entries down when it can be.
		m_owner       = owner;
		m_highlighted = m_current < m_count ? m_current : 0;
		m_first       = 0;
		scroll_to( m_highlighted > shown_items / 2 ? m_highlighted - shown_items / 2 : 0 );
		publish( );

		return true;
	}

	void Dropdown::close( ) {
		if( m_owner == no_owner )
			return;

		m_owner = no_owner;
		publish( );
	}

	void Dropdown::key( std::int32_t owner, std::int32_t key ) {
		if( ( key != ui_key::left && key != ui_key::right ) || owner < 0 || !m_source.m_step )
			return;

		close( );
		m_source.m_step( m_source.m_context, owner, key == ui_key::left ? -1 : 1 );
	}

	void Dropdown::captured( std::int32_t key, std::int32_t button, std::int32_t wheel ) {
		if( m_owner == no_owner )
			return;

		// a press outside the list closes it, and does nothing else.
		if( button >= 0 ) {
			close( );
			return;
		}

		if( wheel != 0 ) {
			const std::size_t last = m_count > shown_items ? m_count - shown_items : 0;
			scroll_to( wheel < 0 ? ( m_first > 0 ? m_first - 1 : 0 ) : ( m_first < last ? m_first + 1 : last ) );
			publish( );

			return;
		}

		const std::size_t last = m_count - 1;

		switch( key ) {
		case ui_key::up:
			move_to( m_highlighted > 0 ? m_highlighted - 1 : 0 );
			break;
		case ui_key::down:
			move_to( m_highlighted < last ? m_highlighted + 1 : last );
			break;
		case ui_key::page_up:
			move_to( m_highlighted > shown_items ? m_highlighted - shown_items : 0 );
			break;
		case ui_key::page_down:
			move_to( m_highlighted + shown_items < last ? m_highlighted + shown_items : last );
			break;
		case ui_key::home:
			move_to( 0 );
			break;
		case ui_key::end:
			move_to( last );
			break;
		case ui_key::enter:
		case ui_key::numpad_enter:
		case ui_key::space:
			pick( m_highlighted );
			break;
		case ui_key::escape:
		case ui_key::tab:
			close( );
			break;
		default:
			if( const char letter = ui_key::character( key ) )
				move_to( next_starting( letter ) );

			break;
		}
	}

	void Dropdown::hover( std::size_t index ) {
		if( m_owner == no_owner || index >= m_count || index == m_highlighted )
			return;

		m_highlighted = index;
		publish( );
	}

	void Dropdown::pick( std::size_t index ) {
		if( m_owner == no_owner || index >= m_count )
			return;

		// closed first: the pick may rebuild the rows the list sits in.
		const std::int32_t owner = m_owner;
		close( );

		if( m_source.m_pick )
			m_source.m_pick( m_source.m_context, owner, index );
	}

	void Dropdown::move_to( std::size_t index ) {
		m_highlighted = index;

		if( index < m_first )
			scroll_to( index );
		else if( index >= m_first + shown_items )
			scroll_to( index + 1 - shown_items );

		publish( );
	}

	void Dropdown::scroll_to( std::size_t first ) {
		const std::size_t last = m_count > shown_items ? m_count - shown_items : 0;
		m_first                = first < last ? first : last;
	}

	std::size_t Dropdown::next_starting( char letter ) const noexcept {
		for( std::size_t step = 1; step <= m_count; ++step ) {
			const std::size_t index = ( m_highlighted + step ) % m_count;
			if( lowercase( m_labels[ index ].front( ) ) == letter )
				return index;
		}

		return m_highlighted;
	}

	void Dropdown::publish( ) {
		// a closed list keeps the entries it showed while it fades out.
		if( m_owner != no_owner ) {
			m_item_count = 0;
			for( std::size_t index = m_first; index < m_count && m_item_count < shown_items; ++index ) {
				dropdown_item_t& item = m_items[ m_item_count++ ];
				item.m_index          = static_cast< std::int32_t >( index );
				item.m_current        = index == m_current;
				item.m_highlighted    = index == m_highlighted;
				copy_text( item.m_label, m_labels[ index ].data( ) );
			}
		}

		// the scrollbar: where the shown entries sit in the whole list.
		m_scrolls    = m_count > shown_items;
		m_thumb_size = m_scrolls ? 100.0f * static_cast< float >( shown_items ) / static_cast< float >( m_count )
		                         : 100.0f;
		m_thumb_top  = m_scrolls ? 100.0f * static_cast< float >( m_first ) / static_cast< float >( m_count ) : 0.0f;

		if( m_ui && m_model != invalid_model ) {
			m_ui->dirty( m_model, "dropdown_owner" );
			m_ui->dirty( m_model, "dropdown_items" );
			m_ui->dirty( m_model, "dropdown_scrolls" );
			m_ui->dirty( m_model, "dropdown_thumb_top" );
			m_ui->dirty( m_model, "dropdown_thumb_size" );
		}
	}
}
