#include "config_impl.h"

#include "clock.h"
#include "files.h"
#include "folders.h"

#include <algorithm>
#include <cstring>
#include <system_error>
#include <utility>

// the settings' files: loading settings.ini and state.ini (or, once, the old config.ini), writing their
// text, and the worker thread that puts it on disk.

namespace p2sr {
	namespace {
		namespace fs = std::filesystem;

		// the client's settings that are gone: the file's lines for them are dropped as it loads, so the
		// next save leaves them out.
		constexpr const char* retired_settings[]{
		    "instant_savestates",  // instant savestates are for one game, never a setting
		    "split_loop_start",    // the segment loops are gone
		    "split_loop_end",
		    "recorded_partner_pings",  // the partner always pings and taunts where its runner did
		    "viewsnaps.saved",         // held_values has them
		    "feature_cm_timer",        // the two timers are always on
		    "feature_autosplitter",
		    "feature_newer_dxvk",  // the client always draws through its own DXVK
		};

		// legacy lines that no setting claims are written under this heading.
		constexpr const char* unsorted_section{ "other" };

		// where settings.ini lists what the order doesn't place: the client's own settings after every
		// placed one (a placed rank has 32 bits), then the mods'.
		constexpr std::uint64_t unplaced_rank{ 1ull << 32 };
		constexpr std::uint64_t mod_rank{ 2ull << 32 };

		bool retired( const std::string& name ) noexcept {
			return std::any_of( std::begin( retired_settings ), std::end( retired_settings ),
			                    [ & ]( const char* setting ) { return name == setting; } );
		}

		void add_once( std::vector< std::string >& list, const std::string& text ) {
			if( std::find( list.begin( ), list.end( ), text ) == list.end( ) )
				list.push_back( text );
		}

		// a copy of a file with lines that didn't read, made once per content: <file>.bad-<unix time>.
		// returns the copy's name.
		std::string keep_bad_copy( const fs::path& file, const std::string& text ) {
			const std::string prefix = file.filename( ).u8string( ) + ".bad-";
			std::error_code   error;

			// is there a copy with this content already?
			for( fs::directory_iterator entry{ file.parent_path( ), error }, end; !error && entry != end;
			     entry.increment( error ) ) {
				const std::string name = path_text( entry->path( ).filename( ) );
				if( name.rfind( prefix, 0 ) != 0 )
					continue;

				std::string other;
				if( read_file( path_text( entry->path( ) ), other ) && other == text )
					return name;
			}

			// no: make one.
			const std::string name = prefix + std::to_string( unix_time( ) );
			write_file( ( file.parent_path( ) / fs::u8path( name ) ).u8string( ), text );

			return name;
		}

		// the place for the old file in backups/: config-v<version>.ini, then -2, -3 for later migrations.
		fs::path backup_path( const fs::path& folder, std::uint32_t version ) {
			const fs::path    backups = folder / config_backup_folder;
			const std::string stem    = "config-v" + std::to_string( version );
			std::error_code   error;

			for( int number = 1;; ++number ) {
				const std::string suffix = number > 1 ? "-" + std::to_string( number ) : std::string{ };
				const fs::path    path   = backups / fs::u8path( stem + suffix + ".ini" );
				if( !fs::exists( path, error ) )
					return path;
			}
		}
	}

	// -- loading --

	bool Config::load( const char* folder ) {
		if( !folder || !folder[ 0 ] )
			return false;

		// let a save in flight finish before its files are read.
		impl_t& impl = *m_impl;
		impl.wait_idle( );

		// forget what the last load found out.
		impl.m_folder    = fs::u8path( folder );
		impl.m_read_only = false;
		impl.m_dirty     = false;
		impl.m_migrate   = false;
		impl.m_skipped.clear( );

		// settings.ini once it exists; until then the old config.ini.
		std::vector< impl_t::kept_line_t > lines;
		std::error_code                    error;
		bool                               usable = true;

		const bool gone   = !fs::exists( impl.m_folder / settings_file_name, error ) && !error;
		const bool legacy = fs::exists( impl.m_folder / config_file_name, error ) || error;

		if( gone && legacy )
			usable = impl.read_legacy( lines );
		else {
			usable = impl.read_ini( settings_file_name, settings_file_version, impl_t::origin_t::settings, lines );
			usable = impl.read_ini( state_file_name, state_file_version, impl_t::origin_t::state, lines ) && usable;
		}

		// use what was read, also when a file had problems.
		impl.apply_document( std::move( lines ) );

		return usable;
	}

