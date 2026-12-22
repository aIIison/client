#include "ui.h"

#include "ui_backend.h"

#include <algorithm>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

namespace p2sr {
	// Ui is the game thread's handle on the one UiBackend: it queues work for
	// the presenting thread and keeps what the game thread needs to answer at
	// once (which screens it opened and HUD elements it added, whether the
	// HUD is on).
	struct Ui::impl_t {
		std::vector< std::string > m_open;
		std::vector< std::string > m_hud;
		std::vector< ui_model_t >  m_models;
		bool                       m_hud_visible{ true };
	};

	namespace {
		bool valid_name( const char* text ) noexcept {
			return text && text[ 0 ];
		}

		ui_command_t command( ui_command_t::kind_t kind ) {
			ui_command_t value{ };
			value.m_kind = kind;

			return value;
		}
	}

	Ui::~Ui( ) {
		// at process exit the backend may be gone before the client.
		if( !m_impl || !UiBackend::alive( ) )
			return;

		for( const ui_model_t model : m_impl->m_models ) {
			ui_command_t destroy = command( ui_command_t::kind_t::destroy_model );
			destroy.m_model      = model;
			UiBackend::instance( ).queue( std::move( destroy ) );
		}
	}

	Ui::Ui( ) : m_impl{ std::make_unique< impl_t >( ) } {
	}

	bool Ui::available( ) const noexcept {
		return UiBackend::instance( ).attached( );
	}

	bool Ui::add_screen( const char* id, const char* document ) {
		if( !valid_name( id ) || !valid_name( document ) )
			return false;

		// an id that is there is replaced, closed if it was open.
		auto& open = m_impl->m_open;
		open.erase( std::remove( open.begin( ), open.end( ), id ), open.end( ) );
		ui_command_t add = command( ui_command_t::kind_t::add_screen );
		add.m_name       = id;
		add.m_text       = document;
		UiBackend::instance( ).queue( std::move( add ) );

		return true;
	}

	bool Ui::remove_screen( const char* id ) {
		if( !valid_name( id ) )
			return false;

		auto& open = m_impl->m_open;
		open.erase( std::remove( open.begin( ), open.end( ), id ), open.end( ) );
		ui_command_t remove = command( ui_command_t::kind_t::remove_screen );
		remove.m_name       = id;
		UiBackend::instance( ).queue( std::move( remove ) );

		return true;
	}

	bool Ui::open( const char* screen ) {
		if( !valid_name( screen ) || showing( screen ) )
			return false;

		m_impl->m_open.emplace_back( screen );
		ui_command_t open = command( ui_command_t::kind_t::open );
		open.m_name       = screen;
		UiBackend::instance( ).queue( std::move( open ) );

		return true;
	}

	void Ui::close( const char* screen ) {
		if( !valid_name( screen ) )
			return;

		auto& open = m_impl->m_open;
		open.erase( std::remove( open.begin( ), open.end( ), screen ), open.end( ) );
		ui_command_t close = command( ui_command_t::kind_t::close );
		close.m_name       = screen;
		UiBackend::instance( ).queue( std::move( close ) );
	}

	void Ui::close_all( ) {
		m_impl->m_open.clear( );
		UiBackend::instance( ).queue( command( ui_command_t::kind_t::close_all ) );
	}

	bool Ui::showing( const char* screen ) const noexcept {
		if( !screen )
			return false;

		for( const std::string& open : m_impl->m_open ) {
			if( open == screen )
				return true;
		}

		return false;
	}

	ui_model_t Ui::create_model( const char* name ) {
		if( !valid_name( name ) )
			return invalid_model;

		const ui_model_t model = UiBackend::instance( ).allocate_model( );
		if( model == invalid_model )
			return invalid_model;

		ui_command_t create = command( ui_command_t::kind_t::create_model );
		create.m_name       = name;
		create.m_model      = model;
		UiBackend::instance( ).queue( std::move( create ) );
		m_impl->m_models.push_back( model );

		return model;
	}

	void Ui::destroy_model( ui_model_t model ) {
		auto&      models = m_impl->m_models;
		const auto it     = std::find( models.begin( ), models.end( ), model );
		if( it == models.end( ) )
			return;

		models.erase( it );
		ui_command_t destroy = command( ui_command_t::kind_t::destroy_model );
		destroy.m_model      = model;
		UiBackend::instance( ).queue( std::move( destroy ) );
	}

