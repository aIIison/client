#include "modpacks_page.h"

#include "screen_input.h"
#include "shell.h"
#include "text.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

namespace p2sr::modpacks {
	namespace {
		// the sub-sections in the navigation: the list, then how they load.
		constexpr std::int32_t load_order{ 0 };
		constexpr std::int32_t section_count{ 2 };
		constexpr const char*  section_labels[ section_count ]{ "Load order", "How they load" };

		const ui_field_t row_fields[]{
		    { "index", ui_value_t::integer, offsetof( page_row_t, m_index ), 0 },
		    { "enabled", ui_value_t::toggle, offsetof( page_row_t, m_enabled ), 0 },
		    { "first", ui_value_t::toggle, offsetof( page_row_t, m_first ), 0 },
		    { "last", ui_value_t::toggle, offsetof( page_row_t, m_last ), 0 },
		    { "name", ui_value_t::text, offsetof( page_row_t, m_name ), sizeof( page_row_t::m_name ) },
		    { "detail", ui_value_t::text, offsetof( page_row_t, m_detail ), sizeof( page_row_t::m_detail ) },
		    { "error", ui_value_t::text, offsetof( page_row_t, m_error ), sizeof( page_row_t::m_error ) },
		    { "warning", ui_value_t::text, offsetof( page_row_t, m_warning ), sizeof( page_row_t::m_warning ) },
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
			std::snprintf( part, sizeof( part ), "%s%zu %s", text.empty( ) ? "" : ", ", count,
			               count == 1 ? one : many );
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
		copy_text( row.m_error, !pack.m_run_refusal.empty( ) ? pack.m_run_refusal : pack.m_error );
		// a switched-on one that isn't allowed still loads, in every mode.
		if( run_warned( pack ) && pack.m_run_refusal.empty( ) )
			copy_text( row.m_warning, run_warning );
	}

	ModpacksPage::~ModpacksPage( ) {
		remove( );
	}

