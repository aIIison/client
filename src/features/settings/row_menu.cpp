#include "row_menu.h"

#include "screen_input.h"
#include "settings_model.h"
#include "text.h"
#include "ui_bind.h"

#include <cstdio>
#include <cstring>

// a row's menu: its entries, the keys and clicks that work it, and what an entry does.
namespace p2sr::settings {
	namespace {
		const ui_field_t item_fields[]{
		    { "index", ui_value_t::integer, offsetof( row_menu_item_t, m_index ), 0 },
		    { "heading", ui_value_t::toggle, offsetof( row_menu_item_t, m_heading ), 0 },
		    { "checked", ui_value_t::toggle, offsetof( row_menu_item_t, m_checked ), 0 },
		    { "highlighted", ui_value_t::toggle, offsetof( row_menu_item_t, m_highlighted ), 0 },
		    { "label", ui_value_t::text, offsetof( row_menu_item_t, m_label ), sizeof( row_menu_item_t::m_label ) },
		};

		constexpr bind_kind_t kinds[]{ bind_kind_t::toggle, bind_kind_t::hold_on, bind_kind_t::hold_off,
		                               bind_kind_t::values, bind_kind_t::hold_second, bind_kind_t::hold_first };
		static_assert( sizeof( kinds ) / sizeof( kinds[ 0 ] ) == bind_kind_count );

		// the offer a row needs for a bind of kind.
		std::uint32_t offer_of( bind_kind_t kind ) noexcept {
			if( kind == bind_kind_t::toggle )
				return row_offer::toggle_bind;

			return number_bind( kind ) ? row_offer::value_bind : row_offer::hold_binds;
		}
	}

	// -- the entries --

	bool RowMenu::bind( Ui& ui, ui_model_t model ) {
		m_ui    = &ui;
		m_model = model;

		model_binder_t bind{ ui, model, this };
		bind.value( "menu_owner", m_owner );
		bind.value( "menu_x", m_x );
		bind.list( "menu_items", item_fields, m_items.data( ), m_count );
		bind.event< &RowMenu::captured >( "menu_captured" );
		bind.event< &RowMenu::hover >( "menu_hover" );
		bind.event< &RowMenu::pick >( "menu_pick" );
		bind.event< &RowMenu::faded >( "menu_faded" );

		return bind.m_bound;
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
		m_count = 0;

		// the parts the row offers.
		const auto          setting = static_cast< setting_id_t >( m_owner );
		const std::uint32_t offers  = m_source.m_offers ? m_source.m_offers( m_source.m_context, setting ) : 0;
		const condition_t   now     = condition( );
		if( offers & row_offer::add_favourite )
			add( action_t::favourite, "Add to favourites" );
		if( offers & row_offer::remove_favourite )
			add( action_t::favourite, "Remove from favourites" );
		if( offers & row_offer::places )
			add_places( );
		if( offers & row_offer::conditions )
			add_conditions( );
		if( offers & ( row_offer::toggle_bind | row_offer::hold_binds | row_offer::value_bind ) )
			add_binds( offers );

		for( std::size_t index = 0; index < m_count; ++index )
			m_items[ index ].m_checked = checked( m_entries[ index ], now );
	}

	condition_t RowMenu::condition( ) const {
		if( !m_source.m_condition )
			return only_in::anywhere;

		return m_source.m_condition( m_source.m_context, static_cast< setting_id_t >( m_owner ) );
	}

	// a condition the row has is ticked, and Anywhere without any.
	bool RowMenu::checked( const entry_t& entry, condition_t condition ) const noexcept {
		if( entry.m_action == action_t::anywhere )
			return condition == only_in::anywhere;

		return entry.m_action == action_t::condition && ( condition & entry.m_bit ) != 0;
	}

	// the places the row has values for, then a new one while there is room.
	void RowMenu::add_places( ) {
		add( action_t::heading, "By place" );

		const auto  setting = static_cast< setting_id_t >( m_owner );
		std::size_t count   = 0;
		char        label[ sizeof( row_menu_item_t::m_label ) ];
		while( m_source.m_place && count < max_exceptions &&
		       m_source.m_place( m_source.m_context, setting, count, label, sizeof( label ) ) ) {
			const auto place = static_cast< std::int32_t >( count );
			add( action_t::place, label, only_in::anywhere, bind_kind_t::toggle, place );
			++count;
		}

		if( count < max_exceptions )
			add( action_t::add_place, "Add a place\xE2\x80\xA6" );
	}

	void RowMenu::add_conditions( ) {
		add( action_t::heading, "Only in" );
		add( action_t::anywhere, "Anywhere" );

		for( const condition_name_t& name : condition_names )
			add( action_t::condition, name.m_label, name.m_bit );
	}

	// each kind names the keys it is on, and can be taken off them here as well as on the Keys & mouse
	// page.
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

			// on a key already?
			char( &key )[ 32 ] = keys[ index ];
			bound[ index ]     = m_source.m_bound &&
			                 m_source.m_bound( m_source.m_context, setting, kind, key, sizeof( key ) );
			if( bound[ index ] ) {
				std::snprintf( label, sizeof( label ), "%s (%s)", bind_kind_label( kind ), key );
				++bound_count;
			}
			else
				copy_text( label, bind_kind_label( kind ) );

