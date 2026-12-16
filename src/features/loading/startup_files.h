#pragma once

#include <cstdint>
#include <string>

namespace p2sr::loading {

	// an uncompressed VTF 7.2 file (BGRA8888, one mip level, no low-res
	// image, clamped): what the engine's startup picture reads in place of
	// the game's (#1226, docs/re/boot.md). rgba holds width * height
	// straight-alpha pixels, top row first. empty for no pixels.
	std::string vtf_from_rgba( const std::uint8_t* rgba, std::int32_t width, std::int32_t height );

	// the startup picture's two files, written into folder from the boot
	// screen's look: a background of its colour and its mark (title_png, a
	// capture of screens/boot/boot.rml's mark box, scripts/startup_picture.py).
	// a file already there from the same mark is kept, so after the first
	// start this reads one small file. the paths are only set (true) when
	// both files are there and the engine can open them: a plain ASCII path.
	struct startup_files_t {
		std::string m_background;
		std::string m_title;
	};

	bool prepare_startup_files( const std::string& title_png, const std::string& folder, startup_files_t& out );

}
