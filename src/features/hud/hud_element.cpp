#include "hud_element.h"

#include "callback.h"
#include "client.h"
#include "client/hud_part.h"

#include <cstring>

namespace p2sr::hud {
	namespace {
		// the characters a whole number shows: its digits and a sign.
		std::size_t digit_count( std::int32_t value ) noexcept {
			std::size_t   count    = value < 0 ? 2 : 1;
			std::uint32_t quotient = value < 0 ? 0u - static_cast< std::uint32_t >( value )
			                                   : static_cast< std::uint32_t >( value );

			while( quotient >= 10 ) {
				quotient /= 10;
				++count;
			}

			return count;
		}
	}

	HudElementBase::HudElementBase( const char* id, const char* label ) : Component( id, stage_t::hud ) {
		m_element.m_id       = id;
		m_element.m_document = std::string{ "screens/hud/" } + id + ".rml";
		m_element.m_label    = label;

		value( "player_known", m_player_known );
	}

	HudElementBase::~HudElementBase( ) {
		remove( );
	}

	// -- what its constructor says --

	void HudElementBase::place( anchor_t anchor, float x, float y ) noexcept {
		m_element.m_anchor = anchor;
		m_element.m_x      = x;
		m_element.m_y      = y;
	}

	void HudElementBase::placed_before( float x, float y ) noexcept {
		m_placed_before = { anchor_t::top_left, x, y };
	}

	void HudElementBase::option( const option_t& option, std::int32_t& value ) {
		value = option.m_default;

		m_options.push_back( option );
		m_option_values.push_back( &value );
		this->value( option.m_id, value );
	}

	void HudElementBase::value( const char* name, bool& value ) {
		m_values.push_back( { name, ui_value_t::toggle, &value, sizeof( value ) } );
	}

	void HudElementBase::value( const char* name, std::int32_t& value ) {
		m_values.push_back( { name, ui_value_t::integer, &value, sizeof( value ) } );
	}

	void HudElementBase::number( const char* name, std::int32_t& value ) {
		number_t& number = m_numbers.emplace_back( number_t{ &value } );

		this->value( name, value );
		this->value( ( std::string{ name } + "_width" ).c_str( ), number.m_fit.m_width );
	}

	// -- joining the HUD --

	void HudElementBase::install( ) {
		if( !join( ui( ), client( ).hud( ).m_hud ) )
			fail( "the UI refused its document or its values" );
	}

	bool HudElementBase::join( Ui& ui, Hud& hud ) {
		remove( );
		m_joined_ui = &ui;
		m_hud       = &hud;

		// its document reads the values as it loads.
		m_model = ui.create_model( m_element.m_id.c_str( ) );

		if( m_model == invalid_model || !bind( ui ) )
			return false;

		m_element.m_options       = m_options.data( );
		m_element.m_option_count  = m_options.size( );
		m_element.m_apply         = member_callback< &HudElementBase::take_options >;
		m_element.m_apply_context = this;

		return hud.join( *this, m_element, m_placed_before );
	}

	bool HudElementBase::bind( Ui& ui ) {
		bool        bound = true;
		std::size_t place = 0;

		for( value_t& value : m_values ) {
			const char* const name = value.m_name.c_str( );

			if( value.m_type == ui_value_t::toggle )
				bound = ui.bind_toggle( m_model, name, static_cast< bool* >( value.m_data ) ) && bound;
			else if( value.m_type == ui_value_t::integer )
				bound = ui.bind_integer( m_model, name, static_cast< std::int32_t* >( value.m_data ) ) && bound;
			else
				bound = ui.bind_text( m_model, name, static_cast< char* >( value.m_data ), value.m_size ) && bound;

			value.m_place = place;
			place += value.m_size;
		}

		// what the document starts with.
		m_pushed.resize( place );

		for( const value_t& value : m_values )
			std::memcpy( &m_pushed[ value.m_place ], value.m_data, value.m_size );

		return bound;
	}

	void HudElementBase::remove( ) {
		if( m_hud )
			m_hud->leave( *this, m_element.m_id.c_str( ) );

		// its document went before the model it reads.
		if( m_model != invalid_model )
			m_joined_ui->destroy_model( m_model );

		m_model     = invalid_model;
		m_hud       = nullptr;
		m_joined_ui = nullptr;
		m_live      = false;
	}

	// -- a frame --

	bool HudElementBase::shown( ) {
		const HudRegistry&         registry = m_hud->registry( );
		const hud_element_t* const here     = registry.element( m_index );

		// a mod's elements come and go, so it may have moved.
		if( !here || here->m_id != m_element.m_id )
			m_index = registry.find( m_element.m_id.c_str( ) );

		return registry.visible( m_index );
	}

	void HudElementBase::frame( const hud_frame_t& frame ) {
		// a push to a hidden document makes it lay out again, so it costs nothing until it shows.
		const bool came_on = !m_live;
		m_live             = shown( );

		if( !m_live )
			return;

		m_player_known = frame.m_player.m_known;
		update( frame );

		fit_numbers( frame.m_clock, came_on );
		push_changes( );
	}

	void HudElementBase::fit_numbers( double now, bool at_once ) {
		for( number_t& number : m_numbers ) {
			const std::size_t length = m_player_known ? digit_count( *number.m_value ) : 1;

			if( at_once || static_cast< std::int32_t >( length ) != number.m_fit.m_length )
				fit_length( number.m_fit, length, now, at_once );

			settle_fit( number.m_fit, now );
		}
	}

	void HudElementBase::push_changes( ) {
		for( const value_t& value : m_values ) {
			std::uint8_t* const pushed = &m_pushed[ value.m_place ];

			if( std::memcmp( pushed, value.m_data, value.m_size ) == 0 )
				continue;

			std::memcpy( pushed, value.m_data, value.m_size );
			m_joined_ui->dirty( m_model, value.m_name.c_str( ) );
			++m_pushes;
		}
	}

	// the registry's: its options in the layout shown. the common ones reach the document by themselves.
	void HudElementBase::take_options( const char*, const option_values_t& values ) {
		for( std::size_t option = 0; option < m_option_values.size( ); ++option )
			*m_option_values[ option ] = values[ common_option_count + option ];
	}
}
