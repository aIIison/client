#include "row_menu.h"

#include "screen_input.h"
#include "settings_model.h"
#include "text.h"

#include <cstdio>

namespace p2sr::settings {
	namespace {
		const ui_field_t item_fields[]{
		    { "index", ui_value_t::integer, offsetof( row_menu_item_t, m_index ), 0 },
		    { "heading", ui_value_t::toggle, offsetof( row_menu_item_t, m_heading ), 0 },
		    { "checked", ui_value_t::toggle, offsetof( row_menu_item_t, m_checked ), 0 },
		    { "highlighted", ui_value_t::toggle, offsetof( row_menu_item_t, m_highlighted ), 0 },
		    { "label", ui_value_t::text, offsetof( row_menu_item_t, m_label ), sizeof( row_menu_item_t::m_label ) },
		};

		constexpr bind_kind_t kinds[]{ bind_kind_t::toggle, bind_kind_t::hold_on,     bind_kind_t::hold_off,
		                               bind_kind_t::values, bind_kind_t::hold_second, bind_kind_t::hold_first };
		static_assert( sizeof( kinds ) / sizeof( kinds[ 0 ] ) == bind_kind_count );

		// the offer a row needs for a bind of kind.
		std::uint32_t offer_of( bind_kind_t kind ) noexcept {
			return kind == bind_kind_t::toggle ? row_offer::toggle_bind
			       : number_bind( kind )       ? row_offer::value_bind
			                                   : row_offer::hold_binds;
		}

		RowMenu& menu_of( void* context ) {
			return *static_cast< RowMenu* >( context );
		}

		// an event's argument as a whole number at or above 0.
		bool argument_index( const char* const* arguments, std::size_t count, std::size_t& index,
		                     std::size_t position = 0 ) noexcept {
			std::int32_t value{ };
			if( !argument_number( arguments, count, value, position ) || value < 0 )
				return false;

			index = static_cast< std::size_t >( value );
			return true;
		}
	}

	bool RowMenu::bind( Ui& ui, ui_model_t model ) {
		m_ui    = &ui;
		m_model = model;

		bool bound = ui.bind_integer( model, "menu_owner", &m_owner ) &&
		             ui.bind_list( model, "menu_items", item_fields, sizeof( item_fields ) / sizeof( item_fields[ 0 ] ),
		                           m_items.data( ), sizeof( row_menu_item_t ), &m_count );

		const auto event = [ this, &ui, model, &bound ]( const char* name, ui_event_fn_t callback ) {
			bound = bound && ui.bind_event( model, name, callback, this );
		};
		event( "menu_captured", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t key{ };
			std::int32_t button{ -1 };
			std::int32_t wheel{ };
			argument_number( arguments, count, key, 0 );
			argument_number( arguments, count, button, 1 );
			argument_number( arguments, count, wheel, 2 );
			menu_of( context ).captured( key, button, wheel );
		} );
		event( "menu_hover", []( void* context, const char* const* arguments, std::size_t count ) {
			std::size_t index{ };
			if( argument_index( arguments, count, index ) )
				menu_of( context ).hover( index );
		} );
		event( "menu_pick", []( void* context, const char* const* arguments, std::size_t count ) {
			std::size_t index{ };
			if( argument_index( arguments, count, index ) )
				menu_of( context ).pick( index );
		} );

