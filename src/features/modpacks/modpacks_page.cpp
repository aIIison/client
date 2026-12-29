#include "modpacks_page.h"

#include "callback.h"
#include "render/ui_fonts.h"
#include "screen_input.h"
#include "settings/open_settings.h"
#include "shell.h"
#include "text.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

// the modpacks on the Mods & modpacks page: their rows, controls and keys.
namespace p2sr::modpacks {
	namespace {
		// a row as the screen reads it.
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

		// "3 materials", "1 VPK": a count with its noun.
		void append_count( std::string& text, std::size_t count, const char* one, const char* many ) {
			if( count == 0 )
				return;

			char part[ 48 ];
			std::snprintf( part, sizeof( part ), "%s%zu %s", text.empty( ) ? "" : ", ", count,
			               count == 1 ? one : many );
			text += part;
		}

		// how many of the modpacks left out the page names.
		constexpr std::size_t max_named{ 5 };

		// any name on the disk as the page shows it: cut like a row's, and with its '&' escaped, because the UI
		// shows the "&lt;" in a text as "<".
		std::string shown_name( const std::string& name ) {
			char cut[ sizeof( page_row_t::m_name ) ];
			copy_text( cut, name );

			std::string shown;
			for( const char* at = cut; *at; ++at ) {
				if( *at == '&' )
					shown += "&amp;";
				else
					shown += *at;
			}

			if( std::strlen( cut ) < name.size( ) )
				shown += "\xE2\x80\xA6";

			return shown;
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

	std::string left_out_text( const std::vector< std::string >& names ) {
		// the first few by name, the others counted.
		std::string text = "Not listed: ";
		for( std::size_t index = 0; index < names.size( ) && index < max_named; ++index )
			text += ( index ? ", " : "" ) + shown_name( names[ index ] );

		if( names.size( ) > max_named )
			text += " and " + std::to_string( names.size( ) - max_named ) + " more";

		// why, and what to do.
		text += ". A modpack's name can only have English letters, digits, spaces, _ - and ., 48 characters at most. ";
		text += names.size( ) == 1 ? "Rename it, then press Reload." : "Rename them, then press Reload.";

		return text;
	}

	std::string not_shown_text( std::size_t count ) {
		return std::to_string( count ) + ( count == 1 ? " more modpack isn't" : " more modpacks aren't" ) +
		       " shown: the list ends at " + std::to_string( ModpacksPage::max_rows ) + ".";
	}

	// -- installing --

	ModpacksPage::ModpacksPage( ) : SelfAdding{ "modpacks_page", stage_t::mods } {
		needs< settings::OpenSettings >( );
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

		const bool bound = bind_model( );

		// the list is there when the page first opens.
		sources.m_modpacks->reload( );
		refresh( );

		return bound;
	}

	bool ModpacksPage::bind_model( ) {
		model_binder_t bind{ *m_sources.m_ui, m_model, this };
		bind.list( "modpacks", row_fields, m_rows.data( ), m_count );
		bind.value( "status", m_status );
		bind.value( "notice", m_notice );
		bind.value( "folder", m_folder );
		bind.value( "busy", m_busy );
		bind.value( "watch", m_watch );
		bind.value( "focus", m_focus );
		bind.value( "focus_shown", m_focus_shown );
		bind.value( "has_left_out", m_has_left_out );
		bind.value( "has_not_shown", m_has_not_shown );
		bind.value( "left_out", m_left_out );
		bind.value( "not_shown", m_not_shown );
		bind_events( bind );

		return bind.m_bound;
	}

	void ModpacksPage::bind_events( model_binder_t& bind ) {
		bind.event< &ModpacksPage::toggle >( "toggle" );
		bind.event< &ModpacksPage::move_up >( "up" );
		bind.event< &ModpacksPage::move_down >( "down" );
		bind.event< &ModpacksPage::toggle_watch >( "watch" );
		bind.event< &ModpacksPage::reload >( "reload" );
		bind.event< &ModpacksPage::open_folder >( "open_folder" );

		// a click on a row moves the keys there, without the ring.
		bind.event< &ModpacksPage::focus >( "point" );
	}

	void ModpacksPage::move_up( std::size_t index ) {
		move( index, -1 );
	}

	void ModpacksPage::move_down( std::size_t index ) {
		move( index, 1 );
	}

	void ModpacksPage::reload( ) {
		m_sources.m_modpacks->reload( );
		refresh( );
	}

	// the search finds the switch and each modpack.
	void ModpacksPage::search_entries( std::int32_t section, const char* label, settings::search_add_fn_t add,
	                                   void* sink ) const {
		settings::search_entry_t watch{ };
		watch.m_label         = "Apply changes on their own";
		watch.m_description   = "Reloads a modpack a moment after a file in its folder changes.";
		watch.m_section       = label;
		watch.m_keywords      = "watch reload";
		watch.m_section_index = section;
		watch.m_item          = 0;
		add( sink, watch );

		for( std::size_t index = 0; index < m_count; ++index ) {
			settings::search_entry_t pack{ };
			pack.m_label         = m_rows[ index ].m_name;
			pack.m_description   = m_rows[ index ].m_detail;
			pack.m_section       = label;
			pack.m_section_index = section;
			pack.m_item          = static_cast< std::int32_t >( index ) + 1;
			add( sink, pack );
		}
	}

	void ModpacksPage::remove( ) {
		if( m_model != invalid_model )
			m_sources.m_ui->destroy_model( m_model );

		m_model = invalid_model;
		m_count = 0;
	}

	// -- the list and its controls --

	void ModpacksPage::refresh( ) {
		if( m_model == invalid_model )
			return;

		// its rows, as many as there is room for.
		const Modpacks&                   modpacks = *m_sources.m_modpacks;
		const std::vector< pack_info_t >& packs    = modpacks.packs( );
		std::size_t                       on{ };
		m_count = 0;

		for( const pack_info_t& pack : packs ) {
			on += pack.m_enabled ? 1 : 0;
			if( m_count >= max_rows )
				continue;

			page_row_t& row = m_rows[ m_count ];
			page_row( pack, row );
			row.m_index = static_cast< std::int32_t >( m_count );
			row.m_first = m_count == 0;
			row.m_last  = m_count + 1 == packs.size( ) || m_count + 1 == max_rows;

			m_names[ m_count ] = pack.m_name;
			++m_count;
		}

		refresh_notes( );

		// how many are on.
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

		// the bar, and the focus on a row that is still there.
		m_busy  = modpacks.busy( );
		m_watch = modpacks.watch_enabled( );
		if( m_focus > static_cast< std::int32_t >( m_count ) )
			m_focus = static_cast< std::int32_t >( m_count );

		m_sources.m_ui->dirty_all( m_model );
	}

	void ModpacksPage::refresh_notes( ) {
		const Modpacks& modpacks = *m_sources.m_modpacks;

		// the modpacks past the end of the list.
		const std::size_t not_shown = modpacks.packs( ).size( ) - m_count;
		m_has_not_shown             = not_shown != 0;
		if( m_has_not_shown )
			copy_text( m_not_shown, not_shown_text( not_shown ) );

		// the ones left out for their names. a name in a script the theme's fonts lack needs an OS font.
		const std::vector< std::string >& left_out = modpacks.left_out( );
		m_has_left_out                             = !left_out.empty( );
		if( m_has_left_out ) {
			copy_text( m_left_out, left_out_text( left_out ) );
			load_fallback_fonts( missing_font_scripts( m_left_out ) );
		}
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

		m_active      = true;
		m_focus       = row;
		m_focus_shown = shown;
		m_sources.m_ui->dirty( m_model, "focus" );
		m_sources.m_ui->dirty( m_model, "focus_shown" );
	}

	void ModpacksPage::release( ) {
		m_active      = false;
		m_focus_shown = false;

		if( m_model != invalid_model )
			m_sources.m_ui->dirty( m_model, "focus_shown" );
	}

	// -- the keys --

	bool ModpacksPage::key( std::int32_t key, bool shift ) {
		switch( key ) {
		case ui_key::up:
		case ui_key::home:
			if( key == ui_key::home || ( m_focus == 0 && m_focus_shown ) )
				return false;

			move_focus( key, shift );
			return true;

		case ui_key::down:
		case ui_key::end:
			move_focus( key, shift );
			return true;

		case ui_key::left:
		case ui_key::right:
		case ui_key::enter:
		case ui_key::numpad_enter:
		case ui_key::space:
			if( m_focus_shown )
				switch_focused( key );
			else
				focus( m_focus, true );

			return true;

		default:
			return true;
		}
	}

	void ModpacksPage::move_focus( std::int32_t key, bool shift ) {
		const auto         last      = static_cast< std::int32_t >( m_count );
		const std::int32_t direction = key == ui_key::up ? -1 : 1;

		// the first move only shows the ring.
		if( !m_focus_shown ) {
			focus( m_focus, true );
			return;
		}

		if( key == ui_key::end ) {
			focus( last, true );
			return;
		}

		// Shift moves the focused modpack, and the focus goes with it.
		if( shift && m_focus > 0 ) {
			if( move( static_cast< std::size_t >( m_focus - 1 ), direction ) )
				focus( std::clamp( m_focus + direction, std::int32_t{ 1 }, last ), true );

			return;
		}

		focus( std::clamp( m_focus + direction, std::int32_t{ 0 }, last ), true );
	}

	// Left turns the focused row off, Right on, the other keys switch it.
	void ModpacksPage::switch_focused( std::int32_t key ) {
		const auto pack     = static_cast< std::size_t >( m_focus - 1 );
		const bool on       = m_focus == 0 ? m_watch : m_rows[ pack ].m_enabled;
		const bool sideways = key == ui_key::left || key == ui_key::right;
		if( sideways && on == ( key == ui_key::right ) )
			return;

		if( m_focus == 0 )
			toggle_watch( );
		else
			toggle( pack );
	}
}
