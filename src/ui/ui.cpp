#include "ui.h"

#include "ui_backend.h"

#include <algorithm>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

namespace p2sr {
	// Ui is the game thread's handle on the one UiBackend: it queues work for the presenting thread and keeps what the
	// game thread needs to answer at once (which screens it opened and HUD elements it added, whether the HUD is on).
	struct Ui::impl_t {
		std::vector< std::string > m_open;
		std::vector< std::string > m_hud;
		std::vector< ui_model_t >  m_models;
		bool                       m_hud_visible{ true };
		print_fn_t                 m_told{ };
		void*                      m_told_context{ };
	};

	namespace {
		bool valid_name( const char* text ) noexcept {
			return text && text[ 0 ];
		}

		// a command about what name names.
		ui_command_t command( ui_command_t::kind_t kind, const char* name = "" ) {
			ui_command_t value{ };
			value.m_kind = kind;
			value.m_name = name;

			return value;
		}

		void send( ui_command_t command ) {
			UiBackend::instance( ).queue( std::move( command ) );
		}

		void send_destroy( ui_model_t model ) {
			ui_command_t destroy = command( ui_command_t::kind_t::destroy_model );
			destroy.m_model      = model;
			send( std::move( destroy ) );
		}

		void forget( std::vector< std::string >& ids, const char* id ) {
			ids.erase( std::remove( ids.begin( ), ids.end( ), id ), ids.end( ) );
		}

		// a share of the screen or of an element.
		bool out_of_range( float share ) noexcept {
			return share < 0.0f || share > 1.0f;
		}
	}

	Ui::~Ui( ) {
		// at process exit the backend may be gone before the client.
		if( !m_impl || !UiBackend::alive( ) )
			return;

		for( const ui_model_t model : m_impl->m_models )
			send_destroy( model );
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
		forget( m_impl->m_open, id );

		ui_command_t add = command( ui_command_t::kind_t::add_screen, id );
		add.m_text       = document;
		send( std::move( add ) );

		return true;
	}

	bool Ui::remove_screen( const char* id ) {
		if( !valid_name( id ) )
			return false;

		forget( m_impl->m_open, id );
		send( command( ui_command_t::kind_t::remove_screen, id ) );

		return true;
	}

	bool Ui::open( const char* screen ) {
		if( !valid_name( screen ) || showing( screen ) )
			return false;

		m_impl->m_open.emplace_back( screen );
		send( command( ui_command_t::kind_t::open, screen ) );

		return true;
	}

	void Ui::close( const char* screen ) {
		if( !valid_name( screen ) )
			return;

		forget( m_impl->m_open, screen );
		send( command( ui_command_t::kind_t::close, screen ) );
	}

	void Ui::close_all( ) {
		m_impl->m_open.clear( );
		send( command( ui_command_t::kind_t::close_all ) );
	}

	bool Ui::showing( const char* screen ) const noexcept {
		return screen && listed( m_impl->m_open, screen );
	}

	ui_model_t Ui::create_model( const char* name ) {
		if( !valid_name( name ) )
			return invalid_model;

		// its slot is taken now, so it can be bound to before it is built.
		const ui_model_t model = UiBackend::instance( ).allocate_model( );
		if( model == invalid_model )
			return invalid_model;

		ui_command_t create = command( ui_command_t::kind_t::create_model, name );
		create.m_model      = model;
		send( std::move( create ) );
		m_impl->m_models.push_back( model );

		return model;
	}

	void Ui::destroy_model( ui_model_t model ) {
		auto&      models = m_impl->m_models;
		const auto it     = std::find( models.begin( ), models.end( ), model );
		if( it == models.end( ) )
			return;

		models.erase( it );
		send_destroy( model );
	}

	namespace {
		bool bind( ui_model_t model, const char* name, ui_value_t type, void* pointer, std::size_t capacity ) {
			if( model == invalid_model || !valid_name( name ) || !pointer )
				return false;

			if( !UiBackend::instance( ).add_variable( model, name ) )
				return false;

			ui_command_t value = command( ui_command_t::kind_t::bind, name );
			value.m_model      = model;
			value.m_type       = type;
			value.m_pointer    = pointer;
			value.m_capacity   = capacity;
			send( std::move( value ) );

			return true;
		}

		// how many bytes of the row a field takes.
		std::size_t field_size( const ui_field_t& field ) noexcept {
			switch( field.m_type ) {
			case ui_value_t::toggle:
				return sizeof( bool );
			case ui_value_t::integer:
				return sizeof( std::int32_t );
			case ui_value_t::decimal:
				return sizeof( float );
			default:
				return field.m_capacity;
			}
		}

		// a field with a name that lies inside its row.
		bool valid_field( const ui_field_t& field, std::size_t row_size ) noexcept {
			const std::size_t size = field_size( field );
			if( !valid_name( field.m_name ) || size == 0 )
				return false;

			return field.m_offset <= row_size && size <= row_size - field.m_offset;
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
		if( model == invalid_model || !valid_name( name ) )
			return false;

		const bool has_fields = fields && field_count > 0;
		const bool has_rows   = rows && row_size > 0 && row_count;
		if( !has_fields || !has_rows )
			return false;

		// what a row looks like, with the names copied.
		ui_command_t list = command( ui_command_t::kind_t::bind_list, name );

		for( std::size_t index = 0; index < field_count; ++index ) {
			const ui_field_t& field = fields[ index ];
			if( !valid_field( field, row_size ) )
				return false;

			list.m_fields.push_back( { field.m_name, field.m_type, field.m_offset, field.m_capacity } );
		}

		if( !UiBackend::instance( ).add_variable( model, name ) )
			return false;

		// the rows are only read; the command carries every kind's pointer as a plain one.
		list.m_model     = model;
		list.m_pointer   = const_cast< void* >( rows );
		list.m_row_size  = row_size;
		list.m_row_count = row_count;
		send( std::move( list ) );

		return true;
	}

