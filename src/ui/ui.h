#pragma once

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

	// the client's UI layer: screens, data models, toasts and the HUD layer.
	// RmlUi and the renderer stay behind this class. every call is made on the
	// game thread; the UI reads bound values once per frame there and pushes
	// only the ones marked dirty, so producers write their variables and call
	// dirty( ) when something changed. ui_sandbox hosts the same class with
	// fake data.
	class Ui {
	public:
		~Ui( );
		Ui( );
		Ui( const Ui& )            = delete;
		Ui& operator=( const Ui& ) = delete;

		// the backend is installed and drawing; when false every call below is
		// a safe no-op and the reason is listed by p2sr_status.
		bool available( ) const noexcept;

		// screens: full-window RML documents such as the main menu or settings.
		// a screen id names a built-in screen ("main_menu", "challenge_mode",
		// "settings", ...) or one added by a mod. opening a screen routes mouse
		// and keyboard to the UI until it closes.
		bool add_screen( const char* id, const char* document );
		bool open( const char* screen );
		void close( const char* screen );
		void close_all( );
		bool showing( const char* screen ) const noexcept;

		// appended: takes a screen away. closes it if open, unloads
		// its document and forgets the id, so opening it again does nothing
		// until it is added again. adding an id that is there replaces that
		// screen the same way. false for an invalid id.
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

		// a short message in the corner; the text is copied.
		void toast( const char* text, toast_t kind = toast_t::info );

		// the HUD layer: elements drawn over gameplay, hidden in menus and while
		// loading. each element is one RML document positioned on the screen.
		bool add_hud_element( const char* id, const char* document );
		void remove_hud_element( const char* id );
		bool set_hud_element_visible( const char* id, bool visible );

		// x and y are the element's top-left corner as a fraction of the screen.
		bool set_hud_element_position( const char* id, float x, float y );

		void set_hud_visible( bool visible ) noexcept;
		bool hud_visible( ) const noexcept;

		// a stylesheet applied after the client's theme to every client
		// document, screens and HUD elements alike, current and future; removed
		// with the id. adding an id again replaces its stylesheet. paths are
		// relative to the UI folder or absolute; "/p2sr/theme/<file>" names the
		// client's theme folder from any document.
		bool add_stylesheet( const char* id, const char* path );
		void remove_stylesheet( const char* id );

		// a TrueType font face every document can use by family name.
		bool add_font( const char* path );

		// the HUD layout editor. which point of the element
		// set_hud_element_position places, as fractions of the element's own
		// size: (0, 0) its top-left corner, the default; (1, 0) its top-right;
		// (0.5, 1) the middle of its bottom edge. the UI keeps that point in
		// place when the element's content or the screen changes size.
		bool set_hud_element_anchor( const char* id, float x, float y );

		// the HUD editor's common options for any element, the
		// client's, the fullgame timer's or a mod's: scale (1 the document's
		// own size, 0.25 to 4) about the element's anchor point, so the
		// anchored point stays put; opacity (0 to 1) of everything it draws,
		// on top of its show and hide fade; and panel false strips the
		// background and border of its .hud-panel (and .tag.hud) and gives its
		// text a shadow instead. changes tween in 0.12 s like every HUD
		// change; an unchanged style costs nothing per frame. hud_element_size
		// reports the scaled size. false for an id this Ui didn't add or a
		// value out of range.
		bool set_hud_element_style( const char* id, float scale, float opacity, bool panel );

		// the element's content size (scaled by set_hud_element_style) and the
		// screen's, in pixels, as of the last frame drawn while a screen was
		// open (the editor is one). false
		// for an unknown id, or before such a frame laid the element out.
		bool hud_element_size( const char* id, float& width, float& height, float& screen_width,
		                       float& screen_height ) const;

	private:
		// ui/ui.cpp: the implementing task owns this type.
		struct impl_t;

		std::unique_ptr< impl_t > m_impl;
	};

}
