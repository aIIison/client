#pragma once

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

	inline constexpr unsigned int input_output{ 1 };
	inline constexpr xid_t        atom_type{ 4 };
}