	bool Ui::bind_event( ui_model_t model, const char* name, ui_event_fn_t callback, void* context ) {
		if( model == invalid_model || !valid_name( name ) || !callback )
			return false;

		ui_command_t event = command( ui_command_t::kind_t::bind_event, name );
		event.m_model      = model;
		event.m_event      = callback;
		event.m_pointer    = context;
		event.m_generation = UiBackend::instance( ).model_generation( model );
		send( std::move( event ) );

		return true;
	}

	void Ui::dirty( ui_model_t model, const char* name ) {
		UiBackend::instance( ).mark_dirty( model, name );
	}

	void Ui::dirty_all( ui_model_t model ) {
		UiBackend::instance( ).mark_all_dirty( model );
	}

	void Ui::fade_in_picture( ) {
		send( command( ui_command_t::kind_t::fade_in_picture ) );
	}

	void Ui::hold_picture( bool held ) {
		ui_command_t hold = command( ui_command_t::kind_t::hold_picture );
		hold.m_value      = held ? 1 : 0;
		send( std::move( hold ) );
	}

	void Ui::toast( const char* text, toast_t kind ) {
		if( !valid_name( text ) )
			return;

		ui_command_t toast = command( ui_command_t::kind_t::toast );
		toast.m_text       = text;
		toast.m_value      = static_cast< std::int32_t >( kind );
		send( std::move( toast ) );

		if( m_impl->m_told )
			m_impl->m_told( m_impl->m_told_context, text );
	}

	void Ui::tell_toasts( print_fn_t print, void* context ) noexcept {
		m_impl->m_told         = print;
		m_impl->m_told_context = context;
	}

	void Ui::progress( const char* text, float share ) {
		ui_command_t progress = command( ui_command_t::kind_t::progress );
		progress.m_text       = text ? text : "";
		progress.m_x          = share;
		send( std::move( progress ) );
	}

	bool Ui::add_hud_element( const char* id, const char* document ) {
		if( !valid_name( id ) || !valid_name( document ) )
			return false;

		ui_command_t add = command( ui_command_t::kind_t::add_hud, id );
		add.m_text       = document;
		send( std::move( add ) );

		if( !listed( m_impl->m_hud, id ) )
			m_impl->m_hud.emplace_back( id );

		return true;
	}

	void Ui::remove_hud_element( const char* id ) {
		if( !valid_name( id ) )
			return;

		forget( m_impl->m_hud, id );
		send( command( ui_command_t::kind_t::remove_hud, id ) );
	}

	bool Ui::set_hud_element_visible( const char* id, bool visible ) {
		if( !valid_name( id ) )
			return false;

		ui_command_t show = command( ui_command_t::kind_t::hud_visible, id );
		show.m_value      = visible ? 1 : 0;
		send( std::move( show ) );

		return true;
	}

	bool Ui::set_hud_element_position( const char* id, float x, float y ) {
		if( !valid_name( id ) || out_of_range( x ) || out_of_range( y ) )
			return false;

		ui_command_t position = command( ui_command_t::kind_t::hud_position, id );
		position.m_x          = x;
		position.m_y          = y;
		send( std::move( position ) );

		return true;
	}

	bool Ui::add_stylesheet( const char* id, const char* path ) {
		if( !valid_name( id ) || !valid_name( path ) )
			return false;

		ui_command_t add = command( ui_command_t::kind_t::add_stylesheet, id );
		add.m_text       = path;
		send( std::move( add ) );

		return true;
	}

	void Ui::remove_stylesheet( const char* id ) {
		if( !valid_name( id ) )
			return;

		send( command( ui_command_t::kind_t::remove_stylesheet, id ) );
	}

	bool Ui::add_font( const char* path ) {
		if( !valid_name( path ) )
			return false;

		ui_command_t add = command( ui_command_t::kind_t::add_font );
		add.m_text       = path;
		send( std::move( add ) );

		return true;
	}

	bool Ui::set_hud_element_anchor( const char* id, float x, float y ) {
		if( !valid_name( id ) || out_of_range( x ) || out_of_range( y ) )
			return false;

		ui_command_t anchor = command( ui_command_t::kind_t::hud_anchor, id );
		anchor.m_x          = x;
		anchor.m_y          = y;
		send( std::move( anchor ) );

		return true;
	}

	bool Ui::set_hud_element_style( const char* id, float scale, float opacity, bool panel ) {
		if( !valid_name( id ) || !listed( m_impl->m_hud, id ) )
			return false;

		// written so a NaN fails.
		const bool scale_valid   = scale >= 0.25f && scale <= 4.0f;
		const bool opacity_valid = opacity >= 0.0f && opacity <= 1.0f;
		if( !scale_valid || !opacity_valid )
			return false;

		ui_command_t style = command( ui_command_t::kind_t::hud_style, id );
		style.m_x          = scale;
		style.m_y          = opacity;
		style.m_value      = panel ? 1 : 0;
		send( std::move( style ) );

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