	// reads settings.ini or state.ini into lines. false when the file exists but can't be used: unreadable
	// (then nothing is written), newer (read, never written) or not a settings file (moved aside).
	bool Config::impl_t::read_ini( const char* name, std::uint32_t newest, origin_t origin,
	                               std::vector< kept_line_t >& lines ) {
		const fs::path   file = m_folder / name;
		std::string      text;
		const own_file_t found = read_own_file( file.u8string( ), text );

		// no file yet: everything is at its default.
		if( found == own_file_t::missing )
			return true;

		// a file that is there but can't be read must not be written over.
		if( found == own_file_t::locked ) {
			m_read_only = true;
			return false;
		}

		// something else than a settings file makes room for a new one.
		ini_document_t    document{ };
		const ini_parse_t parsed = parse_ini( text, newest, origin == origin_t::state, document );
		if( parsed == ini_parse_t::unusable ) {
			move_aside( file.u8string( ) );
			return false;
		}

		for( ini_line_t& line : document.m_lines )
			lines.push_back( { std::move( line ), origin } );

		// a newer client's file is used as far as it reads, and left alone.
		if( parsed == ini_parse_t::newer ) {
			m_read_only = true;
			return false;
		}

		if( document.m_skipped.empty( ) )
			return true;

		// lines that didn't read are left out of the next save; the file as it was is kept beside it.
		const std::string copy = keep_bad_copy( file, text );

		for( const ini_problem_t& problem : document.m_skipped )
			m_skipped.push_back( std::string{ name } + " line " + std::to_string( problem.m_line ) + ": " +
			                     problem.m_reason + "; the file as it was is kept as " + copy );

		m_dirty = true;

		return true;
	}

	// reads the old config.ini, once, into lines the first save moves.
	bool Config::impl_t::read_legacy( std::vector< kept_line_t >& lines ) {
		// no old file: a first start.
		const fs::path   file = m_folder / config_file_name;
		std::string      text;
		const own_file_t found = read_own_file( file.u8string( ), text );

		if( found == own_file_t::missing )
			return true;

		// a file that is there but can't be read must not be written over.
		if( found == own_file_t::locked ) {
			m_read_only = true;
			return false;
		}

		// a newer client's file is left alone.
		config_document_t    document{ };
		const config_parse_t parsed = parse_config( text, document );
		if( parsed == config_parse_t::newer ) {
			m_read_only = true;
			return false;
		}

		// a corrupt one is kept beside the new ones, so a hand edit isn't lost.
		if( parsed == config_parse_t::malformed ) {
			move_aside( file.u8string( ) );
			return false;
		}

		for( config_line_t& line : document.m_lines ) {
			kept_line_t& kept    = lines.emplace_back( );
			kept.m_line.m_name   = std::move( line.m_name );
			kept.m_line.m_value  = std::move( line.m_value );
			kept.m_line.m_quoted = line.m_quoted;
			kept.m_origin        = origin_t::legacy;
		}

		// the next save writes the two new files and moves this one.
		m_migrate        = true;
		m_dirty          = true;
		m_legacy_version = document.m_version;

		return true;
	}

	// replaces every value with the files' (or the defaults, for no lines) and tells listeners what changed.
	void Config::impl_t::apply_document( std::vector< kept_line_t > lines ) {
		// remember what every setting reads as now.
		std::vector< std::string > before;
		before.reserve( m_entries.size( ) );

		for( const entry_t& entry : m_entries )
			before.push_back( active( entry ) );

		// drop the lines of settings that are gone.
		lines.erase( std::remove_if( lines.begin( ), lines.end( ),
		                             []( const kept_line_t& kept ) { return retired( kept.m_line.m_name ); } ),
		             lines.end( ) );

		// keep the lines whose setting isn't added yet.
		m_unknown.clear( );

		for( const kept_line_t& kept : lines ) {
			const std::string& name = kept.m_line.m_name;

			const auto has_name = [ & ]( const entry_t& entry ) { return name == entry.m_info.m_name; };
			if( std::none_of( m_entries.begin( ), m_entries.end( ), has_name ) )
				m_unknown.push_back( kept );
		}

		// give every setting its own lines.
		for( entry_t& entry : m_entries ) {
			reset_entry( entry );
			apply_lines( entry, lines );
			m_dirty = m_dirty || misplaced( entry, lines );
		}

		// tell the listeners once every value is in place.
		for( std::size_t index = 0; index < m_entries.size( ); ++index )
			if( active( m_entries[ index ] ) != before[ index ] )
				notify( static_cast< setting_id_t >( index ) );
	}