	namespace {
		bool bind( ui_model_t model, const char* name, ui_value_t type, void* pointer, std::size_t capacity ) {
			if( model == invalid_model || !valid_name( name ) || !pointer ||
			    !UiBackend::instance( ).add_variable( model, name ) )
				return false;

			ui_command_t value = command( ui_command_t::kind_t::bind );
			value.m_model      = model;
			value.m_name       = name;
			value.m_type       = type;
			value.m_pointer    = pointer;
			value.m_capacity   = capacity;
			UiBackend::instance( ).queue( std::move( value ) );

			return true;
		}
	}

	bool Ui::bind_toggle( ui_model_t model, const char* name, bool* value ) {
		return bind( model, name, ui_value_t::toggle, value, 0 );
	}

	bool Ui::bind_integer( ui_model_t model, const char* name, std::int32_t* value ) {
		return bind( model, name, ui_value_t::integer, value, 0 );
	}

	bool Ui::bind_decimal( ui_model_t model, const char* name, float* value ) {
		return bind( model, name, ui_value_t::decimal, value, 0 );
	}

	bool Ui::bind_text( ui_model_t model, const char* name, char* buffer, std::size_t capacity ) {
		return capacity > 0 && bind( model, name, ui_value_t::text, buffer, capacity );
	}

	// a list of plain rows: every field must fit in the row and text fields
	// need a buffer. the rows stay the producer's and are read each frame the
	// list is dirty, like any bound value.
	bool Ui::bind_list( ui_model_t model, const char* name, const ui_field_t* fields, std::size_t field_count,
	                    const void* rows, std::size_t row_size, const std::size_t* row_count ) {
		if( model == invalid_model || !valid_name( name ) || !fields || field_count == 0 || !rows || row_size == 0 ||
		    !row_count )
			return false;

		ui_command_t list = command( ui_command_t::kind_t::bind_list );
		for( std::size_t index = 0; index < field_count; ++index ) {
			const ui_field_t& field = fields[ index ];
			const std::size_t size  = field.m_type == ui_value_t::toggle    ? sizeof( bool )
			                          : field.m_type == ui_value_t::integer ? sizeof( std::int32_t )
			                          : field.m_type == ui_value_t::decimal ? sizeof( float )
			                                                                : field.m_capacity;
			if( !valid_name( field.m_name ) || size == 0 || field.m_offset > row_size ||
			    size > row_size - field.m_offset )
				return false;
			list.m_fields.push_back( { field.m_name, field.m_type, field.m_offset, field.m_capacity } );
		}

		if( !UiBackend::instance( ).add_variable( model, name ) )
			return false;

		list.m_model     = model;
		list.m_name      = name;
		list.m_pointer   = const_cast< void* >( rows );
		list.m_row_size  = row_size;
		list.m_row_count = row_count;
		UiBackend::instance( ).queue( std::move( list ) );

		return true;
	}

	bool Ui::bind_event( ui_model_t model, const char* name, ui_event_fn_t callback, void* context ) {
		if( model == invalid_model || !valid_name( name ) || !callback )
			return false;

		ui_command_t event = command( ui_command_t::kind_t::bind_event );
		event.m_model      = model;
		event.m_name       = name;
		event.m_event      = callback;
		event.m_pointer    = context;
		event.m_generation = UiBackend::instance( ).model_generation( model );
		UiBackend::instance( ).queue( std::move( event ) );

		return true;
	}

	void Ui::dirty( ui_model_t model, const char* name ) {
		UiBackend::instance( ).mark_dirty( model, name );
	}

	void Ui::dirty_all( ui_model_t model ) {
		UiBackend::instance( ).mark_all_dirty( model );
	}

	void Ui::toast( const char* text, toast_t kind ) {
		if( !valid_name( text ) )
			return;

		ui_command_t toast = command( ui_command_t::kind_t::toast );
		toast.m_text       = text;
		toast.m_value      = static_cast< std::int32_t >( kind );
		UiBackend::instance( ).queue( std::move( toast ) );
	}

