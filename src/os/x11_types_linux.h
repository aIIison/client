#pragma once

#include <cstdint>

// Xlib's types, for the *_linux.cpp files only. their layout never changes, so a build needs no X headers.
namespace p2sr::os {
	// Xlib's names for windows, pictures and atoms.
	using xid_t = unsigned long;

	// XSetWindowAttributes.
	struct x_attributes_t {
		xid_t         m_background_pixmap;
		unsigned long m_background_pixel;
		xid_t         m_border_pixmap;
		unsigned long m_border_pixel;
		int           m_bit_gravity;
		int           m_window_gravity;
		int           m_backing_store;
		unsigned long m_backing_planes;
		unsigned long m_backing_pixel;
		int           m_save_under;
		long          m_event_mask;
		long          m_do_not_propagate;
		int           m_override_redirect;
		xid_t         m_colormap;
		xid_t         m_cursor;
	};

	// SDL_SysWMinfo of SDL2's public, stable ABI (SDL_syswm.h): the connection and the window SDL has on the X server.
	struct sdl_window_info_t {
		std::uint8_t m_version[ 3 ]{ 2, 0, 0 };
		int          m_system{ };
		void*        m_display{ };
		xid_t        m_window{ };
		std::uint8_t m_rest[ 56 ]{ };
	};

	inline constexpr int          sdl_on_x11{ 2 };
	inline constexpr unsigned int input_output{ 1 };
	inline constexpr xid_t        atom_type{ 4 };
}
