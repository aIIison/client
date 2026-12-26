#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// the picture a restart's cover window shows, on both systems: the file the old game saved, the bar in it, and the picture
// with that bar moved on. plain code, so its tests run on every OS.
namespace p2sr::os {
	// a BMP's file header and info header; the pixels start right after them.
	inline constexpr std::size_t bmp_header_size{ 54 };

	// how often the cover moves its bar.
	inline constexpr std::uint32_t cover_frame_ms{ 16 };

	// a cover the new game never closed (it hung before its first frame) goes by itself after this long.
	inline constexpr std::uint32_t cover_give_up_ms{ 90000 };

	// the bar in the picture, found by its pixels: the switching screen's meter (screens/boot/boot.rcss), a rounded
	// track with a rounded fill from its left end.
	struct cover_bar_t {
		bool         m_found{ };
		std::int32_t m_top{ }, m_bottom{ };  // rows, bottom exclusive
		std::int32_t m_left{ }, m_right{ };  // the track's columns, right exclusive
		std::int32_t m_end{ };               // the fill's rounded end, the part that moves: its first column
		std::int32_t m_cap{ };               // and half its width
	};

	struct cover_picture_t {
		std::int32_t                 m_width{ }, m_height{ };
		std::vector< std::uint32_t > m_picture;  // top-down BGRA, as saved
		std::vector< std::uint32_t > m_frame;    // the picture with the bar moved on
		cover_bar_t                  m_bar;
		std::int32_t                 m_shift{ };  // how many columns the bar has moved on in m_frame
		float                        m_from{ };   // the picture's bar, percent
	};

	// the picture the old game saved: a top-down 32-bit BMP. false when it isn't one.
	bool read_cover_picture( const std::string& path, cover_picture_t& cover );

	// m_found is false without a bar, and for an empty or a full one.
	cover_bar_t find_cover_bar( const cover_picture_t& cover );

	// makes the picture, and the bar found in it, as large as the window that shows it, as X11 doesn't scale. false when no
	// window has that size.
	bool scale_cover_picture( cover_picture_t& cover, std::int32_t width, std::int32_t height );

	// where the bar is this long after the cover opened: it eases on from the picture's percent.
	float cover_percent_after( float from, float seconds );

	// moves the bar in m_frame to percent; false when it was there already. m_frame is made once and written in place from
	// then on, as an X11 image keeps its address.
	bool compose_cover( cover_picture_t& cover, float percent );
}
