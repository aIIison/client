#pragma once

#include "engine/engine_client.h"
#include "feature.h"
#include "typed_hook.h"

#include <array>
#include <atomic>
#include <cstdint>
#include <string>

namespace p2sr {

	// when a robot last accepted its partner's taunt.
	struct accept_pace_t {
		// two ticks: 30 accepts a second, of the 40 commands the server takes from a player.
		static constexpr double interval{ 1.0 / 30.0 };

		double m_next{ };

		// whether the accept may go out now; the first one always does.
		bool due( double now ) noexcept;
	};

	// pace_taunt_accepts (docs/re/coop.md, "The taunt that ends the game"): while both robots wait in the same team
	// taunt, the game sends the server an accept in every frame. at high frame rates those are more commands than the
	// server takes in a second, so it ends the game for both. now one goes out every two ticks. game thread only.
	class TauntAccepts : public Feature< TauntAccepts > {
	public:
		TauntAccepts( );
		~TauntAccepts( ) override;

		void install( ) override;
		void remove( ) override;

		// the accepts held back so far.
		std::string detail( ) const override;

	private:
		static void ClientCmd( sdk::IVEngineClient* engine, const char* command );

		static TauntAccepts* m_instance;

		static inline Hook< void( sdk::IVEngineClient*, const char* ) > m_ClientCmd;

		// one more accept than the server needs.
		bool spare( sdk::IVEngineClient* engine, const char* command ) noexcept;

		std::array< accept_pace_t, 2 > m_paces{ };  // each split-screen player's own
		std::atomic< std::uint32_t >   m_held_back{ };
	};

}
