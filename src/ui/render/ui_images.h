#pragma once

#include "ui_image.h"

#include <cstddef>
#include <cstdint>

// pictures made at run time (a Steam friend's avatar) that documents show like image files: add the pixels under a
// name, then point an img's src (or a decorator) at the name's source. take the source off every element before
// remove_ui_image, so no document asks for a removed picture.
namespace p2sr {
	// a picture's largest side; larger ones are refused.
	inline constexpr std::int32_t max_ui_image_side{ 512 };

	// the source documents load a picture by: "?p2sr/image/<name>". RmlUi takes a source that starts with '?' as it
	// is, without joining it to the document's folder. false when name isn't 1 to 32 letters, digits, '-' or '_', or
	// the buffer is too small; the buffer is then empty.
	bool ui_image_source( const char* name, char* buffer, std::size_t size ) noexcept;

	// whether a document's source names such a picture.
	bool run_time_source( const char* source ) noexcept;

	// keep a copy of straight-alpha RGBA pixels (rows top first) under name, replacing a picture of the same name.
	// nearest: drawn scaled nearest pixel, crisp, instead of filtered. any thread; never per frame: it allocates and
	// locks. false for a bad name or size.
	bool add_ui_image( const char* name, std::int32_t width, std::int32_t height, const std::uint8_t* rgba,
	                   bool nearest = false );

	// the same for a whole picture as the renderer wants it: premultiplied, or a game texture's blocks. for a background,
	// so any side a texture may have.
	bool add_ui_image( const char* name, image_t picture );

	// drop the picture, and the texture the renderer made of it.
	void remove_ui_image( const char* name );

	// free the texture of a picture that no longer shows, by its source or its file as documents load it. it is read
	// again when a document needs it.
	void release_ui_texture( const char* source );

	// the renderer: the picture a source names, premultiplied, and whether
	// it is drawn nearest pixel (nearest may be null). false for a source
	// that isn't a picture's, or one not added.
	bool find_ui_image( const char* source, image_t& out, bool* nearest = nullptr );

	// how many pictures are kept, for the tests.
	std::size_t ui_image_count( );
}
