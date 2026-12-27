#pragma once

#include "key_values.h"
#include "typed_hook.h"

#include <cstdint>

namespace p2sr {

	namespace sdk {
		class IKeyValuesSystem;
		class IVEngineServer;
	}

	// what a command from the server to a player saves.
	enum class saves_t : std::uint8_t {
		other,          // no finished coop map
		finished_maps,  // those alone
		both,
	};

	saves_t what_saves( const sdk::key_symbols_t& symbols, const sdk::KeyValues* command ) noexcept;

	// in split screen the game marks every coop map as finished at a level's start, and a match session would save that.
	// what tells the matchmaking is kept back; the marks themselves stay (docs/re/coop_campaign.md, "The game's own
	// writes"). game thread only.
	class UnsavedMarks {
	public:
		// false, changing nothing, when the engine's call can't be hooked.
		bool install( sdk::IVEngineServer* server, const Module& engine, sdk::IKeyValuesSystem* keys );
		void remove( );

		bool installed( ) const noexcept {
			return m_ClientCommandKeyValues.installed( );
		}

		// from begin to end every command that saves finished maps alone is kept back. end gives their number.
		void         begin( ) noexcept;
		std::int32_t end( ) noexcept;

	private:
		static void ClientCommandKeyValues( sdk::IVEngineServer* server, void* client, sdk::KeyValues* command );
		static void free_command( sdk::KeyValues* command );

		static inline Hook< void( sdk::IVEngineServer*, void* client, sdk::KeyValues* command ) > m_ClientCommandKeyValues;

		static inline sdk::IKeyValuesSystem* m_keys{ };
		static inline bool                   m_keeps_back{ };
		static inline std::int32_t           m_kept_back{ };
	};

}
