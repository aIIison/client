#include "hud_element.h"

#include "callback.h"
#include "report.h"

#include <algorithm>
#include <cmath>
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

	HudElementBase::HudElementBase( const char* id, const char* label )
	    : Component( id, stage_t::hud ), m_state_name( std::string{ "hud_" } + id ), m_model_name( id ) {
		m_element.m_id       = id;
		m_element.m_document = std::string{ "screens/hud/" } + id + ".rml";
		m_element.m_label    = label;

		after< Hud >( );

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

	void HudElementBase::shared_with_mods( const char* model ) {
		m_model_name   = model;
		m_mods_read_it = true;
	}

	void HudElementBase::option( const option_t& option, std::int32_t& value ) {
		value = option.m_default;

		m_options.push_back( option );
		m_option_values.push_back( &value );
		this->value( ( std::string{ "option_" } + option.m_id ).c_str( ), value );
		m_values.back( ).m_option = true;
	}

	void HudElementBase::option( const option_t& option ) {
		this->option( option, m_own_values.emplace_back( ) );
	}

	void HudElementBase::value( const char* name, bool& value ) {
		m_values.push_back( { name, ui_value_t::toggle, &value, sizeof( value ) } );
	}

	void HudElementBase::value( const char* name, std::int32_t& value ) {
		m_values.push_back( { name, ui_value_t::integer, &value, sizeof( value ) } );
	}

	void HudElementBase::value( const char* name, float& value ) {
		m_values.push_back( { name, ui_value_t::decimal, &value, sizeof( value ) } );
	}

	void HudElementBase::number( const char* name, std::int32_t& value ) {
		this->value( name, value );
		fitted( name, { &value, nullptr, 1 } );
	}

	void HudElementBase::fitted( const char* name, const number_t& number ) {
		number_t& added = m_numbers.emplace_back( number );
		value( ( std::string{ name } + "_width" ).c_str( ), added.m_width );
		value( ( std::string{ name } + "_lead" ).c_str( ), added.m_lead );
	}

	// -- joining the HUD --

	void HudElementBase::install( ) {
		// without a HUD there is nothing to join, and its row says why.
		Hud& hud = get< Hud >( );

		if( !hud.works( ) )
			return;

		if( !join( ui( ), hud ) )
			fail( "the UI refused its document or its values" );
	}

	bool HudElementBase::join( Ui& ui, Hud& hud ) {
		remove( );
		m_joined_ui = &ui;
		m_hud       = &hud;

		// its document reads the values as it loads, the numbers with their widths.
		m_fresh = true;
		fit_numbers( 0.0 );
		m_model = ui.create_model( m_model_name.c_str( ) );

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
			bound = bind( ui, value ) && bound;

			value.m_place = place;
			place += value.m_size;
		}

		// what the document starts with.
		m_pushed.resize( place );

		for( const value_t& value : m_values )
			std::memcpy( &m_pushed[ value.m_place ], value.m_data, value.m_size );

		return bound;
	}

	bool HudElementBase::bind( Ui& ui, value_t& value ) {
		const char* const name = value.m_name.c_str( );

		if( value.m_rows ) {
			value.m_pushed_rows = *value.m_rows;
			return ui.bind_list( m_model, name, value.m_fields.data( ), value.m_fields.size( ), value.m_data,
			                     value.m_row_size, value.m_rows );
		}

		if( value.m_type == ui_value_t::toggle )
			return ui.bind_toggle( m_model, name, static_cast< bool* >( value.m_data ) );

		if( value.m_type == ui_value_t::integer )
			return ui.bind_integer( m_model, name, static_cast< std::int32_t* >( value.m_data ) );

		if( value.m_type == ui_value_t::decimal )
			return ui.bind_decimal( m_model, name, static_cast< float* >( value.m_data ) );

		return ui.bind_text( m_model, name, static_cast< char* >( value.m_data ), value.m_size );
	}

	void HudElementBase::remove( ) {
		if( m_live )
			goes_off( );

		if( m_hud )
			m_hud->leave( *this, m_element.m_id.c_str( ) );

		// its document went before the model it reads.
		if( m_model != invalid_model )
			m_joined_ui->destroy_model( m_model );

		m_model     = invalid_model;
		m_hud       = nullptr;
		m_joined_ui = nullptr;
		m_live      = false;
		m_held      = false;
	}

	// -- a frame --

	void HudElementBase::frame( const hud_frame_t& frame ) {
		hold( held( frame ) );

		// a push to a hidden document makes it lay out again, so it costs nothing until it shows.
		const bool was_live = m_live;
		m_live              = shown( frame );

		if( !m_live ) {
			if( was_live )
				goes_off( );

			return;
		}

		if( !was_live )
			comes_on( );

		m_fresh        = m_fresh || !was_live || frame.m_editing != m_editing;
		m_editing      = frame.m_editing;
		m_player_known = frame.m_player.m_known;
		update( frame );

		fit_numbers( frame.m_clock );
		push_changes( );
		m_fresh = false;
	}

	void HudElementBase::hold( bool held ) {
		if( held == m_held )
			return;

		m_held = held;
		m_hud->registry( ).hold( m_element.m_id.c_str( ), held );
	}

	bool HudElementBase::shown( const hud_frame_t& frame ) {
		if( !frame.m_shown )
			return false;

		const HudRegistry&         registry = m_hud->registry( );
		const hud_element_t* const here     = registry.element( m_index );

		// a mod's elements come and go, so it may have moved.
		if( !here || here->m_apply_context != this )
			m_index = registry.find( m_element.m_id.c_str( ) );

		if( registry.visible( m_index ) && ( !m_held || frame.m_editing ) )
			return true;

		return read_elsewhere( ) || ( m_mods_read_it && registry.shows_mods( ) );
	}

	std::size_t HudElementBase::length( const number_t& number ) const noexcept {
		if( number.m_text )
			return std::max( text_length( number.m_text ), number.m_least );

		return m_player_known ? digit_count( *number.m_value ) : 1;
	}

	void HudElementBase::fit_numbers( double now ) {
		for( number_t& number : m_numbers ) {
			const auto characters = static_cast< std::int32_t >( length( number ) );

			if( m_fresh )
				number.m_tween.settle( static_cast< float >( characters ), now );
			else if( characters != number.m_width )
				number.m_tween.tween( static_cast< float >( characters ), now );

			// each new room lays the panel out again, so there is one for about every pixel, however high the frame
			// rate.
			constexpr float steps_per_character{ 16.0f };
			const float     room = number.m_tween.opacity( now ) - static_cast< float >( characters );
			number.m_width       = characters;
			number.m_lead        = std::round( room * steps_per_character ) / steps_per_character;
		}
	}

	void HudElementBase::push_changes( ) {
		for( value_t& value : m_values ) {
			if( value.m_option && !m_fresh )
				continue;

			std::uint8_t* const pushed = &m_pushed[ value.m_place ];
			const std::size_t   used   = value.used( );
			const std::size_t   rows   = value.m_rows ? *value.m_rows : 0;

			if( rows == value.m_pushed_rows && std::memcmp( pushed, value.m_data, used ) == 0 )
				continue;

			std::memcpy( pushed, value.m_data, used );
			value.m_pushed_rows = rows;
			m_joined_ui->dirty( m_model, value.m_name.c_str( ) );
			++m_pushes;
		}
	}

	// the registry's: its options in the layout shown. the common ones reach the document by themselves.
	void HudElementBase::take_options( const char*, const option_values_t& values ) {
		for( std::size_t option = 0; option < m_option_values.size( ); ++option ) {
			const std::int32_t value = values[ common_option_count + option ];

			m_fresh                    = m_fresh || *m_option_values[ option ] != value;
			*m_option_values[ option ] = value;
		}
	}

	void HudElementBase::report( Report& report ) const {
		// where the player can see it, and not only because something else reads it.
		const bool shows = m_live && in_layout( ) && !m_held;
		report.state( m_state_name.c_str( ), shows ? "shown" : "hidden" );

		if( !shows )
			return;

		// what it shows, but not how that looks.
		for( std::size_t index = 0; index < m_options.size( ); ++index ) {
			const option_t&    option = m_options[ index ];
			const std::int32_t value  = *m_option_values[ index ];

			if( option.m_group && std::strcmp( option.m_group, look_group ) == 0 )
				continue;

			if( option.m_type == option_type_t::toggle )
				report.value( option.m_id, value != 0 );
			else if( option.m_type == option_type_t::choice )
				report.value( option.m_id, option.m_choices[ value ].m_id );
			else
				report.value( option.m_id, value );
		}
	}
}
