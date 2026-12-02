#include "modpacks_page.h"

#include "screen_input.h"
#include "text.h"

#include <cstdio>

namespace p2sr::modpacks {
	namespace {
		// RmlUi's KeyIdentifier for Escape, as RML hands it over.
		constexpr std::int32_t ui_escape = 81;

		const ui_field_t row_fields[]{
		    { "index", ui_value_t::integer, offsetof( page_row_t, m_index ), 0 },
		    { "enabled", ui_value_t::toggle, offsetof( page_row_t, m_enabled ), 0 },
		    { "first", ui_value_t::toggle, offsetof( page_row_t, m_first ), 0 },
		    { "last", ui_value_t::toggle, offsetof( page_row_t, m_last ), 0 },
		    { "name", ui_value_t::text, offsetof( page_row_t, m_name ), sizeof( page_row_t::m_name ) },
		    { "detail", ui_value_t::text, offsetof( page_row_t, m_detail ), sizeof( page_row_t::m_detail ) },
		    { "error", ui_value_t::text, offsetof( page_row_t, m_error ), sizeof( page_row_t::m_error ) },
		};

		// a row event's first argument: the row's index.
		bool row_event( const char* const* arguments, std::size_t count, std::size_t& index ) noexcept {
			std::int32_t value{ };
			if( !argument_number( arguments, count, value ) || value < 0 )
				return false;

			index = static_cast< std::size_t >( value );
			return true;
		}

		// "3 materials", "1 VPK": a count with its noun.
		void append_count( std::string& text, std::size_t count, const char* one, const char* many ) {
			if( count == 0 )
				return;

			char part[ 48 ];
			std::snprintf( part, sizeof( part ), "%s%zu %s", text.empty( ) ? "" : ", ", count, count == 1 ? one : many );
			text += part;
		}
	}

	void page_row( const pack_info_t& pack, page_row_t& row ) noexcept {
		row           = { };
		row.m_enabled = pack.m_enabled;
		copy_text( row.m_name, pack.m_name );

		std::string detail;
		append_count( detail, pack.m_materials, "material file", "material files" );
		append_count( detail, pack.m_models, "model file", "model files" );
		append_count( detail, pack.m_sounds, "sound file", "sound files" );
		append_count( detail, pack.m_vpks, "VPK", "VPKs" );
		append_count( detail, pack.m_unused, "other file not loaded", "other files not loaded" );
		copy_text( row.m_detail, detail.empty( ) ? "Empty: nothing in the game's layout" : detail.c_str( ) );
		// a refused pack is never mounted: that is the reason to show.
		copy_text( row.m_error, pack.m_refusal.empty( ) ? pack.m_error : pack.m_refusal );
	}

	ModpacksPage::~ModpacksPage( ) {
		remove( );
	}

	bool ModpacksPage::install( const page_sources_t& sources ) {
		if( m_model != invalid_model )
			return true;
		if( !sources.m_ui || !sources.m_events || !sources.m_modpacks || !sources.m_off_reason )
			return false;

		m_sources = sources;
		m_rows.assign( max_rows, page_row_t{ } );
		m_names.assign( max_rows, std::string{ } );
		copy_text( m_folder, sources.m_modpacks->folder( ) );
		Ui& ui  = *sources.m_ui;
		m_model = ui.create_model( model_name );
		if( m_model == invalid_model )
			return false;

		bool bound = ui.bind_list( m_model, "modpacks", row_fields, sizeof( row_fields ) / sizeof( row_fields[ 0 ] ), m_rows.data( ), sizeof( page_row_t ), &m_count ) &&
		             ui.bind_text( m_model, "status", m_status, sizeof( m_status ) ) && ui.bind_text( m_model, "notice", m_notice, sizeof( m_notice ) ) &&
		             ui.bind_text( m_model, "folder", m_folder, sizeof( m_folder ) ) && ui.bind_toggle( m_model, "busy", &m_busy ) &&
		             ui.bind_toggle( m_model, "watch", &m_watch );

		const auto event = [ this, &ui, &bound ]( const char* name, ui_event_fn_t callback ) {
			bound = bound && ui.bind_event( m_model, name, callback, this );
		};
		// RmlUi runs these on the thread that presents: each only queues its
		// request for the game thread (page_requests.h, #488).
		event( "toggle", []( void* context, const char* const* arguments, std::size_t count ) {
			std::size_t index{ };
			if( row_event( arguments, count, index ) )
				static_cast< ModpacksPage* >( context )->request( { page_action_t::toggle, index, 0 } );
		} );
		event( "up", []( void* context, const char* const* arguments, std::size_t count ) {
			std::size_t index{ };
			if( row_event( arguments, count, index ) )
				static_cast< ModpacksPage* >( context )->request( { page_action_t::move, index, -1 } );
		} );
		event( "down", []( void* context, const char* const* arguments, std::size_t count ) {
			std::size_t index{ };
			if( row_event( arguments, count, index ) )
				static_cast< ModpacksPage* >( context )->request( { page_action_t::move, index, 1 } );
		} );
		event( "watch", []( void* context, const char* const*, std::size_t ) {
			static_cast< ModpacksPage* >( context )->request( { page_action_t::watch, 0, 0 } );
		} );
		event( "reload", []( void* context, const char* const*, std::size_t ) {
			static_cast< ModpacksPage* >( context )->request( { page_action_t::reload, 0, 0 } );
		} );
		event( "key", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t key{ };
			if( argument_number( arguments, count, key ) && key == ui_escape )
				static_cast< ModpacksPage* >( context )->close( );
		} );
		event( "close", []( void* context, const char* const*, std::size_t ) {
			static_cast< ModpacksPage* >( context )->close( );
		} );

