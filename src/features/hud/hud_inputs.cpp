#include "hud_elements.h"

#include "find_or_add.h"

#include <iterator>

// the HUD's inputs element: the keys and mouse buttons the player holds.
namespace p2sr::hud {
	namespace {
		constexpr option_t inputs_table[]{
		    on( "movement", "Movement keys" ),
		    on( "jump", "Jump" ),
		    on( "duck", "Duck" ),
		    on( "use", "Use" ),
		    on( "mouse", "Mouse buttons" ),
		    // the least time a press stays lit (Settings > HUD before).
		    { "hold", "Shortest press shown", option_type_t::number, default_input_hold_ms, 0, 1000, 10, nullptr, 0,
		      "ms", nullptr },
		};

		// the value's index of the option the HUD itself reads.
		constexpr std::size_t inputs_hold{ common_option_count + 5 };
		static_assert( inputs_table[ inputs_hold - common_option_count ].m_type == option_type_t::number,
		               "inputs_hold is the shortest press" );

		// the keys' names in the "hud" model and the game's buttons they show.
		// clang-format off
		constexpr const char*   key_names[]{ "key_forward", "key_left", "key_back",    "key_right",
		                                     "key_jump",    "key_duck", "key_primary", "key_secondary",
		                                     "key_use" };
		constexpr std::uint32_t key_buttons[]{ sdk::IN_FORWARD, sdk::IN_MOVELEFT, sdk::IN_BACK,   sdk::IN_MOVERIGHT,
		                                       sdk::IN_JUMP,    sdk::IN_DUCK,     sdk::IN_ATTACK, sdk::IN_ATTACK2,
		                                       sdk::IN_USE };
		// clang-format on
		static_assert( sizeof( key_names ) / sizeof( key_names[ 0 ] ) == Hud::key_count &&
		                   sizeof( key_buttons ) / sizeof( key_buttons[ 0 ] ) == Hud::key_count,
		               "one name and one button per key" );
		static_assert( key_buttons[ Hud::key_jump ] == sdk::IN_JUMP, "key_jump is the jump key" );
		static_assert( key_buttons[ Hud::key_use ] == sdk::IN_USE, "key_use is the use key" );
	}

	const option_table_t inputs_options{ inputs_table, std::size( inputs_table ) };

	bool hold_key( key_hold_t& key, bool seen, double now, double hold ) noexcept {
		// a new press stays lit for hold.
		if( seen && !key.m_seen )
			key.m_until = now + hold;

		key.m_seen = seen;

		return seen || now < key.m_until;
	}

	void Hud::bind_inputs( model_binder_t& bind ) {
		for( std::size_t index = 0; index < m_keys.size( ); ++index )
			bind.value( key_names[ index ], m_keys[ index ] );
	}

	// the shortest press is the element's own option now; while the older
	// values move in, a value from the old setting moves into every layout
	// that has the option's default.
	void Hud::move_inputs_hold( Config& config ) {
		// was the old setting ever changed?
		const std::size_t inputs = m_element_index[ inputs_element ];

		const setting_id_t old =
		    find_or_add_old( config, { "hud_inputs_hold", "client", "HUD", "Inputs: shortest press shown",
		                               "Moved to the Inputs element's options in the HUD editor.", setting_type_t::integer,
		                               static_cast< double >( default_input_hold_ms ), 0.0, 1000.0, nullptr } );
		if( old == invalid_setting || config.integer( old ) == default_input_hold_ms || inputs >= m_registry.count( ) )
			return;

		// the option it moves into.
		const option_table_t table = m_registry.options( inputs );
		const option_t*      hold  = table.at( inputs_hold );
		if( !hold )
			return;

		const std::int32_t value = nearest_value( *hold, config.integer( old ) );

		// every layout that still has the default takes it.
		for( std::size_t layout = 0; layout < layout_count; ++layout ) {
			option_values_t values = m_registry.values( inputs, static_cast< layout_id_t >( layout ) );
			if( values[ inputs_hold ] != default_input_hold_ms )
				continue;

			values[ inputs_hold ] = value;
			m_registry.set_values( inputs, static_cast< layout_id_t >( layout ), values );
		}

		m_registry.moved( old );
	}

	// every command's buttons since the last frame, each press
	// lit for the setting's time at least. m_buttons too, for a state
	// that doesn't fill m_buttons_seen. pushed as the speed is.
	void Hud::update_inputs( const player_state_t& player ) {
		const std::uint32_t buttons      = player.m_buttons | player.m_buttons_seen;
		const double        hold         = m_views[ inputs_element ][ inputs_hold ] / 1000.0;
		const bool          inputs_shown = element_shown( inputs_element );
		const bool          inputs_all   = inputs_shown && ( !m_inputs_live || m_first );
		m_inputs_live                    = inputs_shown;

		for( std::size_t index = 0; index < key_count; ++index ) {
			// is the key lit, and does that change what shows?
			const bool lit   = hold_key( m_holds[ index ], ( buttons & key_buttons[ index ] ) != 0, m_clock, hold );
			const bool moved = lit != m_keys[ index ];
			m_keys[ index ]  = lit;

			if( inputs_shown && ( moved || inputs_all ) )
				push( key_names[ index ] );
		}
	}
}
