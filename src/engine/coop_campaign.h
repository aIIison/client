#pragma once

#include "interfaces/entity_field.h"

#include <array>
#include <cstdint>

namespace p2sr {

	namespace sdk {
		struct client_class_t;
	}

	// how long a player's model takes to fade out, or back in (#1419): the
	// recorded partner's Catch up moves the partner while it is unseen, as
	// nothing on the screen may jump.
	inline constexpr float player_fade_seconds{ 0.3f };

	// one model's fade on a clock of seconds: 1 is the model as the game
	// draws it, 0 unseen. a new target starts from where the fade is and
	// moves at the same speed, so turning back halfway takes half the time.
	// eased as the UI moves (docs/style.md, Motion).
	class FadeTiming {
	public:
		void  start( float target, float now, float seconds = player_fade_seconds ) noexcept;
		float value( float now ) const noexcept;

		float target( ) const noexcept {
			return m_to;
		}

	private:
		float m_from{ 1.0f };
		float m_to{ 1.0f };
		float m_start{ };
		float m_seconds{ };
	};

	// the render mode a faded model is drawn in: the game's own, unless that
	// is the normal one, which ignores alpha (docs/re/ghost.md).
	std::uint8_t faded_render_mode( std::uint8_t own ) noexcept;
	// the alpha a faded model is drawn with: its own times the fade's value.
	std::uint8_t faded_alpha( std::uint8_t own, float value ) noexcept;

	// what the client received for an entity from the server: its colour's
	// alpha, render mode and render effect (networked m_clrRender,
	// m_nRenderMode, m_nRenderFX).
	struct received_render_t {
		std::uint8_t m_alpha;
		std::uint8_t m_mode;
		std::uint8_t m_fx;
	};

	// the entities that draw a player: its model, the weapon it holds and
	// that weapon's clone, which draws the gun in another player's hands.
	// each has an alpha property of its own; null and -1 when not there.
	struct player_drawn_t {
		void*        m_model{ };
		std::int32_t m_weapon_index{ -1 };
		void*        m_weapon{ };
		void*        m_clone{ };
	};

	// players' models, and the guns they hold, faded on this client alone (#1419,
	// docs/re/coop_campaign.md): only the entity's alpha property, the
	// client's own record of how to draw it, is set. its networked fields,
	// what the server has and sends, what a demo records and what this
	// client sends are never touched. the client's own render start sets a
	// player's render mode on the alpha property back every frame, so it is
	// set again right after that while a model isn't fully shown, and given
	// the game's own values back once it is. player 0 is blue, 1 orange.
	// game thread only.
	class PlayerFade {
	public:
		// the render fields from the client's tables. false, with problem
		// set, when they aren't found.
		bool install( const sdk::client_class_t* classes, const char*& problem );

		bool installed( ) const noexcept {
			return m_mode.known( );
		}

		// fades a player's model out (shown false) or back in over
		// player_fade_seconds. false for a player other than 0 or 1, or
		// without the fields.
		bool set( std::int32_t player, bool shown, float now ) noexcept;
		// how much of a player's model is shown: 1 whole, 0 unseen.
		float value( std::int32_t player, float now ) const noexcept;

		// whether apply has anything to do this frame.
		bool busy( ) const noexcept;
		// right after the game's own render start of a frame, on what draws
		// the player.
		void apply( std::int32_t player, const player_drawn_t& drawn, float now ) noexcept;
		// the alpha properties as the game keeps them, from each entity's own
		// fields.
		void give_back( const player_drawn_t& drawn ) const noexcept;
		// the entity index of the weapon a player's fade is set on, -1 when
		// none: a weapon the player no longer holds is given back through it.
		std::int32_t weapon( std::int32_t player ) const noexcept;
		// both players shown at once, as if never faded. the caller gives the
		// faded entities back first.
		void reset( ) noexcept;

		// what the client received for an entity. false without the fields.
		bool received( const void* entity, received_render_t& render ) const noexcept;
		// the alpha last set on a player's alpha property, or -1 when the
		// game's own is there.
		std::int32_t applied( std::int32_t player ) const noexcept;

	private:
		using colour_t = std::array< std::uint8_t, 4 >;

		std::uint8_t fade( void* entity, float value ) const noexcept;
		void         give_back( void* entity ) const noexcept;

		sdk::entity_field_t< colour_t >     m_colour;  // C_BaseEntity m_clrRender
		sdk::entity_field_t< std::uint8_t > m_mode;    // C_BaseEntity m_nRenderMode
		sdk::entity_field_t< std::uint8_t > m_fx;      // C_BaseEntity m_nRenderFX
		FadeTiming                          m_timing[ 2 ];
		std::int32_t                        m_applied[ 2 ]{ -1, -1 };
		std::int32_t                        m_weapon[ 2 ]{ -1, -1 };
	};

}
