#include "hud_inputs.h"

#include "find_or_add.h"

namespace p2sr::hud {
	namespace {
		// the least time a press stays lit.
		constexpr const char* hold_id{ "hold" };
		constexpr option_t    hold_option{ hold_id, "Shortest press shown", option_type_t::number, default_input_hold_ms,
                                        0, 1000, 10, nullptr,
                                        0, "ms", nullptr };

		// what the document calls each key, and the game's button it shows.
		struct key_t {
			const char*   m_name;
			std::uint32_t m_button;
		};

		constexpr key_t shown_keys[]{
		    { "key_forward", sdk::IN_FORWARD },
		    { "key_left", sdk::IN_MOVELEFT },
		    { "key_back", sdk::IN_BACK },
		    { "key_right", sdk::IN_MOVERIGHT },
		    { "key_jump", sdk::IN_JUMP },
		    { "key_duck", sdk::IN_DUCK },
		    { "key_primary", sdk::IN_ATTACK },
		    { "key_secondary", sdk::IN_ATTACK2 },
		    { "key_use", sdk::IN_USE },
		};
		static_assert( sizeof( shown_keys ) / sizeof( shown_keys[ 0 ] ) == key_count, "a button for each key" );
		static_assert( shown_keys[ key_jump ].m_button == sdk::IN_JUMP && shown_keys[ key_use ].m_button == sdk::IN_USE,
		               "key_jump and key_use are those keys" );

		// Settings had one hold for every layout before: a value the player set there moves into each layout that has
		// the option's default.
		void move_hold( Config& config, HudRegistry& registry ) {
			setting_info_t before{ };
			before.m_name        = "hud_inputs_hold";
			before.m_owner       = "client";
			before.m_section     = "HUD";
			before.m_label       = "Inputs: shortest press shown";
			before.m_description = "Moved to the Inputs element's options in the HUD editor.";
			before.m_type        = setting_type_t::integer;
			before.m_default     = default_input_hold_ms;
			before.m_maximum     = 1000.0;

			// was it ever changed?
			const setting_id_t old = find_or_add_old( config, before );
			if( old == invalid_setting || config.integer( old ) == default_input_hold_ms )
				return;

			const std::size_t  inputs = registry.find( "inputs" );
			const std::size_t  hold   = registry.options( inputs ).find( hold_id );
			const std::int32_t value  = nearest_value( hold_option, config.integer( old ) );

			for( std::size_t index = 0; index < layout_count; ++index ) {
				const auto      layout = static_cast< layout_id_t >( index );
				option_values_t values = registry.values( inputs, layout );
				if( values[ hold ] != default_input_hold_ms )
					continue;

				values[ hold ] = value;
				registry.set_values( inputs, layout, values );
			}

			registry.moved( old );
			registry.save_file( );
		}
	}

	bool hold_key( key_hold_t& key, bool seen, double now, double hold ) noexcept {
		// a new press stays lit for hold.
		if( seen && !key.m_seen )
			key.m_until = now + hold;

		key.m_seen = seen;

		return seen || now < key.m_until;
	}

	bool pressed( const player_state_t& player, std::size_t key ) noexcept {
		// m_buttons too, for a state that doesn't fill m_buttons_seen.
		return ( ( player.m_buttons | player.m_buttons_seen ) & shown_keys[ key ].m_button ) != 0;
	}

	InputsElement::InputsElement( ) : HudElement{ "inputs", "Inputs" } {
		place( anchor_t::bottom_left, margin_x, -margin_y );
		placed_before( 0.025f, 0.778f );
		off_by_default( );

		option( on( "movement", "Movement keys" ) );
		option( on( "jump", "Jump" ) );
		option( on( "duck", "Duck" ) );
		option( on( "use", "Use" ) );
		option( on( "mouse", "Mouse buttons" ) );
		option( hold_option, m_hold_ms );

		for( std::size_t index = 0; index < key_count; ++index )
			value( shown_keys[ index ].m_name, m_keys[ index ] );
	}

	bool InputsElement::join( Ui& ui, Hud& hud ) {
		if( !HudElement::join( ui, hud ) )
			return false;

		if( hud.registry( ).migrating( ) )
			move_hold( config( ), hud.registry( ) );

		return true;
	}

	void InputsElement::update( const hud_frame_t& frame ) {
		const double hold = m_hold_ms / 1000.0;

		for( std::size_t index = 0; index < key_count; ++index )
			m_keys[ index ] = hold_key( m_holds[ index ], pressed( frame.m_player, index ), frame.m_clock, hold );
	}
}
