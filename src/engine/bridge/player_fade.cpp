#include "player_fade.h"

#include "client/entities.h"
#include "coop_guest.h"
#include "model_backdrop.h"
#include "overlay_shapes.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>

// the fade of a player's model and gun on this client alone (docs/re/coop_campaign.md).

namespace p2sr {
	namespace {

		bool known_player( std::int32_t player ) noexcept {
			return player == 0 || player == 1;
		}

		// how the client draws the entity from now on; false when that can't be set. its effect stays the game's, and the
		// largest float keeps when that began, as the game's own SetRenderMode passes it.
		bool draw_with( sdk::C_BaseEntity& entity, int render_mode, std::uint8_t alpha ) noexcept {
			sdk::IClientAlphaProperty* const property = entity.GetClientAlphaProperty( );
			if( !property )
				return false;

			property->SetRenderFX( entity.m_nRenderFX( ), render_mode, ( std::numeric_limits< float >::max )( ), 0.0f );
			property->SetAlphaModulation( alpha );

			return true;
		}

		// the entity handles of what the player wears; none for a list that can't be one.
		struct worn_t {
			const std::uint32_t* m_first{ };
			int                  m_count{ };
		};

		worn_t worn_by( const sdk::C_Portal_Player& player ) noexcept {
			constexpr int most{ 8 };  // the client makes four at most

			const sdk::CUtlVector< std::uint32_t >& list = player.m_hMyWearables( );
			if( !list.m_pMemory || list.m_Size <= 0 || list.m_Size > most )
				return { };

			return { list.m_pMemory, list.m_Size };
		}
	}

	// -- the timing --

	void FadeTiming::start( float target, double now ) noexcept {
		m_from    = value( now );
		m_to      = std::clamp( target, 0.0f, 1.0f );
		m_start   = now;
		m_seconds = player_fade_seconds * std::fabs( m_to - m_from );
	}

	float FadeTiming::value( double now ) const noexcept {
		if( m_seconds <= 0.0f )
			return m_to;

		const auto passed = static_cast< float >( now - m_start );
		return m_from + ( m_to - m_from ) * overlay::ease_out( passed / m_seconds );
	}

	int faded_render_mode( int own ) noexcept {
		return own == sdk::kRenderNormal ? sdk::kRenderTransTexture : own;
	}

	std::uint8_t faded_alpha( std::uint8_t own, float shown ) noexcept {
		const float alpha = static_cast< float >( own ) * std::clamp( shown, 0.0f, 1.0f );
		return static_cast< std::uint8_t >( alpha + 0.5f );
	}

	// -- the players --

	bool PlayerFade::install( const CoopGuest& client, FadedModels::sources_t drawing, const char*& problem ) {
		if( !sdk::C_BaseEntity::fields( ).render_known( ) || !sdk::C_Portal_Player::fields( ).m_hActiveWeapon.known( ) ) {
			problem = "coop: the client's render fields weren't found; a player's model can't be faded";
			return false;
		}

		// without the clone the gun would stay behind.
		if( !sdk::C_BaseCombatWeapon::clone_known( ) ) {
			problem = "coop: what draws a player's gun wasn't found; a player's model can't be faded";
			return false;
		}

		// nor may anything but a player and its gun be faded.
		if( !client.players_known( ) ) {
			problem = "coop: the client's players and portal guns can't be told apart; a player's model can't be faded";
			return false;
		}

		// a hat would stay behind too.
		if( !sdk::C_BasePlayer::wearables_known( ) ) {
			problem = "coop: what a player wears wasn't found; a player's model can't be faded";
			return false;
		}

		// by its alpha alone a robot goes all at once.
		drawing.m_backdrop = m_backdrop;
		if( !m_models.install( drawing ) ) {
			problem = "coop: the game's model drawing can't be reached; a player's model can't be faded";
			return false;
		}

		m_epoch   = std::chrono::steady_clock::now( );
		m_client  = &client;
		m_problem = nullptr;

		return true;
	}

	void PlayerFade::remove( ) noexcept {
		level_end( );
		m_models.remove( );
		m_client = nullptr;
	}

	void PlayerFade::level_end( ) noexcept {
		if( installed( ) && busy( ) ) {
			give_back( m_players[ 0 ], 1 );
			give_back( m_players[ 1 ], 2 );
			m_models.end( );
		}

		m_players = { };
	}

	void PlayerFade::savestate_loaded( ) noexcept {
		// nothing was faded when any of them was made.
		if( installed( ) && m_used )
			make_all_whole( );
	}

	void PlayerFade::make_all_whole( ) noexcept {
		for( const std::int32_t number : { 1, 2 } ) {
			if( sdk::C_Portal_Player* const player = m_client->player_entity( number ) )
				make_player_whole( *player );

			make_gun_whole( m_client->portal_gun_at( m_client->held_weapon( number ) ) );
		}
	}

	bool PlayerFade::set( std::int32_t player, bool shown ) noexcept {
		if( !installed( ) || m_problem || !known_player( player ) )
			return false;

		// one that goes there already goes on.
		FadeTiming& timing = m_players[ static_cast< std::size_t >( player ) ].m_timing;
		const float target = shown ? 1.0f : 0.0f;
		if( timing.target( ) != target )
			timing.start( target, seconds( ) );

		m_used = m_used || !shown;
		return true;
	}

	float PlayerFade::shown( std::int32_t player ) const noexcept {
		return known_player( player ) ? m_players[ static_cast< std::size_t >( player ) ].m_timing.value( seconds( ) ) : 1.0f;
	}

	bool PlayerFade::busy( ) const noexcept {
		for( const faded_player_t& faded : m_players ) {
			if( faded.m_alpha >= 0 || faded.m_timing.target( ) < 1.0f )
				return true;
		}

		return false;
	}

