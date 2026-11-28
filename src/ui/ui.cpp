#include "ui.h"

namespace p2sr {

	// the stub until task 1.2: no backend, so nothing draws and every call is
	// a no-op that reports failure.
	struct Ui::impl_t {
	};

	Ui::~Ui( ) = default;

	Ui::Ui( ) = default;

	bool Ui::available( ) const noexcept {
		return false;
	}

	bool Ui::add_screen( const char*, const char* ) {
		return false;
	}

	bool Ui::open( const char* ) {
		return false;
	}

	void Ui::close( const char* ) {
	}

	void Ui::close_all( ) {
	}

	bool Ui::showing( const char* ) const noexcept {
		return false;
	}

	ui_model_t Ui::create_model( const char* ) {
		return invalid_model;
	}

	void Ui::destroy_model( ui_model_t ) {
	}

	bool Ui::bind_toggle( ui_model_t, const char*, bool* ) {
		return false;
	}

	bool Ui::bind_integer( ui_model_t, const char*, std::int32_t* ) {
		return false;
	}

	bool Ui::bind_decimal( ui_model_t, const char*, float* ) {
		return false;
	}

	bool Ui::bind_text( ui_model_t, const char*, char*, std::size_t ) {
		return false;
	}

	bool Ui::bind_list( ui_model_t, const char*, const ui_field_t*, std::size_t, const void*, std::size_t, const std::size_t* ) {
		return false;
	}

	bool Ui::bind_event( ui_model_t, const char*, ui_event_fn_t, void* ) {
		return false;
	}

	void Ui::dirty( ui_model_t, const char* ) {
	}

	void Ui::dirty_all( ui_model_t ) {
	}

	void Ui::toast( const char*, toast_t ) {
	}

	bool Ui::add_hud_element( const char*, const char* ) {
		return false;
	}

	void Ui::remove_hud_element( const char* ) {
	}

	bool Ui::set_hud_element_visible( const char*, bool ) {
		return false;
	}

	bool Ui::set_hud_element_position( const char*, float, float ) {
		return false;
	}

	void Ui::set_hud_visible( bool ) noexcept {
	}

	bool Ui::hud_visible( ) const noexcept {
		return false;
	}

}
