#pragma once

#include "game_modules.h"
#include "interface.h"
#include "method_table.h"
#include "virtual.h"

namespace p2sr::sdk {

	// what decodes the engine's MP3 files, in vaudio_miles (docs/re/savestates.md).
	class IVAudio final : public Interface {
	public:
		using VirtualDtor::Virtual;

		union {
			// events: the IAudioStreamEvent that hands the decoder its data.
			Virtual< void*( void* events ), 1 > CreateMP3StreamDecoder;
			Virtual< void( void* decoder ), 2 > DestroyMP3StreamDecoder;
		};
	};
	static_assert( sizeof( IVAudio ) == 1, "nothing may stand before a Virtual" );

	inline MethodTable< IVAudio > CVAudio{ audio, class_name( ".?AVCVAudio@@" ), "7CVAudio" };

}
