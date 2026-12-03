#pragma once

#include "interface.h"

namespace p2sr::sdk {

	// IEngineSoundClient003: the client side of the engine's sound system.
	// The slot order matches the Alien Swarm SDK's IEngineSound
	// (docs/re/menu_sounds.md).
	class IEngineSound final : public Interface {
	public:
		static constexpr const char* version{ "IEngineSoundClient003" };
		static constexpr std::size_t emit_ambient_sound_slot{ 12 };
		// PITCH_NORM in the public SDK's soundflags.h.
		static constexpr int pitch_normal{ 100 };

		// plays a file under sound/ ("ui/menu_focus.wav") on the local
		// player, not placed in the world: what the stock menus' sounds are.
		// it is local to this game, never sent to a server or written into
		// a demo, and follows the game's master volume.
		void EmitAmbientSound( const char* sample, float volume, int pitch = pitch_normal, int flags = 0, float sound_time = 0.0f ) {
			call_virtual< void, const char*, float, int, int, float >( this, emit_ambient_sound_slot, sample, volume, pitch, flags, sound_time );
		}

		Address EmitAmbientSoundAddress( ) const noexcept {
			return method( emit_ambient_sound_slot );
		}
	};

}