	bool ModpacksPage::install( const page_sources_t& sources ) {
		if( m_model != invalid_model )
			return true;
		if( !sources.m_ui || !sources.m_modpacks || !sources.m_off_reason )
			return false;

		m_sources = sources;
		m_rows.assign( max_rows, page_row_t{ } );
		m_names.assign( max_rows, std::string{ } );
		copy_text( m_folder, sources.m_modpacks->folder( ) );
		Ui& ui  = *sources.m_ui;
		m_model = ui.create_model( model_name );
		if( m_model == invalid_model )
			return false;

		bool bound = ui.bind_list( m_model, "modpacks", row_fields, sizeof( row_fields ) / sizeof( row_fields[ 0 ] ),
		                           m_rows.data( ), sizeof( page_row_t ), &m_count ) &&
		             ui.bind_text( m_model, "status", m_status, sizeof( m_status ) ) &&
		             ui.bind_text( m_model, "notice", m_notice, sizeof( m_notice ) ) &&
		             ui.bind_text( m_model, "folder", m_folder, sizeof( m_folder ) ) &&
		             ui.bind_toggle( m_model, "busy", &m_busy ) && ui.bind_toggle( m_model, "watch", &m_watch ) &&
		             ui.bind_integer( m_model, "focus", &m_focus ) &&
		             ui.bind_toggle( m_model, "focus_shown", &m_focus_shown );

		const auto event = [ this, &ui, &bound ]( const char* name, ui_event_fn_t callback ) {
			bound = bound && ui.bind_event( m_model, name, callback, this );
		};
		event( "toggle", []( void* context, const char* const* arguments, std::size_t count ) {
			std::size_t index{ };
			if( row_event( arguments, count, index ) )
				static_cast< ModpacksPage* >( context )->toggle( index );
		} );
		event( "up", []( void* context, const char* const* arguments, std::size_t count ) {
			std::size_t index{ };
			if( row_event( arguments, count, index ) )
				static_cast< ModpacksPage* >( context )->move( index, -1 );
		} );
		event( "down", []( void* context, const char* const* arguments, std::size_t count ) {
			std::size_t index{ };
			if( row_event( arguments, count, index ) )
				static_cast< ModpacksPage* >( context )->move( index, 1 );
		} );
		event( "watch", []( void* context, const char* const*, std::size_t ) {
			static_cast< ModpacksPage* >( context )->toggle_watch( );
		} );
		event( "reload", []( void* context, const char* const*, std::size_t ) {
			auto& page = *static_cast< ModpacksPage* >( context );
			page.m_sources.m_modpacks->reload( );
			page.refresh( );
		} );
		event( "open_folder", []( void* context, const char* const*, std::size_t ) {
			static_cast< ModpacksPage* >( context )->open_folder( );
		} );
		// a click on a row moves the keys there, without the ring.
		event( "point", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t row{ };
			if( argument_number( arguments, count, row ) )
				static_cast< ModpacksPage* >( context )->focus( row, false );
		} );
		event( "key", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t key{ };
			std::int32_t shift{ };
			argument_number( arguments, count, shift, 1 );
			if( argument_number( arguments, count, key ) )
				static_cast< ModpacksPage* >( context )->key( key, shift != 0 );
		} );
		event( "editing", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t editing{ };
			argument_number( arguments, count, editing );
			static_cast< ModpacksPage* >( context )->m_editing = editing != 0;
		} );
		event( "close", []( void* context, const char* const*, std::size_t ) {
			static_cast< ModpacksPage* >( context )->close( );
		} );

		// the page sits in Settings' navigation and search, which its
		// document shows too; the search finds the switch and each modpack.
		if( settings::SettingsScreen* settings = sources.m_settings ) {
			bound = bound && settings->bind_navigation( m_model ) && settings->bind_search( m_model ) &&
			        settings->add_page( page_id, "Modpacks", screen_id ) &&
			        settings->set_page_sections( page_id, section_count );

			settings::search_source_t search{ };
			search.m_entries = []( void* context, settings::search_add_fn_t add, void* sink ) {
				const ModpacksPage& page  = *static_cast< ModpacksPage* >( context );
				const char*         order = section_labels[ load_order ];
				add( sink,
				     { "Apply changes on their own", "Reloads a modpack a moment after a file in its folder changes.",
				       order, "watch reload", load_order, 0 } );
				for( std::size_t index = 0; index < page.m_count; ++index )
					add( sink, { page.m_rows[ index ].m_name, page.m_rows[ index ].m_detail, order, nullptr, load_order,
					             static_cast< std::int32_t >( index ) + 1 } );
			};
			search.m_show = []( void* context, std::int32_t section, std::int32_t item ) {
				ModpacksPage&      page  = *static_cast< ModpacksPage* >( context );
				const std::int32_t index = page.page_index( );
				if( index < 0 || !page.m_sources.m_settings->show( index, section ) )
					return false;
				page.focus( item, true );
				return true;
			};
			search.m_context = this;
			bound            = bound && settings->add_search_source( page_id, search );
		}

		bound = bound && ui.add_screen( screen_id, document );
		// the list is there when the page first opens.
		sources.m_modpacks->reload( );
		refresh( );

		return bound;
	}

	void ModpacksPage::remove( ) {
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
			copy_text( m_notice, "The first modpack in the list wins where two hold the same file. Reload applies what "
			                     "changed without restarting the game." );
		m_busy  = modpacks.busy( );
		m_watch = modpacks.watch_enabled( );
		if( m_focus > static_cast< std::int32_t >( m_count ) )
			m_focus = static_cast< std::int32_t >( m_count );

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

	bool ModpacksPage::open_folder( ) {
		// the scan makes the folder when it first reads it.
		return os::open_folder( m_folder );
	}

	void ModpacksPage::focus( std::int32_t row, bool shown ) {
		if( m_model == invalid_model || row < 0 || row > static_cast< std::int32_t >( m_count ) )
			return;

		m_focus       = row;
		m_focus_shown = shown;
		m_sources.m_ui->dirty( m_model, "focus" );
		m_sources.m_ui->dirty( m_model, "focus_shown" );
	}

	void ModpacksPage::key( std::int32_t key, bool shift ) {
		settings::SettingsScreen* settings  = m_sources.m_settings;
		const bool                searching = settings && settings->search( ).searching( );
		if( key == ui_key::escape ) {
			if( searching )
				settings->end_search( );
			else
				close( );
			return;
		}

		// the search field's keys are its own, and the search lists its matches.
		if( m_editing || searching )
			return;
		if( key == ui_key::page_up || key == ui_key::page_down ) {
			turn( key == ui_key::page_up ? -1 : 1 );
			return;
		}
		// the other keys act on the load order's rows.
		const auto last = static_cast< std::int32_t >( m_count );
		const auto pack = static_cast< std::size_t >( m_focus - 1 );
		switch( key ) {
		case ui_key::up:
		case ui_key::down:
		case ui_key::home:
		case ui_key::end: {
			const std::int32_t direction = key == ui_key::up || key == ui_key::home ? -1 : 1;
			// Shift moves the focused modpack, and the focus goes with it.
			if( shift && ( key == ui_key::up || key == ui_key::down ) && m_focus_shown && m_focus > 0 ) {
				if( move( pack, direction ) )
					focus( std::clamp( m_focus + direction, std::int32_t{ 1 }, last ), true );
				return;
			}
			std::int32_t row = m_focus;
			if( m_focus_shown )
				row = key == ui_key::home  ? 0
				      : key == ui_key::end ? last
				                           : std::clamp( m_focus + direction, std::int32_t{ 0 }, last );
			focus( row, true );
			return;
		}
		case ui_key::left:
		case ui_key::right:
		case ui_key::enter:
		case ui_key::numpad_enter:
		case ui_key::space: {
			if( !m_focus_shown ) {
				focus( m_focus, true );
				return;
			}
			const bool on   = m_focus == 0 ? m_watch : m_rows[ pack ].m_enabled;
			const bool flip = ( key != ui_key::left && key != ui_key::right ) || on != ( key == ui_key::right );
			if( flip && m_focus == 0 )
				toggle_watch( );
			else if( flip )
				toggle( pack );
			return;
		}
		default:
			return;
		}
	}

	std::int32_t ModpacksPage::page_index( ) const noexcept {
		const settings::SettingsScreen* settings = m_sources.m_settings;
		for( std::size_t index = 0; settings && index < settings->page_count( ); ++index ) {
			if( std::strcmp( settings->pages( )[ index ].m_id, page_id ) == 0 )
				return static_cast< std::int32_t >( index );
		}

		return -1;
	}

	void ModpacksPage::turn( std::int32_t direction ) {
		settings::SettingsScreen* settings = m_sources.m_settings;
		if( !settings )
			return;

		// the sub-sections scroll into view first, then the page before (at
		// its last sub-section) or after.
		const std::int32_t section = settings->subsection( m_model ) + direction;
		if( section >= 0 && section < section_count ) {
			settings->set_subsection( m_model, section );
			focus( 0, section == load_order );
			return;
		}
		settings->turn_from( page_id, direction );
	}

	void ModpacksPage::close( ) {
		m_focus_shown = false;
		if( m_model != invalid_model )
			m_sources.m_ui->close( screen_id );
	}
}
