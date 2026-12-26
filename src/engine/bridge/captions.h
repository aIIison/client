#pragma once

#include "player_cvar.h"

#include <cstddef>
#include <cstdint>

namespace p2sr {
	class ConsoleCommandRegistry;

	namespace sdk {
		class IVEngineClient;
		struct ConVar;
		struct bf_read;
	}

	// a sound starts that has a subtitle, as the server tells the client (docs/re/subtitles.md).
	struct caption_t {
		std::uint32_t m_key;      // a hash of the sound's name
		float         m_seconds;  // how long it lasts
	};

	// a CloseCaption message's bytes. false when there aren't as many as it has.
	bool read_caption( const std::uint8_t* data, std::size_t size, caption_t& out ) noexcept;

	// tells a listener of every sound with a subtitle, whether the player shows subtitles or not, and keeps the game's
	// own away for it. game thread only.
	class Captions {
	public:
		void connect( const ConsoleCommandRegistry& console, sdk::IVEngineClient& engine );
		void disconnect( ) noexcept;

		// true from the listener takes the subtitle off the game. null stops, and gives the player's settings back.
		using listener_fn_t = bool ( * )( void* context, const caption_t& caption );
		void listen( listener_fn_t listener, void* context );

		// the language the game shows its subtitles in, such as "english"; empty before the engine is reached.
		void language( char* out, std::size_t size ) const;

		// adds the player's own values of the settings that are on only for the listener.
		void add_held( player_cvars_t& held ) const;

		// every frame: with a listener, the settings it needs are on.
		void on_frame( );

		// a user message of the server's. true when the game isn't to show it.
		bool take( int type, const sdk::bf_read& message ) const;

	private:
		struct setting_t {
			const char*  m_name;
			sdk::ConVar* m_variable{ };
			bool         m_held{ };  // on for the listener, though the player has it off
		};

		void set( const setting_t& setting, const char* value ) const;

		sdk::IVEngineClient* m_engine{ };
		sdk::ConVar*         m_chosen_language{ };
		listener_fn_t        m_listener{ };
		void*                m_context{ };

		// without the first the server tells nothing. without the second the game describes its sounds by itself.
		setting_t m_shown{ "closecaption" };
		setting_t m_voices_only{ "cc_subtitles" };
	};
}
