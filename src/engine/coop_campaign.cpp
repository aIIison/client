#include "coop_campaign.h"

#include "coop_logic.h"
#include "interfaces/temp_models.h"
#include "overlay_shapes.h"

#include <cmath>
#include <limits>

namespace p2sr {

	void FadeTiming::start( float target, float now, float seconds ) noexcept {
		const float from = value( now );
		m_to             = target < 0.0f ? 0.0f : ( target > 1.0f ? 1.0f : target );
		m_from           = from;
		m_start          = now;
		m_seconds        = seconds * std::fabs( m_to - from );
	}

	float FadeTiming::value( float now ) const noexcept {
		if( m_seconds <= 0.0f )
			return m_to;

		return m_from + ( m_to - m_from ) * overlay::ease_out( ( now - m_start ) / m_seconds );
	}

	std::uint8_t faded_render_mode( std::uint8_t own ) noexcept {
		return own == sdk::render_normal ? static_cast< std::uint8_t >( sdk::render_trans_texture ) : own;
	}

	std::uint8_t faded_alpha( std::uint8_t own, float value ) noexcept {
		value = value < 0.0f ? 0.0f : ( value > 1.0f ? 1.0f : value );
		return static_cast< std::uint8_t >( static_cast< float >( own ) * value + 0.5f );
	}

	bool PlayerFade::install( const sdk::client_class_t* classes, const char*& problem ) {
		const sdk::client_class_t* player = find_client_class( classes, "CPortal_Player" );
		const sdk::recv_table_t*   table  = player ? player->m_pRecvTable : nullptr;
		m_colour                          = recv_prop_offset( table, "m_clrRender" );
		m_mode                            = recv_prop_offset( table, "m_nRenderMode" );
		m_fx                              = recv_prop_offset( table, "m_nRenderFX" );
		if( !m_colour.known( ) || !m_mode.known( ) || !m_fx.known( ) ) {
			m_mode  = { };
			problem = "coop campaign: the client's render fields weren't found; the recorded partner can't fade out before it goes back to its track";
			return false;
		}

		return true;
	}

	bool PlayerFade::set( std::int32_t player, bool shown, float now ) noexcept {
		if( !installed( ) || player < 0 || player > 1 )
			return false;

		const float target = shown ? 1.0f : 0.0f;
		if( m_timing[ player ].target( ) != target )
			m_timing[ player ].start( target, now );
		return true;
	}

	float PlayerFade::value( std::int32_t player, float now ) const noexcept {
		return player >= 0 && player <= 1 ? m_timing[ player ].value( now ) : 1.0f;
	}

	bool PlayerFade::busy( ) const noexcept {
		for( std::int32_t player = 0; player < 2; ++player ) {
			if( m_applied[ player ] >= 0 || m_timing[ player ].target( ) < 1.0f )
				return true;
		}

		return false;
	}

	void PlayerFade::apply( std::int32_t player, const player_drawn_t& drawn, float now ) noexcept {
		if( !installed( ) || player < 0 || player > 1 )
			return;

		const float value = m_timing[ player ].value( now );
		if( value >= 1.0f ) {
			if( m_applied[ player ] >= 0 ) {
				give_back( drawn );
				m_applied[ player ] = -1;
				m_weapon[ player ]  = -1;
			}
			return;
		}

		// a player that isn't there (a level change) is faded once it is.
		if( !drawn.m_model || !static_cast< sdk::IClientUnknown* >( drawn.m_model )->GetClientAlphaProperty( ) )
			return;

		m_applied[ player ] = fade( drawn.m_model, value );
		m_weapon[ player ]  = drawn.m_weapon ? drawn.m_weapon_index : -1;
		fade( drawn.m_weapon, value );
		fade( drawn.m_clone, value );
	}

	void PlayerFade::give_back( const player_drawn_t& drawn ) const noexcept {
		give_back( drawn.m_model );
		give_back( drawn.m_weapon );
		give_back( drawn.m_clone );
	}

	std::int32_t PlayerFade::weapon( std::int32_t player ) const noexcept {
		return player >= 0 && player <= 1 ? m_weapon[ player ] : -1;
	}

	void PlayerFade::reset( ) noexcept {
		for( std::int32_t player = 0; player < 2; ++player ) {
			m_applied[ player ] = -1;
			m_weapon[ player ]  = -1;
			m_timing[ player ]  = FadeTiming{ };
		}
	}

	bool PlayerFade::received( const void* entity, received_render_t& render ) const noexcept {
		if( !installed( ) || !entity )
			return false;

		render = received_render_t{ m_colour.of( entity )[ 3 ], m_mode.of( entity ), m_fx.of( entity ) };
		return true;
	}

	std::int32_t PlayerFade::applied( std::int32_t player ) const noexcept {
		return player >= 0 && player <= 1 ? m_applied[ player ] : -1;
	}

	// the render effect stays the game's; FLT_MAX keeps its start, as the
	// game's own SetRenderMode passes it. 255 for an entity without an
	// alpha property, or null.
	std::uint8_t PlayerFade::fade( void* entity, float value ) const noexcept {
		sdk::IClientAlphaProperty* alpha = entity ? static_cast< sdk::IClientUnknown* >( entity )->GetClientAlphaProperty( ) : nullptr;
		if( !alpha )
			return 255;

		const std::uint8_t drawn = faded_alpha( m_colour.of( entity )[ 3 ], value );
		alpha->SetRenderFX( m_fx.of( entity ), faded_render_mode( m_mode.of( entity ) ), ( std::numeric_limits< float >::max )( ), 0.0f );
		alpha->SetAlphaModulation( drawn );
		return drawn;
	}

	// as the game's own SetRenderMode and colour proxy write it.
	void PlayerFade::give_back( void* entity ) const noexcept {
		sdk::IClientAlphaProperty* alpha = entity ? static_cast< sdk::IClientUnknown* >( entity )->GetClientAlphaProperty( ) : nullptr;
		if( !alpha )
			return;

		alpha->SetRenderFX( m_fx.of( entity ), m_mode.of( entity ), ( std::numeric_limits< float >::max )( ), 0.0f );
		alpha->SetAlphaModulation( m_colour.of( entity )[ 3 ] );
	}

}
