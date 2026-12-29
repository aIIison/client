#pragma once

struct IDirect3DDevice9;

namespace p2sr {
	// write the device's back buffer to a UTF-8 path: a PNG when the name
	// ends in .png, a 32-bit BMP otherwise; false for other surface formats.
	bool save_back_buffer( IDirect3DDevice9* device, const char* path );
}