	// the value read as text, to tell whether a load changed it.
	std::string Config::impl_t::active( const entry_t& entry ) {
		return stores_text( entry.m_info ) ? entry.m_text : std::to_string( entry.read( ) );
	}

	// puts the file's values for this entry in place: its own line, and its lines by place in file order. a
	// value of the wrong type or out of range is set aside for the next save and the entry keeps what it had.
	void Config::impl_t::apply_lines( entry_t& entry, const std::vector< kept_line_t >& lines ) {
		for( const kept_line_t& kept : lines ) {
			const ini_line_t& line = kept.m_line;
			if( line.m_name != entry.m_info.m_name )
				continue;

			// does the value fit?
			double      value{ };
			std::string text;

			if( !read_value( entry.m_info, line, value, text ) ) {
				entry.m_unfit.push_back( line );
				continue;
			}

			// a value for one place, or the setting's own?
			if( !line.m_place.empty( ) )
				entry.m_variants.push_back( { line.m_place, value, text } );
			else if( stores_text( entry.m_info ) )
				entry.m_text = text;
			else
				entry.m_value = value;
		}
	}

	// a file value for this setting as a number or text; false when it is of the wrong type or out of range.
	// a choice keeps an id that isn't offered now; it reads as the default until it is (text( )).
	bool Config::impl_t::read_value( const setting_info_t& info, const ini_line_t& line, double& value,
	                                 std::string& text ) {
		if( stores_text( info ) ) {
			text = line.m_value;
			return true;
		}

		// numbers are written bare.
		if( line.m_quoted || !parse_config_number( info.m_type, line.m_value, value ) )
			return false;

		return in_range( info, value );
	}

	// whether a setting's lines were read from another file than the one it is written to, so the next save
	// moves them.
	bool Config::impl_t::misplaced( const entry_t& entry, const std::vector< kept_line_t >& lines ) {
		const bool     state = entry.m_info.m_store == setting_store_t::state;
		const origin_t home  = state ? origin_t::state : origin_t::settings;

		return std::any_of( lines.begin( ), lines.end( ), [ & ]( const kept_line_t& kept ) {
			return kept.m_line.m_name == entry.m_info.m_name && kept.m_origin != home;
		} );
	}

	// -- the files' text --

	// settings.ini: the client's pages in the order's rank, then [general] for settings the order doesn't
	// place, then each mod's [mod.<id>], then sections only kept lines name. a comment above every setting.
	std::string Config::impl_t::format_settings( ) const {
		const std::vector< item_t > items = settings_items( );

		std::string text;
		text += "# P2SR Client settings, version " + std::to_string( settings_file_version ) + ".\n";
		text += "# Only settings you changed are listed; anything not here uses its default.\n";
		text += "# Change them in the game's Settings menu. If you edit this file, close the\n";
		text += "# game first: the client rewrites it, comments included.\n";
		text += "version = " + std::to_string( settings_file_version ) + "\n";

		for( const std::string& page : settings_pages( items ) ) {
			text += "\n[" + page + "]\n";
			std::string section;

			// the page's settings, with a heading where a new section starts.
			for( const item_t& item : items ) {
				if( item.m_page != page )
					continue;

				if( item.m_section && item.m_section[ 0 ] && section != item.m_section ) {
					section = item.m_section;
					text += "# --- " + section + " ---\n";
				}

				const setting_info_t& info = item.m_entry->m_info;
				text += "# " + setting_comment( info ) + "\n";
				append_lines( text, *item.m_entry, info.m_name );
			}

			// the lines whose setting isn't added.
			for( const kept_line_t& kept : m_unknown ) {
				if( kept.m_origin != origin_t::state && kept_section( kept ) == page )
					append_kept( text, kept.m_line, kept.m_line.m_name );
			}
		}

		return text;
	}

	// the settings to write, by rank: the client's placed ones, its unplaced ones, then the mods' in the
	// order added.
	std::vector< Config::impl_t::item_t > Config::impl_t::settings_items( ) const {
		std::vector< item_t > items;

		for( std::size_t index = 0; index < m_entries.size( ); ++index ) {
			const entry_t&        entry = m_entries[ index ];
			const setting_info_t& info  = entry.m_info;
			if( info.m_store != setting_store_t::settings || !written( entry ) )
				continue;

			// a mod's settings have a page of their own.
			if( std::strcmp( info.m_owner, "client" ) != 0 ) {
				items.push_back( { std::string{ "mod." } + info.m_owner, info.m_section, mod_rank + index, &entry } );
				continue;
			}

			// does the order have a place for it?
			setting_file_place_t place{ };
			if( m_order && m_order( m_order_context, info, place ) && place.m_page )
				items.push_back( { place.m_page, place.m_section, place.m_rank, &entry } );
			else
				items.push_back( { "general", info.m_section, unplaced_rank + index, &entry } );
		}

		std::stable_sort( items.begin( ), items.end( ),
		                  []( const item_t& left, const item_t& right ) { return left.m_rank < right.m_rank; } );

		return items;
	}

