#pragma once

#include "world/faded_models.h"

#include <array>
#include <chrono>
#include <cstdint>

namespace p2sr {

	class CoopGuest;

	namespace sdk {
		class C_Portal_Player;
		class C_WeaponPortalgun;
	}

	// how long a player's model takes to fade out, or back in.
	inline constexpr float player_fade_seconds{ 0.3f };

	// one model's fade on a clock of seconds: 1 is the model as the game draws it, 0 unseen. a new target starts from
	// where the fade is and moves at the same speed, so turning back halfway takes half the time.
	class FadeTiming {
	public:
		void  start( float target, double now ) noexcept;
		float value( double now ) const noexcept;

		float target( ) const noexcept {
			return m_to;
		}

	private:
		float  m_from{ 1.0f };
		float  m_to{ 1.0f };
		double m_start{ };
		float  m_seconds{ };
	};

	// the render mode a faded model is drawn in: its own, unless that is the normal one, which ignores alpha.
	int faded_render_mode( int own ) noexcept;

	// the alpha a faded model is drawn with: its own times how much of it is shown.
	std::uint8_t faded_alpha( std::uint8_t own, float shown ) noexcept;

	// the players' models, what they wear and the portal guns they hold, faded on this client alone: only what the client draws them with
	// is set, never a networked field (docs/re/coop_campaign.md). player 0 is blue, 1 orange. game thread only.
	class PlayerFade {
	public:
		// what the models are drawn over while they fade. set it before install( ).
		void set_backdrop( ModelBackdrop* backdrop ) noexcept {
			m_backdrop = backdrop;
		}

		// once the client's fields, the guns' clones and the wearables were looked for. all three outlive this or
		// remove( ). false, with why, when something it needs isn't found. the backdrop is the one set above.
		bool install( const CoopGuest& client, FadedModels::sources_t drawing, const char*& problem );

		// both players are whole at once.
		void remove( ) noexcept;

		// a fade lasts no longer than its level: both players are whole at once, while their entities are still there.
		void level_end( ) noexcept;

		// a savestate's memory brings back how the client drew the players when it was made. both are whole again, until
		// the next frame sets a fade that goes on.
		void savestate_loaded( ) noexcept;

		bool installed( ) const noexcept {
			return m_client != nullptr;
		}

		// fades a player out, or back in. false for another player than 0 or 1, or when it is off.
		bool set( std::int32_t player, bool shown ) noexcept;

		// how much of a player is shown: 1 whole, 0 unseen.
		float shown( std::int32_t player ) const noexcept;

		// a player is faded, or about to be.
		bool busy( ) const noexcept;

		// right after the game's own render start of each frame, which sets the players' render mode back. why the fade
		// has just gone off for good, with both players whole; null on every other frame.
		const char* frame( ) noexcept;

		// the alpha a player's model was given on the last frame, and the entity index of the gun faded with it; -1
		// when none was set.
		std::int32_t alpha( std::int32_t player ) const noexcept;
		std::int32_t gun( std::int32_t player ) const noexcept;

		// how many things the player wears were faded with it on the last frame.
		std::int32_t worn( std::int32_t player ) const noexcept;

	private:
		struct faded_player_t {
			FadeTiming   m_timing;
			std::int32_t m_alpha{ -1 };
			std::int32_t m_gun{ -1 };
			std::int32_t m_worn{ };
		};

		// one entity, and what each player wears.
		std::int32_t fade( sdk::C_BaseEntity& entity, float shown ) noexcept;
		void         make_whole( sdk::C_BaseEntity& entity ) noexcept;
		void         make_gun_whole( sdk::C_WeaponPortalgun* gun ) noexcept;
		std::int32_t fade_worn( const sdk::C_Portal_Player& player, float shown ) noexcept;
		void         make_player_whole( sdk::C_Portal_Player& player ) noexcept;

		// both players and the guns they hold.
		void make_all_whole( ) noexcept;

		// no player fades any more.
		const char* turn_off( const char* problem ) noexcept;

		double seconds( ) const noexcept;
		void   fade_player( faded_player_t& faded, std::int32_t number ) noexcept;
		void   give_back( faded_player_t& faded, std::int32_t number ) noexcept;
		void   give_back_gun( faded_player_t& faded ) noexcept;

		const CoopGuest*                      m_client{ };
		ModelBackdrop*                        m_backdrop{ };
		FadedModels                           m_models;
		const char*                           m_problem{ };  // why it is off since it was installed
		bool                                  m_used{ };     // a player was faded, so a savestate may hold one that is
		std::chrono::steady_clock::time_point m_epoch{ };
		std::array< faded_player_t, 2 >       m_players{ };
	};

}