			add( action_t::bind, label, only_in::anywhere, kind );
		}

		if( !m_source.m_unbind )
			return;

		// each one it is on can go, and all of them at once.
		for( std::size_t index = 0; index < bind_kind_count; ++index ) {
			if( !bound[ index ] )
				continue;

			const char* kind = bind_kind_label( kinds[ index ] );
			std::snprintf( label, sizeof( label ), "Remove: %s on %s", kind, keys[ index ] );
			add( action_t::unbind, label, only_in::anywhere, kinds[ index ] );
		}

		if( bound_count > 1 )
			add( action_t::unbind_all, "Remove all binds" );
	}

	// -- opening and closing --

	bool RowMenu::open( setting_id_t setting, float x ) {
		m_next  = no_owner;
		m_owner = static_cast< std::int32_t >( setting );
		m_x     = x;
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
		m_next = no_owner;
		if( m_owner == no_owner )
			return;

		m_owner = no_owner;
		publish( );
	}

	void RowMenu::press( setting_id_t setting, std::int32_t button, float x ) {
		if( button != ui_mouse::right )
			return;

		if( !showing( ) ) {
			open( setting, x );
			return;
		}

		// every row's list shows the same entries, so the open one fades out with its own before they change.
		const auto row   = static_cast< std::int32_t >( setting );
		const bool moves = row != m_owner;
		close( );

		if( moves ) {
			m_next   = row;
			m_next_x = x;
		}
	}

	void RowMenu::faded( const char* property ) {
		if( m_next != no_owner && std::strcmp( property, "display" ) == 0 )
			open( static_cast< setting_id_t >( m_next ), m_next_x );
	}

	// -- the keys --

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

		// a press outside the menu closes it. a right press on a row was that row's first (press).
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

	// -- picking an entry --

	void RowMenu::hover( std::size_t index ) {
		if( m_owner == no_owner || index >= m_count || index == m_highlighted )
			return;

		if( m_entries[ index ].m_action == action_t::heading )
			return;

		m_highlighted = index;
		publish( );
	}

	void RowMenu::pick( std::size_t index ) {
		if( m_owner == no_owner || index >= m_count )
			return;

		const entry_t entry = m_entries[ index ];
		switch( entry.m_action ) {
		case action_t::heading:
			return;

		case action_t::favourite:
			turn_favourite( );
			return;

		case action_t::anywhere:
			set_condition( only_in::anywhere, index );
			return;

		case action_t::condition:
			set_condition( condition( ) ^ entry.m_bit, index );
			return;

		case action_t::place:
			edit_place( entry.m_place );
			return;

		case action_t::add_place:
			edit_place( -1 );
			return;

		case action_t::bind:
			bind_key( entry.m_kind );
			return;

		case action_t::unbind:
			unbind( &entry.m_kind );
			return;

		case action_t::unbind_all:
			unbind( nullptr );
			return;
		}
	}

	void RowMenu::turn_favourite( ) {
		const auto setting = static_cast< setting_id_t >( m_owner );
		close( );

		if( m_source.m_favourite )
			m_source.m_favourite( m_source.m_context, setting );
	}

	// a condition flips and the menu stays, ticked as the row is now.
	void RowMenu::set_condition( condition_t condition, std::size_t index ) {
		if( m_source.m_set_condition )
			m_source.m_set_condition( m_source.m_context, static_cast< setting_id_t >( m_owner ), condition );

		m_highlighted = index;
		fill( );
		publish( );
	}

	// closed first: the place editor opens over the page.
	void RowMenu::edit_place( std::int32_t place ) {
		const auto setting = static_cast< setting_id_t >( m_owner );
		close( );

		if( m_source.m_edit_place )
			m_source.m_edit_place( m_source.m_context, setting, place );
	}

	// closed first: the bind opens another page.
	void RowMenu::bind_key( bind_kind_t kind ) {
		const auto setting = static_cast< setting_id_t >( m_owner );
		close( );

		if( m_source.m_bind )
			m_source.m_bind( m_source.m_context, setting, kind );
	}

	// removed in place (null: every kind): the menu shows the row's remaining binds.
	void RowMenu::unbind( const bind_kind_t* kind ) {
		const auto setting = static_cast< setting_id_t >( m_owner );
		for( const bind_kind_t each : kinds ) {
			if( m_source.m_unbind && ( !kind || each == *kind ) )
				m_source.m_unbind( m_source.m_context, setting, each );
		}

		fill( );
		m_highlighted = step( 0, 1 );
		publish( );
	}

	void RowMenu::publish( ) {
		for( std::size_t index = 0; index < m_count; ++index )
			m_items[ index ].m_highlighted = index == m_highlighted;

		if( m_ui && m_model != invalid_model ) {
			m_ui->dirty( m_model, "menu_owner" );
			m_ui->dirty( m_model, "menu_x" );
			m_ui->dirty( m_model, "menu_items" );
		}
	}
}