	bool Ui::add_hud_element( const char* id, const char* document ) {
		if( !valid_name( id ) || !valid_name( document ) )
			return false;

		ui_command_t add = command( ui_command_t::kind_t::add_hud );
		add.m_name       = id;
		add.m_text       = document;
		UiBackend::instance( ).queue( std::move( add ) );
		auto& hud = m_impl->m_hud;
		if( std::find( hud.begin( ), hud.end( ), id ) == hud.end( ) )
			hud.emplace_back( id );

		return true;
	}

	void Ui::remove_hud_element( const char* id ) {
		if( !valid_name( id ) )
			return;

		auto& hud = m_impl->m_hud;
		hud.erase( std::remove( hud.begin( ), hud.end( ), id ), hud.end( ) );
		ui_command_t remove = command( ui_command_t::kind_t::remove_hud );
		remove.m_name       = id;
		UiBackend::instance( ).queue( std::move( remove ) );
	}

	bool Ui::set_hud_element_visible( const char* id, bool visible ) {
		if( !valid_name( id ) )
			return false;

		ui_command_t show = command( ui_command_t::kind_t::hud_visible );
		show.m_name       = id;
		show.m_value      = visible ? 1 : 0;
		UiBackend::instance( ).queue( std::move( show ) );

		return true;
	}

	bool Ui::set_hud_element_position( const char* id, float x, float y ) {
		if( !valid_name( id ) || x < 0.0f || x > 1.0f || y < 0.0f || y > 1.0f )
			return false;

		ui_command_t position = command( ui_command_t::kind_t::hud_position );
		position.m_name       = id;
		position.m_x          = x;
		position.m_y          = y;
		UiBackend::instance( ).queue( std::move( position ) );

		return true;
	}

	bool Ui::add_stylesheet( const char* id, const char* path ) {
		if( !valid_name( id ) || !valid_name( path ) )
			return false;

		ui_command_t add = command( ui_command_t::kind_t::add_stylesheet );
		add.m_name       = id;
		add.m_text       = path;
		UiBackend::instance( ).queue( std::move( add ) );

		return true;
	}

	void Ui::remove_stylesheet( const char* id ) {
		if( !valid_name( id ) )
			return;

		ui_command_t remove = command( ui_command_t::kind_t::remove_stylesheet );
		remove.m_name       = id;
		UiBackend::instance( ).queue( std::move( remove ) );
	}

	bool Ui::add_font( const char* path ) {
		if( !valid_name( path ) )
			return false;

		ui_command_t add = command( ui_command_t::kind_t::add_font );
		add.m_text       = path;
		UiBackend::instance( ).queue( std::move( add ) );

		return true;
	}

	bool Ui::set_hud_element_anchor( const char* id, float x, float y ) {
		if( !valid_name( id ) || x < 0.0f || x > 1.0f || y < 0.0f || y > 1.0f )
			return false;

		ui_command_t anchor = command( ui_command_t::kind_t::hud_anchor );
		anchor.m_name       = id;
		anchor.m_x          = x;
		anchor.m_y          = y;
		UiBackend::instance( ).queue( std::move( anchor ) );

		return true;
	}

	bool Ui::set_hud_element_style( const char* id, float scale, float opacity, bool panel ) {
		// written so a NaN fails every test.
		const auto& hud = m_impl->m_hud;
		if( !valid_name( id ) || std::find( hud.begin( ), hud.end( ), id ) == hud.end( ) ||
		    !( scale >= 0.25f && scale <= 4.0f ) || !( opacity >= 0.0f && opacity <= 1.0f ) )
			return false;

		ui_command_t style = command( ui_command_t::kind_t::hud_style );
		style.m_name       = id;
		style.m_x          = scale;
		style.m_y          = opacity;
		style.m_value      = panel ? 1 : 0;
		UiBackend::instance( ).queue( std::move( style ) );

		return true;
	}

	bool Ui::hud_element_size( const char* id, float& width, float& height, float& screen_width,
	                           float& screen_height ) const {
		return valid_name( id ) && UiBackend::instance( ).hud_size( id, width, height, screen_width, screen_height );
	}

	void Ui::set_hud_visible( bool visible ) noexcept {
		m_impl->m_hud_visible = visible;
		UiBackend::instance( ).set_hud_visible( visible );
	}

	bool Ui::hud_visible( ) const noexcept {
		return m_impl->m_hud_visible;
	}
}