	const char* PlayerFade::frame( ) noexcept {
		if( !installed( ) || !busy( ) )
			return nullptr;

		// only the render thread learns whether the picture can be copied.
		if( !m_backdrop->ready( ) )
			return turn_off( "coop: the picture behind a player can't be copied; a player's model no longer fades" );

		m_models.begin( );

		// a player's entity number is one more, in split screen, for a coop host and for a guest alike.
		fade_player( m_players[ 0 ], 1 );
		fade_player( m_players[ 1 ], 2 );

		// only an entity shows whether its class can be drawn so. nothing of this frame is drawn yet.
		if( m_problem )
			return turn_off( m_problem );

		if( !busy( ) )
			m_models.end( );

		return nullptr;
	}

	// the hooks stay: a savestate made during the fade still holds our method tables.
	const char* PlayerFade::turn_off( const char* problem ) noexcept {
		level_end( );
		make_all_whole( );
		m_models.end( );
		m_problem = problem;

		return problem;
	}

	std::int32_t PlayerFade::alpha( std::int32_t player ) const noexcept {
		return known_player( player ) ? m_players[ static_cast< std::size_t >( player ) ].m_alpha : -1;
	}

	std::int32_t PlayerFade::gun( std::int32_t player ) const noexcept {
		return known_player( player ) ? m_players[ static_cast< std::size_t >( player ) ].m_gun : -1;
	}

	std::int32_t PlayerFade::worn( std::int32_t player ) const noexcept {
		return known_player( player ) ? m_players[ static_cast< std::size_t >( player ) ].m_worn : 0;
	}

	double PlayerFade::seconds( ) const noexcept {
		return std::chrono::duration< double >( std::chrono::steady_clock::now( ) - m_epoch ).count( );
	}

	// -- one entity --

	// the alpha it was given; -1 for none.
	std::int32_t PlayerFade::fade( sdk::C_BaseEntity& entity, float shown ) noexcept {
		const std::uint8_t alpha = faded_alpha( entity.m_clrRender( )[ 3 ], shown );
		if( !draw_with( entity, faded_render_mode( entity.m_nRenderMode( ) ), alpha ) )
			return -1;

		if( m_models.add( entity, shown ) )
			return alpha;

		m_problem = "coop: the game's model drawing isn't the one known; a player's model no longer fades";
		return -1;
	}

	// as the game's own setters leave it: from the entity's fields.
	void PlayerFade::make_whole( sdk::C_BaseEntity& entity ) noexcept {
		m_models.give_back( entity );
		draw_with( entity, entity.m_nRenderMode( ), entity.m_clrRender( )[ 3 ] );
	}

	// a gun, when there is one, and the clone that draws it.
	void PlayerFade::make_gun_whole( sdk::C_WeaponPortalgun* gun ) noexcept {
		if( !gun )
			return;

		make_whole( *gun );

		if( sdk::C_BaseEntity* const clone = gun->clone( ) )
			make_whole( *clone );
	}

	void PlayerFade::make_player_whole( sdk::C_Portal_Player& player ) noexcept {
		make_whole( player );

		const worn_t worn = worn_by( player );
		for( int index = 0; index < worn.m_count; ++index ) {
			if( sdk::C_BaseEntity* const entity = m_client->entity_from_handle( worn.m_first[ index ] ) )
				make_whole( *entity );
		}
	}

	// how many there are.
	std::int32_t PlayerFade::fade_worn( const sdk::C_Portal_Player& player, float shown ) noexcept {
		const worn_t worn = worn_by( player );
		std::int32_t faded{ };
		for( int index = 0; index < worn.m_count; ++index ) {
			sdk::C_BaseEntity* const entity = m_client->entity_from_handle( worn.m_first[ index ] );
			if( entity && fade( *entity, shown ) >= 0 )
				++faded;
		}

		return faded;
	}

	// -- one player --

	void PlayerFade::fade_player( faded_player_t& faded, std::int32_t number ) noexcept {
		// whole again: the game's own way to draw it comes back.
		const float shown = faded.m_timing.value( seconds( ) );
		if( shown >= 1.0f ) {
			give_back( faded, number );
			return;
		}

		// a gun the player let go of is whole again too.
		const std::int32_t held = m_client->held_weapon( number );
		if( held != faded.m_gun )
			give_back_gun( faded );

		// a player that isn't there is faded once it is.
		sdk::C_Portal_Player* const player = m_client->player_entity( number );
		faded.m_alpha                      = player ? fade( *player, shown ) : -1;
		if( !player )
			return;

		faded.m_worn = fade_worn( *player, shown );

		// the gun, and the clone that draws it.
		sdk::C_WeaponPortalgun* const gun = m_client->portal_gun_at( held );
		if( !gun || fade( *gun, shown ) < 0 )
			return;

		faded.m_gun = held;

		if( sdk::C_BaseEntity* const clone = gun->clone( ) )
			fade( *clone, shown );
	}

	void PlayerFade::give_back( faded_player_t& faded, std::int32_t number ) noexcept {
		give_back_gun( faded );

		if( faded.m_alpha < 0 )
			return;

		faded.m_alpha = -1;
		faded.m_worn  = 0;

		if( sdk::C_Portal_Player* const player = m_client->player_entity( number ) )
			make_player_whole( *player );
	}

	void PlayerFade::give_back_gun( faded_player_t& faded ) noexcept {
		sdk::C_WeaponPortalgun* const gun = m_client->portal_gun_at( faded.m_gun );
		faded.m_gun                       = -1;

		make_gun_whole( gun );
	}

}
