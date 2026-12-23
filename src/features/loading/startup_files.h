#pragma once

#include <cstdint>
#include <string>

namespace p2sr::loading {

	// an uncompressed VTF 7.2 file (BGRA8888, one mip level, no low-res
	// image, clamped): what the engine's startup picture reads in place of
	// the game's (docs/re/boot.md). rgba holds width * height
	// straight-alpha pixels, top row first. empty for no pixels.
	std::string vtf_from_rgba( const std::uint8_t* rgba, std::int32_t width, std::int32_t height );

	// the startup picture's two files, written into folder: a background in the
	// boot screen's colour, and its mark (title_png, made by
	// scripts/startup_picture.py). files from the same mark are kept. true, with the
	// paths set, when both are there and the engine can open them.
	struct startup_files_t {
		std::string m_background;
		std::string m_title;
	};

	bool prepare_startup_files( const std::string& title_png, const std::string& folder, startup_files_t& out );

}