		return bound;
	}

	void RowMenu::add( action_t action, const char* label, condition_t bit, bind_kind_t kind, std::int32_t place ) {
		if( m_count >= max_items )
			return;

		m_entries[ m_count ]  = { action, bit, kind, place };
		row_menu_item_t& item = m_items[ m_count ];
		item                  = { };
		item.m_index          = static_cast< std::int32_t >( m_count );
		item.m_heading        = action == action_t::heading;
		copy_text( item.m_label, label );
		++m_count;
	}

	void RowMenu::fill( ) {
		m_count                       = 0;
		const auto          setting   = static_cast< setting_id_t >( m_owner );
		const std::uint32_t offers    = m_source.m_offers ? m_source.m_offers( m_source.m_context, setting ) : 0;
		const condition_t   condition = m_source.m_condition ? m_source.m_condition( m_source.m_context, setting )
		                                                     : only_in::anywhere;
		if( offers & row_offer::places ) {
			add( action_t::heading, "By place" );
			char        label[ sizeof( row_menu_item_t::m_label ) ];
			std::size_t index = 0;
			for( ; m_source.m_place && index < max_exceptions &&
			       m_source.m_place( m_source.m_context, setting, index, label, sizeof( label ) );
			     ++index )
				add( action_t::place, label, only_in::anywhere, bind_kind_t::toggle,
				     static_cast< std::int32_t >( index ) );
			if( index < max_exceptions )
				add( action_t::add_place, "Add a place\xE2\x80\xA6" );
		}
		if( offers & row_offer::conditions ) {
			add( action_t::heading, "Only in" );
			add( action_t::anywhere, "Anywhere" );
			for( const condition_name_t& name : condition_names )
				add( action_t::condition, name.m_label, name.m_bit );
		}
		if( offers & ( row_offer::toggle_bind | row_offer::hold_binds | row_offer::value_bind ) )
			add_binds( offers );

		for( std::size_t index = 0; index < m_count; ++index ) {
			const entry_t& entry       = m_entries[ index ];
			m_items[ index ].m_checked = ( entry.m_action == action_t::anywhere && condition == only_in::anywhere ) ||
			                             ( entry.m_action == action_t::condition && ( condition & entry.m_bit ) );
		}
	}

	// each kind names the keys it is on, and can be taken off them
	// here as well as on the Controls page.
	void RowMenu::add_binds( std::uint32_t offers ) {
		const auto  setting = static_cast< setting_id_t >( m_owner );
		char        keys[ bind_kind_count ][ 32 ]{ };
		bool        bound[ bind_kind_count ]{ };
		std::size_t bound_count{ };
		char        label[ sizeof( row_menu_item_t::m_label ) ];

		add( action_t::heading, "Bind" );
		for( std::size_t index = 0; index < bind_kind_count; ++index ) {
			const bind_kind_t kind = kinds[ index ];
			if( !( offers & offer_of( kind ) ) )
				continue;

			bound[ index ] = m_source.m_bound && m_source.m_bound( m_source.m_context, setting, kind, keys[ index ],
			                                                       sizeof( keys[ index ] ) );
			bound_count += bound[ index ] ? 1 : 0;
			if( bound[ index ] )
				std::snprintf( label, sizeof( label ), "%s (%s)", bind_kind_label( kind ), keys[ index ] );
			else
				copy_text( label, bind_kind_label( kind ) );
			add( action_t::bind, label, only_in::anywhere, kind );
		}

		for( std::size_t index = 0; m_source.m_unbind && index < bind_kind_count; ++index ) {
			if( !bound[ index ] )
				continue;

			std::snprintf( label, sizeof( label ), "Remove: %s on %s", bind_kind_label( kinds[ index ] ),
			               keys[ index ] );
			add( action_t::unbind, label, only_in::anywhere, kinds[ index ] );
		}
		if( m_source.m_unbind && bound_count > 1 )
			add( action_t::unbind_all, "Remove all binds" );
	}

	bool RowMenu::open( setting_id_t setting ) {
		m_owner = static_cast< std::int32_t >( setting );
		fill( );
		if( m_count == 0 ) {
			m_owner = no_owner;
			publish( );
			return false;
		}

		m_highlighted = step( 0, 1 );
		publish( );
		return true;
	}

	void RowMenu::close( ) {
		if( m_owner == no_owner )
			return;

		m_owner = no_owner;
		publish( );
	}

	void RowMenu::press( setting_id_t setting, std::int32_t button ) {
		if( button == 1 )
			open( setting );
	}

	std::size_t RowMenu::step( std::size_t index, std::int32_t direction ) const noexcept {
		for( std::size_t at = index; at < m_count; at = direction < 0 ? at - 1 : at + 1 ) {
			if( m_entries[ at ].m_action != action_t::heading )
				return at;
			if( direction < 0 && at == 0 )
				break;
		}

		return m_highlighted < m_count ? m_highlighted : index;
	}

	void RowMenu::captured( std::int32_t key, std::int32_t button, std::int32_t wheel ) {
		if( m_owner == no_owner || wheel != 0 )
			return;

		// a press outside the menu closes it, and does nothing else.
		if( button >= 0 ) {
			close( );
			return;
		}

		const std::size_t last = m_count - 1;
		switch( key ) {
		case ui_key::up:
			m_highlighted = m_highlighted > 0 ? step( m_highlighted - 1, -1 ) : m_highlighted;
			break;
		case ui_key::down:
			m_highlighted = m_highlighted < last ? step( m_highlighted + 1, 1 ) : m_highlighted;
			break;
		case ui_key::home:
		case ui_key::page_up:
			m_highlighted = step( 0, 1 );
			break;
		case ui_key::end:
		case ui_key::page_down:
			m_highlighted = step( last, -1 );
			break;
		case ui_key::enter:
		case ui_key::numpad_enter:
		case ui_key::space:
			pick( m_highlighted );
			return;
		case ui_key::escape:
		case ui_key::tab:
		case ui_key::left:
			close( );
			return;
		default:
			return;
		}
		publish( );
	}

	void RowMenu::hover( std::size_t index ) {
		if( m_owner == no_owner || index >= m_count || index == m_highlighted ||
		    m_entries[ index ].m_action == action_t::heading )
			return;

		m_highlighted = index;
		publish( );
	}

	void RowMenu::pick( std::size_t index ) {
		if( m_owner == no_owner || index >= m_count )
			return;

		const auto     setting = static_cast< setting_id_t >( m_owner );
		const entry_t& entry   = m_entries[ index ];
		switch( entry.m_action ) {
		case action_t::heading:
			return;

		// a condition flips and the menu stays, ticked as the row is now.
		case action_t::anywhere:
		case action_t::condition: {
			const condition_t condition = m_source.m_condition ? m_source.m_condition( m_source.m_context, setting )
			                                                   : only_in::anywhere;
			const condition_t next = entry.m_action == action_t::anywhere ? only_in::anywhere : condition ^ entry.m_bit;
			if( m_source.m_set_condition )
				m_source.m_set_condition( m_source.m_context, setting, next );
			m_highlighted = index;
			fill( );
			publish( );
			return;
		}

		// closed first: the place editor opens over the page.
		case action_t::place:
		case action_t::add_place: {
			const std::int32_t place = entry.m_action == action_t::place ? entry.m_place : -1;
			close( );
			if( m_source.m_edit_place )
				m_source.m_edit_place( m_source.m_context, setting, place );
			return;
		}

		// closed first: the bind opens another page.
		case action_t::bind: {
			const bind_kind_t kind = entry.m_kind;
			close( );
			if( m_source.m_bind )
				m_source.m_bind( m_source.m_context, setting, kind );
			return;
		}

		// removed in place: the menu shows the row's remaining binds.
		case action_t::unbind:
		case action_t::unbind_all: {
			const bool all = entry.m_action == action_t::unbind_all;
			for( const bind_kind_t kind : kinds ) {
				if( m_source.m_unbind && ( all || kind == entry.m_kind ) )
					m_source.m_unbind( m_source.m_context, setting, kind );
			}
			fill( );
			m_highlighted = step( 0, 1 );
			publish( );
			return;
		}
		}
	}

	void RowMenu::publish( ) {
		for( std::size_t index = 0; index < m_count; ++index )
			m_items[ index ].m_highlighted = index == m_highlighted;

		if( m_ui && m_model != invalid_model ) {
			m_ui->dirty( m_model, "menu_owner" );
			m_ui->dirty( m_model, "menu_items" );
		}
	}
}