		// the page sits in Settings' navigation, which its document shows too.
		if( settings::SettingsScreen* settings = sources.m_settings )
			bound = bound && settings->bind_navigation( m_model ) && settings->add_page( page_id, "Modpacks", screen_id );

		bound       = bound && ui.add_screen( screen_id, document );
		m_listening = bound && sources.m_events->add_listener< frame_event_t >( &on_frame, this );
		bound       = bound && m_listening;
		// the list is there when the page first opens.
		sources.m_modpacks->reload( );
		refresh( );

		return bound;
	}

	void ModpacksPage::remove( ) {
		if( m_listening )
			m_sources.m_events->remove_listener< frame_event_t >( &on_frame, this );
		m_listening = false;
		// a click still queued has nothing left to act on.
		m_requests.take( );
		if( m_model != invalid_model ) {
			if( m_sources.m_settings )
				m_sources.m_settings->unbind_navigation( m_model );
			m_sources.m_ui->close( screen_id );
			m_sources.m_ui->destroy_model( m_model );
		}
		m_model = invalid_model;
		m_count = 0;
	}

	void ModpacksPage::refresh( ) {
		if( m_model == invalid_model )
			return;

		const Modpacks&                   modpacks = *m_sources.m_modpacks;
		const std::vector< pack_info_t >& packs    = modpacks.packs( );
		std::size_t                       on{ };
		m_count = 0;
		for( const pack_info_t& pack : packs ) {
			if( m_count >= max_rows )
				break;

			page_row( pack, m_rows[ m_count ] );
			m_rows[ m_count ].m_index = static_cast< std::int32_t >( m_count );
			m_rows[ m_count ].m_first = m_count == 0;
			m_rows[ m_count ].m_last  = m_count + 1 == packs.size( ) || m_count + 1 == max_rows;
			m_names[ m_count ]        = pack.m_name;
			on += pack.m_enabled ? 1 : 0;
			++m_count;
		}

		if( packs.empty( ) )
			copy_text( m_status, "No modpacks" );
		else
			std::snprintf( m_status, sizeof( m_status ), "%zu of %zu on", on, packs.size( ) );

		// why nothing is mounted, else what the last change did, else how it works.
		const char* off = m_sources.m_off_reason( m_sources.m_context );
		if( off )
			copy_text( m_notice, off );
		else if( !modpacks.state_text( ).empty( ) )
			copy_text( m_notice, modpacks.state_text( ) );
		else
			copy_text( m_notice, "The first modpack in the list wins where two hold the same file. Reload applies what changed without a restart." );
		m_busy  = modpacks.busy( );
		m_watch = modpacks.watch_enabled( );

		m_sources.m_ui->dirty_all( m_model );
	}

	bool ModpacksPage::toggle( std::size_t index ) {
		if( index >= m_count )
			return false;

		const bool done = m_sources.m_modpacks->set_pack_enabled( m_names[ index ], !m_rows[ index ].m_enabled );
		refresh( );
		return done;
	}

	void ModpacksPage::toggle_watch( ) {
		m_sources.m_modpacks->set_watch_enabled( !m_sources.m_modpacks->watch_enabled( ) );
		refresh( );
	}

	bool ModpacksPage::move( std::size_t index, int places ) {
		if( index >= m_count )
			return false;

		const bool done = m_sources.m_modpacks->move_pack( m_names[ index ], places );
		refresh( );
		return done;
	}

	void ModpacksPage::on_frame( void* context, const frame_event_t& ) {
		auto& page = *static_cast< ModpacksPage* >( context );
		if( !page.m_requests.pending( ) )
			return;

		for( const page_request_t& request : page.m_requests.take( ) ) {
			switch( request.m_action ) {
			case page_action_t::toggle:
				page.toggle( request.m_index );
				break;
			case page_action_t::move:
				page.move( request.m_index, request.m_places );
				break;
			case page_action_t::watch:
				page.toggle_watch( );
				break;
			case page_action_t::reload:
				page.m_sources.m_modpacks->reload( );
				page.refresh( );
				break;
			}
		}
	}

	void ModpacksPage::close( ) {
		if( m_model != invalid_model )
			m_sources.m_ui->close( screen_id );
	}
}