	// the sections in file order: each where its first item is, then those only kept lines name.
	std::vector< std::string > Config::impl_t::settings_pages( const std::vector< item_t >& items ) const {
		std::vector< std::string > pages;

		for( const item_t& item : items )
			add_once( pages, item.m_page );

		for( const kept_line_t& kept : m_unknown )
			if( kept.m_origin != origin_t::state )
				add_once( pages, kept_section( kept ) );

		return pages;
	}

	// the section of settings.ini a line nobody claimed is kept in.
	std::string Config::impl_t::kept_section( const kept_line_t& kept ) {
		const bool sorted = kept.m_origin != origin_t::legacy && !kept.m_line.m_section.empty( );
		return sorted ? kept.m_line.m_section : unsorted_section;
	}

	// state.ini: by section name, values in the order added; no comments.
	std::string Config::impl_t::format_state( ) const {
		std::string text;
		text += "# P2SR Client state: what the menus remember. Rewritten by the client.\n";
		text += "version = " + std::to_string( state_file_version ) + "\n";

		for( const std::string& section : state_sections( ) ) {
			text += "\n[" + section + "]\n";

			// the section's settings.
			for( const entry_t& entry : m_entries ) {
				const state_key_t key = state_key( entry.m_info.m_name );
				if( entry.m_info.m_store == setting_store_t::state && written( entry ) && key.m_section == section )
					append_lines( text, entry, key.m_name.c_str( ) );
			}

			// the lines whose setting isn't added.
			for( const kept_line_t& kept : m_unknown ) {
				const state_key_t key = state_key( kept.m_line.m_name );
				if( kept.m_origin == origin_t::state && key.m_section == section )
					append_kept( text, kept.m_line, key.m_name );
			}
		}

		return text;
	}

	// the sections state.ini needs, sorted, each once.
	std::vector< std::string > Config::impl_t::state_sections( ) const {
		std::vector< std::string > sections;

		for( const entry_t& entry : m_entries )
			if( entry.m_info.m_store == setting_store_t::state && written( entry ) )
				sections.push_back( state_key( entry.m_info.m_name ).m_section );

		for( const kept_line_t& kept : m_unknown )
			if( kept.m_origin == origin_t::state )
				sections.push_back( state_key( kept.m_line.m_name ).m_section );

		std::sort( sections.begin( ), sections.end( ) );
		sections.erase( std::unique( sections.begin( ), sections.end( ) ), sections.end( ) );

		return sections;
	}

	// a name without a dot goes under [client].
	Config::impl_t::state_key_t Config::impl_t::state_key( const std::string& name ) {
		const std::size_t dot = name.find( '.' );
		if( dot == std::string::npos )
			return { "client", name };

		return { name.substr( 0, dot ), name.substr( dot + 1 ) };
	}

	// whether an entry's own value is its default.
	bool Config::impl_t::at_default( const entry_t& entry ) {
		if( stores_text( entry.m_info ) )
			return entry.m_text == default_text( entry.m_info );

		return entry.m_value == default_number( entry.m_info );
	}

	// whether the file has a line for the entry.
	bool Config::impl_t::written( const entry_t& entry ) {
		return !at_default( entry ) || !entry.m_variants.empty( ) || !entry.m_unfit.empty( );
	}

	// the name = value lines of an entry; key is the name as written.
	void Config::impl_t::append_lines( std::string& out, const entry_t& entry, const char* key ) {
		// its own value.
		if( !at_default( entry ) ) {
			out += key;
			out += " = ";
			append_value( out, entry.m_info, entry.m_value, entry.m_text );
			out += '\n';
		}

		// its values by place.
		for( const variant_t& variant : entry.m_variants ) {
			out += key;
			out += " @ " + variant.m_place + " = ";
			append_value( out, entry.m_info, variant.m_value, variant.m_text );
			out += '\n';
		}

		// the lines that don't fit it, as they were read.
		for( const ini_line_t& line : entry.m_unfit )
			append_kept( out, line, key );
	}

