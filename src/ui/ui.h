#pragma once

#include "callback.h"

#include <cstddef>
#include <cstdint>
#include <memory>

namespace p2sr {

	// the value kinds a data model binds; each maps to one C type.
	enum class ui_value_t : std::uint8_t {
		toggle,   // bool
		integer,  // std::int32_t
		decimal,  // float
		text,     // char buffer, UTF-8, zero-terminated
	};

	// one field of a bound list row: a name used in RML and where the value
	// sits in the row struct.
	struct ui_field_t {
		const char* m_name;
		ui_value_t  m_type;
		std::size_t m_offset;    // offsetof( row, field )
		std::size_t m_capacity;  // text only: the buffer size
	};

	enum class toast_t : std::uint8_t {
		info,
		success,
		warning,
		error,
	};

	// a data model handle; 0 is never a valid model.
	using ui_model_t = std::uint32_t;
	inline constexpr ui_model_t invalid_model{ 0 };

	// a UI event bound by name, e.g. data-event-click="play(3)". arguments are
	// converted to text and borrowed for the call.
	using ui_event_fn_t = void ( * )( void* context, const char* const* arguments, std::size_t count );

	// the client's UI layer: screens, data models, toasts and the HUD layer, with RmlUi and the
	// renderer behind it. every call is made on the game thread. bound values are read once per frame
	// and only the ones marked dirty are pushed, so producers call dirty( ) when something changed.
	class Ui {
	public:
		~Ui( );
		Ui( );
		Ui( const Ui& )            = delete;
		Ui& operator=( const Ui& ) = delete;

		// the backend is installed and drawing; when false every call below is
		// a safe no-op and the reason is listed by p2sr_status.
		bool available( ) const noexcept;

		// screens: full-window RML documents such as the main menu or settings. a screen id names a built-in screen
		// ("main_menu", "challenge_mode", "settings", ...) or one added by a mod. opening a screen routes mouse and
		// keyboard to the UI until it closes.
		bool add_screen( const char* id, const char* document );
		bool open( const char* screen );
		void close( const char* screen );
		void close_all( );
		bool showing( const char* screen ) const noexcept;

		// takes a screen away: closed if open, its document unloaded and its id forgotten until it is added
		// again. adding an id that is there replaces that screen the same way. false for an invalid id.
		bool remove_screen( const char* id );

		// data models: named sets of values RML binds to ({{ timer.time }}).
		// bound pointers must stay valid until the model is destroyed.
		ui_model_t create_model( const char* name );
		void       destroy_model( ui_model_t model );
		bool       bind_toggle( ui_model_t model, const char* name, bool* value );
		bool       bind_integer( ui_model_t model, const char* name, std::int32_t* value );
		bool       bind_decimal( ui_model_t model, const char* name, float* value );
		bool       bind_text( ui_model_t model, const char* name, char* buffer, std::size_t capacity );

		// a list of rows (the CM chamber table, the attempt history bars): an
		// array of plain structs described by fields, with a live row count.
		bool bind_list( ui_model_t model, const char* name, const ui_field_t* fields, std::size_t field_count,
		                const void* rows, std::size_t row_size, const std::size_t* row_count );

		bool bind_event( ui_model_t model, const char* name, ui_event_fn_t callback, void* context );

		// mark one bound value (or every value) as changed since the last frame.
		void dirty( ui_model_t model, const char* name );
		void dirty_all( ui_model_t model );

		// the game's picture, HUD included, fades in from the screens' dark background, after a cut to another moment.
		void fade_in_picture( );

		// held: the game's next picture stays on screen, while the game runs on under it. let go of, it fades into what
		// the game shows by then. the HUD and the screens are drawn over it as ever.
		void hold_picture( bool held );

		// a short message in the corner; the text is copied.
		void toast( const char* text, toast_t kind = toast_t::info );

		// each one's text goes here too, for the tests.
		void tell_toasts( print_fn_t print, void* context ) noexcept;

		// what goes on for longer: a small line over a bar at the top edge, on every screen and never while playing.
		// share is how much of it is done, 0 to 1. it stays until an empty text ends it.
		void progress( const char* text, float share );

		// the HUD layer: elements drawn over gameplay, hidden in menus and while
		// loading. each element is one RML document positioned on the screen.
		bool add_hud_element( const char* id, const char* document );
		void remove_hud_element( const char* id );
		bool set_hud_element_visible( const char* id, bool visible );

		// x and y are the element's top-left corner as a fraction of the screen.
		bool set_hud_element_position( const char* id, float x, float y );

		void set_hud_visible( bool visible ) noexcept;
		bool hud_visible( ) const noexcept;

		// a stylesheet applied after the client's theme to every client document, current and future. adding
		// an id again replaces its stylesheet. paths are relative to the UI folder or absolute;
		// "/p2sr/theme/<file>" names the client's theme folder from any document.
		bool add_stylesheet( const char* id, const char* path );
		void remove_stylesheet( const char* id );

		// a TrueType font face every document can use by family name.
		bool add_font( const char* path );

		// which point of the element set_hud_element_position places, as fractions of its own size: (0, 0)
		// its top-left corner, the default; (0.5, 1) the middle of its bottom edge. the UI keeps that point
		// in place when the element's content or the screen changes size.
		bool set_hud_element_anchor( const char* id, float x, float y );

		// the HUD editor's common options for any element: its scale (0.25 to 4) about the anchor point and its opacity
		// (0 to 1). panel false strips its .hud-panel's (and .tag.hud's) background and border and gives the text a
		// shadow instead. changes tween in 0.12 s. false for an id this Ui didn't add or a value out of range.
		bool set_hud_element_style( const char* id, float scale, float opacity, bool panel );

		// the element's content size (scaled by set_hud_element_style) and the screen's, in pixels, as of the
		// last frame drawn while a screen was open. false for an unknown id, or before such a frame.
		bool hud_element_size( const char* id, float& width, float& height, float& screen_width,
		                       float& screen_height ) const;

	private:
		// what the game thread keeps (ui.cpp).
		struct impl_t;

		std::unique_ptr< impl_t > m_impl;
	};

}