	// a value as the file writes it: toggles as on or off, choices bare.
	void Config::impl_t::append_value( std::string& out, const setting_info_t& info, double value,
	                                   const std::string& text ) {
		if( info.m_type == setting_type_t::toggle ) {
			out += toggle_word( value != 0.0 );
			return;
		}

		if( !stores_text( info ) ) {
			out += format_config_number( info.m_type, value );
			return;
		}

		// a choice whose id isn't a plain word needs quotes too.
		const bool quoted = info.m_type == setting_type_t::text || !config_name_valid( text.c_str( ) );
		append_ini_value( out, text, quoted );
	}

	// a line nobody claimed, as it was read.
	void Config::impl_t::append_kept( std::string& out, const ini_line_t& line, const std::string& key ) {
		out += key;

		if( !line.m_place.empty( ) )
			out += " @ " + line.m_place;

		out += " = ";
		append_ini_value( out, line.m_value, line.m_quoted );
		out += '\n';
	}

	// -- saving --

	bool Config::save( ) {
		// is there a folder we may write to, and something new to write?
		impl_t& impl = *m_impl;

		if( impl.m_failed.exchange( false ) ) {
			impl.m_dirty = true;

			// the failed save may have owed the move of config.ini.
			std::error_code error;
			impl.m_migrate = impl.m_migrate || fs::exists( impl.m_folder / config_file_name, error );
		}

		if( impl.m_folder.empty( ) || impl.m_read_only || !impl.m_dirty )
			return false;

		// both files' text, as the settings are now.
		impl_t::job_t job;
		job.m_folder         = impl.m_folder;
		job.m_settings       = impl.format_settings( );
		job.m_state          = impl.format_state( );
		job.m_migrate        = impl.m_migrate;
		job.m_legacy_version = impl.m_legacy_version;

		{
			const std::lock_guard lock{ impl.m_mutex };

			// a save not written yet may still owe the move of config.ini.
			job.m_migrate      = job.m_migrate || ( impl.m_has_pending && impl.m_pending.m_migrate );
			impl.m_pending     = std::move( job );
			impl.m_has_pending = true;

			// the first save starts the worker.
			if( !impl.m_worker.joinable( ) ) {
				try {
					impl.m_worker = std::thread{ [ &impl ] { impl.run( ); } };
				} catch( const std::system_error& ) {
					impl.m_has_pending = false;
					return false;
				}
			}
		}

		impl.m_wake.notify_one( );
		impl.m_dirty   = false;
		impl.m_migrate = false;

		return true;
	}

	void Config::finish_saves( ) {
		m_impl->wait_idle( );
	}

	// the worker: writes the newest save, until it is told to stop.
	void Config::impl_t::run( ) {
		for( ;; ) {
			job_t job;

			// sleep until there is a save; one still waiting is written before stopping.
			{
				std::unique_lock lock{ m_mutex };
				m_wake.wait( lock, [ this ] { return m_stop || m_has_pending; } );

				if( !m_has_pending )
					return;

				job           = std::move( m_pending );
				m_has_pending = false;
				m_writing     = true;
			}

			if( !write( job ) )
				m_failed = true;

			// a load may be waiting for this.
			{
				const std::lock_guard lock{ m_mutex };
				m_writing = false;
			}

			m_idle.notify_all( );
		}
	}

	bool Config::impl_t::write( const job_t& job ) {
		const fs::path settings_file = job.m_folder / settings_file_name;
		const fs::path state_file    = job.m_folder / state_file_name;

		// one file failing doesn't keep the other from being written.
		const bool settings = write_file_durable( settings_file.u8string( ), job.m_settings );
		const bool state    = write_file_durable( state_file.u8string( ), job.m_state );
		if( !settings || !state )
			return false;

		if( !job.m_migrate )
			return true;

		// both new files are on disk: the old one goes into backups/.
		std::error_code error;
		const fs::path  backup = backup_path( job.m_folder, job.m_legacy_version );
		fs::create_directories( backup.parent_path( ), error );
		fs::rename( job.m_folder / config_file_name, backup, error );

		return true;
	}

	// waits for a save in flight, before the files are read and when the client stops.
	void Config::impl_t::wait_idle( ) {
		std::unique_lock lock{ m_mutex };
		m_idle.wait( lock, [ this ] { return !m_has_pending && !m_writing; } );
	}

	Config::impl_t::~impl_t( ) {
		// no save was ever made.
		if( !m_worker.joinable( ) )
			return;

		// the worker writes what is still waiting, then ends.
		{
			const std::lock_guard lock{ m_mutex };
			m_stop = true;
		}

		m_wake.notify_all( );
		m_worker.join( );

		// a process that ended early stopped the worker before it could.
		if( m_has_pending )
			write( m_pending );
	}
}
