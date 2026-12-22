#include "config.h"

#include "clock.h"
#include "config_file.h"
#include "files.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <condition_variable>
#include <cstring>
#include <filesystem>
#include <mutex>
#include <string>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

// threading model: everything but the file writes runs on the game thread.
// reads are an index into m_entries and never allocate or lock. save( )
// formats both files' text on the caller (settings change on a click, never
// per frame) and hands it to a worker thread, which replaces each file
// through a temporary flushed to disk and a rename, so a crash or a power
// cut mid-write leaves the old file whole.

namespace p2sr {

	namespace {
		namespace fs = std::filesystem;

		// the client's settings that are gone: the file's lines for them are
		// dropped as it loads, so the next save leaves them out.
		constexpr const char* retired_settings[]{
		    "instant_savestates",      // instant savestates are for one game, never a setting
		    "recorded_partner_pings",  // the partner always pings and taunts where its runner did
		};

		bool retired( const std::string& name ) noexcept {
			return std::any_of( std::begin( retired_settings ), std::end( retired_settings ),
			                    [ & ]( const char* setting ) { return name == setting; } );
		}

		// the file a line was read from.
		enum class origin_t : std::uint8_t {
			settings,
			state,
			legacy,  // config.ini, before the move
		};

		// a file line kept for a setting that isn't added (yet).
		struct kept_line_t {
			ini_line_t m_line;
			origin_t   m_origin;
		};

		// legacy lines that no setting claims are written under this heading.
		constexpr const char* unsorted_section{ "other" };

		// a copy of a file with lines that didn't read, made once per content:
		// <file>.bad-<unix time>.
		// returns the copy's name.
		std::string keep_bad_copy( const fs::path& file, const std::string& text ) {
			const std::string prefix = file.filename( ).u8string( ) + ".bad-";
			std::error_code   error;
			for( const fs::directory_entry& entry : fs::directory_iterator{ file.parent_path( ), error } ) {
				std::string other;
				if( entry.path( ).filename( ).u8string( ).rfind( prefix, 0 ) == 0 &&
				    read_file( entry.path( ).u8string( ), other ) && other == text )
					return entry.path( ).filename( ).u8string( );
			}
			const std::string name = prefix + std::to_string( unix_time( ) );
			write_file( ( file.parent_path( ) / fs::u8path( name ) ).u8string( ), text );
			return name;
		}

		// the place for the old file in backups/: config-v<version>.ini, then
		// -2, -3 for later migrations.
		fs::path backup_path( const fs::path& folder, std::uint32_t version ) {
			const fs::path    backups = folder / config_backup_folder;
			const std::string stem    = "config-v" + std::to_string( version );
			std::error_code   error;
			for( int number = 1;; ++number ) {
				const fs::path path =
				    backups /
				    fs::u8path( stem + ( number > 1 ? "-" + std::to_string( number ) : std::string{ } ) + ".ini" );
				if( !fs::exists( path, error ) )
					return path;
			}
		}
	}

	// the in-memory model: registered settings with their values, and
	// listeners, plus the files: lines for settings that aren't registered
	// yet and the worker that writes them.
	struct Config::impl_t {
		struct variant_t {
			std::string m_place;
			double      m_value;
			std::string m_text;
		};

		struct entry_t {
			setting_info_t           m_info;
			double                   m_value;
			std::string              m_text;
			std::vector< variant_t > m_variants;
			double                   m_override;
			bool                     m_overridden;

			// what the getters return: the stand-in while there is one.
			double read( ) const noexcept {
				return m_overridden ? m_override : m_value;
			}
		};

		struct listener_t {
			listener_fn_t m_function;
			void*         m_context;
		};

		// one save for the worker: both files' text, and the old file to move
		// into backups/ once both are written.
		struct job_t {
			fs::path      m_folder;
			std::string   m_settings;
			std::string   m_state;
			bool          m_migrate;
			std::uint32_t m_legacy_version;
		};

		std::vector< entry_t >                  m_entries;
		std::array< listener_t, max_listeners > m_listeners{ };
		file_order_fn_t                         m_order{ };
		void*                                   m_order_context{ };

		// the files: the folder, values waiting for their setting to be added
		// (kept and written back, so a mod that isn't loaded keeps its
		// settings), whether they may be written, whether a value changed
		// since the last save, and whether config.ini is still to be moved.
		fs::path                   m_folder;
		std::vector< kept_line_t > m_unknown;
		std::vector< std::string > m_skipped;
		bool                       m_read_only{ };
		bool                       m_dirty{ };
		bool                       m_migrate{ };
		std::uint32_t              m_legacy_version{ };

		// the writer, guarded by m_mutex.
		std::thread             m_worker;
		std::mutex              m_mutex;
		std::condition_variable m_wake;
		std::condition_variable m_idle;
		job_t                   m_pending;
		bool                    m_has_pending{ };
		bool                    m_writing{ };
		bool                    m_stop{ };

		~impl_t( ) {
			if( !m_worker.joinable( ) )
				return;

			{
				const std::lock_guard lock{ m_mutex };
				m_stop = true;
			}
			m_wake.notify_all( );
			m_worker.join( );
		}

		static void write( const job_t& job ) {
			const bool settings = write_file_durable( ( job.m_folder / settings_file_name ).u8string( ),
			                                          job.m_settings );
			const bool state    = write_file_durable( ( job.m_folder / state_file_name ).u8string( ), job.m_state );
			if( !job.m_migrate || !settings || !state )
				return;

			// both new files are on disk: the old one goes into backups/.
			std::error_code error;
			const fs::path  backup = backup_path( job.m_folder, job.m_legacy_version );
			fs::create_directories( backup.parent_path( ), error );
			fs::rename( job.m_folder / config_file_name, backup, error );
		}

		void run( ) {
			for( ;; ) {
				job_t job;
				{
					std::unique_lock lock{ m_mutex };
					m_wake.wait( lock, [ this ] { return m_stop || m_has_pending; } );
					if( !m_has_pending )
						return;

					job           = std::move( m_pending );
					m_has_pending = false;
					m_writing     = true;
				}

				write( job );

				{
					const std::lock_guard lock{ m_mutex };
					m_writing = false;
				}
				m_idle.notify_all( );
			}
		}

		// wait for a save in flight, before the files are read or moved.
		void wait_idle( ) {
			std::unique_lock lock{ m_mutex };
			m_idle.wait( lock, [ this ] { return !m_has_pending && !m_writing; } );
		}

		entry_t* find( setting_id_t setting ) noexcept {
			return setting < m_entries.size( ) ? &m_entries[ setting ] : nullptr;
		}

		const entry_t* find( setting_id_t setting ) const noexcept {
			return setting < m_entries.size( ) ? &m_entries[ setting ] : nullptr;
		}

		double number( setting_id_t setting, setting_type_t type ) const noexcept {
			const entry_t* entry = find( setting );
			return entry && entry->m_info.m_type == type ? entry->read( ) : 0.0;
		}

		void notify( setting_id_t setting ) {
			for( const listener_t& listener : m_listeners )
				if( listener.m_function )
					listener.m_function( listener.m_context, setting );
		}

		// text and choice settings keep a string; the rest a number.
		static bool stores_text( const setting_info_t& info ) noexcept {
			return info.m_type == setting_type_t::text || info.m_type == setting_type_t::choice;
		}

		// a choice setting's list as it is now ends at the first null id.
		static bool offered( const setting_info_t& info, const char* id ) noexcept {
			for( std::size_t index = 0; index < info.m_choice_count && info.m_choices[ index ].m_id; ++index )
				if( std::strcmp( info.m_choices[ index ].m_id, id ) == 0 )
					return true;
			return false;
		}

		static bool in_range( const setting_info_t& info, double value ) noexcept {
			const bool bounded = info.m_type == setting_type_t::integer || info.m_type == setting_type_t::decimal;
			return !bounded || ( value >= info.m_minimum && value <= info.m_maximum );
		}

		bool set_number( setting_id_t setting, setting_type_t type, double value ) {
			entry_t* entry = find( setting );
			if( !entry || entry->m_info.m_type != type || !in_range( entry->m_info, value ) )
				return false;

			const double before = entry->read( );
			if( entry->m_value != value )
				m_dirty = true;
			entry->m_value = value;
			if( entry->read( ) != before )
				notify( setting );

			return true;
		}

		// whether a setting of this type can read as the value.
		static bool can_override( const setting_info_t& info, double value ) noexcept {
			switch( info.m_type ) {
			case setting_type_t::toggle:
				return value == 0.0 || value == 1.0;
			case setting_type_t::integer:
				return in_range( info, value ) && value == std::floor( value );
			case setting_type_t::decimal:
				return in_range( info, value );
			default:
				return false;
			}
		}

		// whether a value by place fits the setting.
		static bool can_take( const setting_info_t& info, const setting_variant_t& variant ) noexcept {
			if( stores_text( info ) )
				return variant.m_text && ( info.m_type != setting_type_t::choice || offered( info, variant.m_text ) );
			if( info.m_type == setting_type_t::key )
				return std::isfinite( variant.m_value ) && variant.m_value == std::floor( variant.m_value );
			return std::isfinite( variant.m_value ) && can_override( info, variant.m_value );
		}

		static void reset_entry( entry_t& entry ) {
			const setting_info_t& info = entry.m_info;
			entry.m_value              = info.m_type == setting_type_t::toggle ? ( info.m_default != 0.0 ? 1.0 : 0.0 )
			                                                                   : info.m_default;
			entry.m_text               = info.m_default_text ? info.m_default_text : "";
			entry.m_variants.clear( );
		}

		// a file value for this setting as a number or text; false when it
		// is of the wrong type or out of range. a choice keeps an id that
		// isn't offered now; it reads as the default until it is (text( )).
		static bool read_value( const setting_info_t& info, const ini_line_t& line, double& value, std::string& text ) {
			if( stores_text( info ) ) {
				text = line.m_value;
				return true;
			}
			return !line.m_quoted && parse_config_number( info.m_type, line.m_value, value ) &&
			       in_range( info, value ) && ( info.m_type != setting_type_t::toggle || value == 0.0 || value == 1.0 );
		}

		// put the file's values for this entry in place: its own line, and
		// its lines by place in file order. a value of the wrong type or out
		// of range is dropped and the entry keeps what it had.
		static void apply_lines( entry_t& entry, const std::vector< kept_line_t >& lines ) {
			for( const kept_line_t& kept : lines ) {
				const ini_line_t& line = kept.m_line;
				if( line.m_name != entry.m_info.m_name )
					continue;

				double      value{ };
				std::string text;
				if( !read_value( entry.m_info, line, value, text ) )
					continue;

				if( line.m_place.empty( ) ) {
					if( stores_text( entry.m_info ) )
						entry.m_text = text;
					else
						entry.m_value = value;
				} else {
					entry.m_variants.push_back( { line.m_place, value, text } );
				}
			}
		}

		// whether a setting's lines were read from another file than the one
		// it is written to, so the next save moves them.
		static bool misplaced( const entry_t& entry, const std::vector< kept_line_t >& lines ) {
			const origin_t home = entry.m_info.m_store == setting_store_t::state ? origin_t::state : origin_t::settings;
			return std::any_of( lines.begin( ), lines.end( ), [ & ]( const kept_line_t& kept ) {
				return kept.m_line.m_name == entry.m_info.m_name && kept.m_origin != home;
			} );
		}

		// the value read as text, to tell whether a load changed it.
		static std::string active( const entry_t& entry ) {
			return stores_text( entry.m_info ) ? entry.m_text : std::to_string( entry.read( ) );
		}

		// replace every value with the files' (or the defaults, for no lines)
		// and tell listeners what changed.
		void apply_document( std::vector< kept_line_t > lines ) {
			std::vector< std::string > before;
			before.reserve( m_entries.size( ) );
			for( const entry_t& entry : m_entries )
				before.push_back( active( entry ) );

			lines.erase( std::remove_if( lines.begin( ), lines.end( ),
			                             []( const kept_line_t& kept ) { return retired( kept.m_line.m_name ); } ),
			             lines.end( ) );

			m_unknown.clear( );
			for( const kept_line_t& kept : lines ) {
				const bool known = std::any_of( m_entries.begin( ), m_entries.end( ), [ & ]( const entry_t& entry ) {
					return kept.m_line.m_name == entry.m_info.m_name;
				} );
				if( !known )
					m_unknown.push_back( kept );
			}

			for( entry_t& entry : m_entries ) {
				reset_entry( entry );
				apply_lines( entry, lines );
				m_dirty = m_dirty || misplaced( entry, lines );
			}

			for( std::size_t index = 0; index < m_entries.size( ); ++index )
				if( active( m_entries[ index ] ) != before[ index ] )
					notify( static_cast< setting_id_t >( index ) );
		}

		// whether an entry holds its default, and has no values by place.
		static bool at_default( const entry_t& entry ) {
			const setting_info_t& info = entry.m_info;
			if( stores_text( info ) )
				return entry.m_text == ( info.m_default_text ? info.m_default_text : "" );
			const double fallback = info.m_type == setting_type_t::toggle ? ( info.m_default != 0.0 ? 1.0 : 0.0 )
			                                                              : info.m_default;
			return entry.m_value == fallback;
		}

		// a value as the file writes it: toggles as on or off, choices bare.
		static void append_value( std::string& out, const setting_info_t& info, double value,
		                          const std::string& text ) {
			if( info.m_type == setting_type_t::toggle )
				out += toggle_word( value != 0.0 );
			else if( stores_text( info ) )
				append_ini_value( out, text,
				                  info.m_type == setting_type_t::text || !config_name_valid( text.c_str( ) ) );
			else
				out += format_config_number( info.m_type, value );
		}

		// the name = value lines of an entry; key is the name as written.
		static void append_lines( std::string& out, const entry_t& entry, const char* key ) {
			if( !at_default( entry ) ) {
				out += key;
				out += " = ";
				append_value( out, entry.m_info, entry.m_value, entry.m_text );
				out += '\n';
			}
			for( const variant_t& variant : entry.m_variants ) {
				out += key;
				out += " @ " + variant.m_place + " = ";
				append_value( out, entry.m_info, variant.m_value, variant.m_text );
				out += '\n';
			}
		}

		static void append_kept( std::string& out, const ini_line_t& line, const std::string& key ) {
			out += key;
			if( !line.m_place.empty( ) )
				out += " @ " + line.m_place;
			out += " = ";
			append_ini_value( out, line.m_value, line.m_quoted );
			out += '\n';
		}

		static bool written( const entry_t& entry ) {
			return !at_default( entry ) || !entry.m_variants.empty( );
		}

		// settings.ini: the client's pages in the order's rank, then [general]
		// for settings the order doesn't place, then each mod's [mod.<id>],
		// then sections only kept lines name. a comment above every setting.
		std::string format_settings( ) const {
			struct item_t {
				std::string    m_page;
				const char*    m_section;
				std::uint64_t  m_rank;
				const entry_t* m_entry;
			};

			std::vector< item_t > items;
			for( std::size_t index = 0; index < m_entries.size( ); ++index ) {
				const entry_t& entry = m_entries[ index ];
				if( entry.m_info.m_store != setting_store_t::settings || !written( entry ) )
					continue;

				// placed: by rank; unplaced: after every placed one, then
				// mods, in the order added.
				const bool           client = std::strcmp( entry.m_info.m_owner, "client" ) == 0;
				setting_file_place_t place{ };
				if( client && m_order && m_order( m_order_context, entry.m_info, place ) && place.m_page )
					items.push_back( { place.m_page, place.m_section, place.m_rank, &entry } );
				else if( client )
					items.push_back( { "general", entry.m_info.m_section, ( 1ull << 32 ) + index, &entry } );
				else
					items.push_back( { std::string{ "mod." } + entry.m_info.m_owner, entry.m_info.m_section,
					                   ( 2ull << 32 ) + index, &entry } );
			}

			// a page sits where its first setting does.
			const auto page_rank = [ & ]( const std::string& page ) {
				std::uint64_t rank = UINT64_MAX;
				for( const item_t& item : items )
					if( item.m_page == page )
						rank = std::min( rank, item.m_rank );
				return rank;
			};
			std::vector< std::pair< std::uint64_t, std::string > > pages;
			for( const item_t& item : items )
				if( std::none_of( pages.begin( ), pages.end( ),
				                  [ & ]( const auto& page ) { return page.second == item.m_page; } ) )
					pages.push_back( { page_rank( item.m_page ), item.m_page } );
			for( const kept_line_t& kept : m_unknown ) {
				const std::string section = kept.m_origin == origin_t::legacy || kept.m_line.m_section.empty( )
				                                ? unsorted_section
				                                : kept.m_line.m_section;
				if( kept.m_origin != origin_t::state &&
				    std::none_of( pages.begin( ), pages.end( ),
				                  [ & ]( const auto& page ) { return page.second == section; } ) )
					pages.push_back( { UINT64_MAX, section } );
			}
			std::stable_sort( pages.begin( ), pages.end( ),
			                  []( const auto& left, const auto& right ) { return left.first < right.first; } );
			std::stable_sort( items.begin( ), items.end( ),
			                  []( const item_t& left, const item_t& right ) { return left.m_rank < right.m_rank; } );

			std::string text;
			text += "# P2SR Client settings, version " + std::to_string( settings_file_version ) + ".\n";
			text += "# Only settings you changed are listed; anything not here uses its default.\n";
			text += "# Change them in the game's Settings menu. If you edit this file, close the\n";
			text += "# game first: the client rewrites it, comments included.\n";
			text += "version = " + std::to_string( settings_file_version ) + "\n";
			for( const auto& [ rank, page ] : pages ) {
				text += "\n[" + page + "]\n";
				std::string section;
				for( const item_t& item : items ) {
					if( item.m_page != page )
						continue;
					if( item.m_section && item.m_section[ 0 ] && section != item.m_section ) {
						section = item.m_section;
						text += "# --- " + section + " ---\n";
					}
					text += "# " + setting_comment( item.m_entry->m_info ) + "\n";
					append_lines( text, *item.m_entry, item.m_entry->m_info.m_name );
				}
				for( const kept_line_t& kept : m_unknown ) {
					const std::string kept_section = kept.m_origin == origin_t::legacy || kept.m_line.m_section.empty( )
					                                     ? unsorted_section
					                                     : kept.m_line.m_section;
					if( kept.m_origin != origin_t::state && kept_section == page )
						append_kept( text, kept.m_line, kept.m_line.m_name );
				}
			}

			return text;
		}

		// state.ini's section and key for a name: [cm] board_tab for
		// cm.board_tab, [client] for a name without a dot.
		static std::pair< std::string, std::string > state_key( const std::string& name ) {
			const std::size_t dot = name.find( '.' );
			if( dot == std::string::npos )
				return { "client", name };
			return { name.substr( 0, dot ), name.substr( dot + 1 ) };
		}

		// state.ini: by section name, values in the order added; no comments.
		std::string format_state( ) const {
			std::vector< std::string > sections;
			for( const entry_t& entry : m_entries )
				if( entry.m_info.m_store == setting_store_t::state && written( entry ) )
					sections.push_back( state_key( entry.m_info.m_name ).first );
			for( const kept_line_t& kept : m_unknown )
				if( kept.m_origin == origin_t::state )
					sections.push_back( state_key( kept.m_line.m_name ).first );
			std::sort( sections.begin( ), sections.end( ) );
			sections.erase( std::unique( sections.begin( ), sections.end( ) ), sections.end( ) );

			std::string text;
			text += "# P2SR Client state: what the menus remember. Rewritten by the client.\n";
			text += "version = " + std::to_string( state_file_version ) + "\n";
			for( const std::string& section : sections ) {
				text += "\n[" + section + "]\n";
				for( const entry_t& entry : m_entries ) {
					const auto key = state_key( entry.m_info.m_name );
					if( entry.m_info.m_store == setting_store_t::state && written( entry ) && key.first == section )
						append_lines( text, entry, key.second.c_str( ) );
				}
				for( const kept_line_t& kept : m_unknown ) {
					const auto key = state_key( kept.m_line.m_name );
					if( kept.m_origin == origin_t::state && key.first == section )
						append_kept( text, kept.m_line, key.second );
				}
			}

			return text;
		}

		// reads settings.ini or state.ini into lines. false when the file
		// exists but can't be used: unreadable (then nothing is written),
		// newer (read, never written) or not a settings file (moved aside).
		bool read_ini( const char* name, std::uint32_t newest, origin_t origin, std::vector< kept_line_t >& lines ) {
			const fs::path  file = m_folder / name;
			std::error_code error;
			fs::remove( fs::u8path( file.u8string( ) + ".tmp" ), error );
			if( !fs::exists( file, error ) && !error )
				return true;

			std::string text;
			if( error || !read_file( file.u8string( ), text ) ) {
				m_read_only = true;
				return false;
			}

			ini_document_t    document{ };
			const ini_parse_t parsed = parse_ini( text, newest, origin == origin_t::state, document );
			if( parsed == ini_parse_t::unusable ) {
				move_aside( file.u8string( ) );
				return false;
			}

			for( ini_line_t& line : document.m_lines )
				lines.push_back( { std::move( line ), origin } );

			if( parsed == ini_parse_t::newer ) {
				m_read_only = true;
				return false;
			}

			// lines that didn't read are left out of the next save; the file
			// as it was is kept beside it.
			if( !document.m_skipped.empty( ) ) {
				const std::string copy = keep_bad_copy( file, text );
				for( const ini_problem_t& problem : document.m_skipped )
					m_skipped.push_back( std::string{ name } + " line " + std::to_string( problem.m_line ) + ": " +
					                     problem.m_reason + "; the file as it was is kept as " + copy );
				m_dirty = true;
			}
			return true;
		}

		// reads the old config.ini, once, into lines the first save moves.
		bool read_legacy( std::vector< kept_line_t >& lines ) {
			const fs::path  file = m_folder / config_file_name;
			std::error_code error;
			if( !fs::exists( file, error ) && !error )
				return true;

			std::string text;
			if( error || !read_file( file.u8string( ), text ) ) {
				m_read_only = true;
				return false;
			}

			// a newer client's file is left alone; a corrupt one is kept beside
			// the new ones so a hand edit isn't lost.
			config_document_t    document{ };
			const config_parse_t parsed = parse_config( text, document );
			if( parsed == config_parse_t::newer ) {
				m_read_only = true;
				return false;
			}
			if( parsed == config_parse_t::malformed ) {
				move_aside( file.u8string( ) );
				return false;
			}

			for( config_line_t& line : document.m_lines )
				lines.push_back( { { { }, std::move( line.m_name ), { }, std::move( line.m_value ), line.m_quoted },
				                   origin_t::legacy } );
			m_migrate        = true;
			m_dirty          = true;
			m_legacy_version = document.m_version;
			return true;
		}
	};

	Config::~Config( ) = default;

	Config::Config( ) : m_impl{ std::make_unique< impl_t >( ) } {
	}

	bool Config::load( const char* folder ) {
		if( !folder || !folder[ 0 ] )
			return false;

		impl_t& impl = *m_impl;
		impl.wait_idle( );

		impl.m_folder    = fs::u8path( folder );
		impl.m_read_only = false;
		impl.m_dirty     = false;
		impl.m_migrate   = false;
		impl.m_skipped.clear( );

		// settings.ini once it exists; until then the old config.ini.
		std::vector< kept_line_t > lines;
		std::error_code            error;
		bool                       usable = true;
		if( fs::exists( impl.m_folder / settings_file_name, error ) ) {
			usable = impl.read_ini( settings_file_name, settings_file_version, origin_t::settings, lines );
			usable = impl.read_ini( state_file_name, state_file_version, origin_t::state, lines ) && usable;
		} else {
			usable = impl.read_legacy( lines );
		}

		impl.apply_document( std::move( lines ) );
		return usable;
	}

	bool Config::save( ) {
		impl_t& impl = *m_impl;
		if( impl.m_folder.empty( ) || impl.m_read_only || !impl.m_dirty )
			return false;

		impl_t::job_t job{ impl.m_folder, impl.format_settings( ), impl.format_state( ), impl.m_migrate,
		                   impl.m_legacy_version };
		{
			const std::lock_guard lock{ impl.m_mutex };
			// a save not written yet may still owe the move of config.ini.
			job.m_migrate      = job.m_migrate || ( impl.m_has_pending && impl.m_pending.m_migrate );
			impl.m_pending     = std::move( job );
			impl.m_has_pending = true;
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

	setting_id_t Config::add( const setting_info_t& info ) {
		// the name must be one the file can hold.
		if( !config_name_valid( info.m_name ) || !info.m_owner || !info.m_label || !info.m_description ||
		    find( info.m_name ) != invalid_setting )
			return invalid_setting;

		const bool bounded = info.m_type == setting_type_t::integer || info.m_type == setting_type_t::decimal;
		if( bounded &&
		    ( info.m_minimum > info.m_maximum || info.m_default < info.m_minimum || info.m_default > info.m_maximum ) )
			return invalid_setting;

		// a choice needs a list that offers its default.
		if( info.m_type == setting_type_t::choice &&
		    ( !info.m_choices || !info.m_default_text || !impl_t::offered( info, info.m_default_text ) ) )
			return invalid_setting;

		impl_t::entry_t entry{ };
		entry.m_info = info;
		impl_t::reset_entry( entry );

		// values the files had for this setting before it was added.
		std::vector< kept_line_t >& unknown = m_impl->m_unknown;
		impl_t::apply_lines( entry, unknown );
		m_impl->m_dirty = m_impl->m_dirty || impl_t::misplaced( entry, unknown );
		unknown.erase( std::remove_if( unknown.begin( ), unknown.end( ),
		                               [ & ]( const kept_line_t& kept ) { return kept.m_line.m_name == info.m_name; } ),
		               unknown.end( ) );

		m_impl->m_entries.push_back( std::move( entry ) );
		return static_cast< setting_id_t >( m_impl->m_entries.size( ) - 1 );
	}

	setting_id_t Config::find( const char* name ) const noexcept {
		if( !name )
			return invalid_setting;

		for( std::size_t index = 0; index < m_impl->m_entries.size( ); ++index )
			if( std::strcmp( m_impl->m_entries[ index ].m_info.m_name, name ) == 0 )
				return static_cast< setting_id_t >( index );
		return invalid_setting;
	}

	std::size_t Config::count( ) const noexcept {
		return m_impl->m_entries.size( );
	}

	const setting_info_t* Config::info( setting_id_t setting ) const noexcept {
		const impl_t::entry_t* entry = m_impl->find( setting );
		return entry ? &entry->m_info : nullptr;
	}

	bool Config::toggle( setting_id_t setting ) const noexcept {
		return m_impl->number( setting, setting_type_t::toggle ) != 0.0;
	}

	std::int32_t Config::integer( setting_id_t setting ) const noexcept {
		return static_cast< std::int32_t >( m_impl->number( setting, setting_type_t::integer ) );
	}

	float Config::decimal( setting_id_t setting ) const noexcept {
		return static_cast< float >( m_impl->number( setting, setting_type_t::decimal ) );
	}

	std::int32_t Config::key( setting_id_t setting ) const noexcept {
		return static_cast< std::int32_t >( m_impl->number( setting, setting_type_t::key ) );
	}

	const char* Config::text( setting_id_t setting ) const noexcept {
		const impl_t::entry_t* entry = m_impl->find( setting );
		if( !entry || !impl_t::stores_text( entry->m_info ) )
			return "";

		const std::string& value = entry->m_text;
		if( entry->m_info.m_type == setting_type_t::choice && !impl_t::offered( entry->m_info, value.c_str( ) ) )
			return entry->m_info.m_default_text;

		return value.c_str( );
	}

	bool Config::set_toggle( setting_id_t setting, bool value ) {
		return m_impl->set_number( setting, setting_type_t::toggle, value ? 1.0 : 0.0 );
	}

	bool Config::set_integer( setting_id_t setting, std::int32_t value ) {
		return m_impl->set_number( setting, setting_type_t::integer, value );
	}

	bool Config::set_decimal( setting_id_t setting, float value ) {
		return std::isfinite( value ) && m_impl->set_number( setting, setting_type_t::decimal, value );
	}

	bool Config::set_key( setting_id_t setting, std::int32_t value ) {
		return m_impl->set_number( setting, setting_type_t::key, value );
	}

	bool Config::set_text( setting_id_t setting, const char* value ) {
		impl_t::entry_t* entry = m_impl->find( setting );
		if( !entry || !impl_t::stores_text( entry->m_info ) || !value )
			return false;
		if( entry->m_info.m_type == setting_type_t::choice && !impl_t::offered( entry->m_info, value ) )
			return false;

		if( entry->m_text != value ) {
			entry->m_text   = value;
			m_impl->m_dirty = true;
			m_impl->notify( setting );
		}

		return true;
	}

	bool Config::reset( setting_id_t setting ) {
		const impl_t::entry_t* entry = m_impl->find( setting );
		if( !entry )
			return false;

		const setting_info_t& info = entry->m_info;
		switch( info.m_type ) {
		case setting_type_t::toggle:
			return set_toggle( setting, info.m_default != 0.0 );
		case setting_type_t::text:
		case setting_type_t::choice:
			return set_text( setting, info.m_default_text ? info.m_default_text : "" );
		default:
			return m_impl->set_number( setting, info.m_type, info.m_default );
		}
	}

	bool Config::add_listener( listener_fn_t listener, void* context ) noexcept {
		if( !listener )
			return false;

		impl_t::listener_t* free_slot{ };
		for( impl_t::listener_t& slot : m_impl->m_listeners ) {
			if( slot.m_function == listener && slot.m_context == context )
				return false;
			if( !slot.m_function && !free_slot )
				free_slot = &slot;
		}
		if( !free_slot )
			return false;

		*free_slot = { listener, context };
		return true;
	}

	void Config::remove_listener( listener_fn_t listener, void* context ) noexcept {
		for( impl_t::listener_t& slot : m_impl->m_listeners )
			if( slot.m_function == listener && slot.m_context == context )
				slot = { };
	}

	bool Config::set_override( setting_id_t setting, double value ) {
		impl_t::entry_t* entry = m_impl->find( setting );
		if( !entry || !impl_t::can_override( entry->m_info, value ) )
			return false;

		const double before = entry->read( );
		entry->m_override   = value;
		entry->m_overridden = true;
		if( entry->read( ) != before )
			m_impl->notify( setting );

		return true;
	}

	bool Config::clear_override( setting_id_t setting ) {
		impl_t::entry_t* entry = m_impl->find( setting );
		if( !entry || !entry->m_overridden )
			return false;

		const double before = entry->read( );
		entry->m_overridden = false;
		if( entry->read( ) != before )
			m_impl->notify( setting );

		return true;
	}

	bool Config::overridden( setting_id_t setting ) const noexcept {
		const impl_t::entry_t* entry = m_impl->find( setting );
		return entry && entry->m_overridden;
	}

	double Config::saved( setting_id_t setting ) const noexcept {
		const impl_t::entry_t* entry = m_impl->find( setting );
		return entry && !impl_t::stores_text( entry->m_info ) ? entry->m_value : 0.0;
	}

	std::size_t Config::variant_count( setting_id_t setting ) const noexcept {
		const impl_t::entry_t* entry = m_impl->find( setting );
		return entry ? entry->m_variants.size( ) : 0;
	}

	bool Config::variant( setting_id_t setting, std::size_t index, setting_variant_t& variant ) const noexcept {
		const impl_t::entry_t* entry = m_impl->find( setting );
		if( !entry || index >= entry->m_variants.size( ) )
			return false;

		const impl_t::variant_t& stored = entry->m_variants[ index ];
		variant                         = { stored.m_place.c_str( ), stored.m_value, stored.m_text.c_str( ) };
		return true;
	}

	bool Config::set_variants( setting_id_t setting, const setting_variant_t* list, std::size_t count ) {
		impl_t::entry_t* entry = m_impl->find( setting );
		if( !entry || ( count && !list ) )
			return false;

		std::vector< impl_t::variant_t > variants;
		for( std::size_t index = 0; index < count; ++index ) {
			std::string place = list[ index ].m_place ? list[ index ].m_place : "";
			if( !normalize_place( place ) || !impl_t::can_take( entry->m_info, list[ index ] ) )
				return false;

			const bool text = impl_t::stores_text( entry->m_info );
			variants.push_back(
			    { std::move( place ), text ? 0.0 : list[ index ].m_value, text ? list[ index ].m_text : "" } );
		}

		const bool same = variants.size( ) == entry->m_variants.size( ) &&
		                  std::equal( variants.begin( ), variants.end( ), entry->m_variants.begin( ),
		                              []( const impl_t::variant_t& left, const impl_t::variant_t& right ) {
			                              return left.m_place == right.m_place && left.m_value == right.m_value &&
			                                     left.m_text == right.m_text;
		                              } );
		if( !same ) {
			entry->m_variants = std::move( variants );
			m_impl->m_dirty   = true;
			m_impl->notify( setting );
		}
		return true;
	}

	void Config::set_file_order( file_order_fn_t order, void* context ) noexcept {
		m_impl->m_order         = order;
		m_impl->m_order_context = context;
	}

	std::size_t Config::skipped_count( ) const noexcept {
		return m_impl->m_skipped.size( );
	}

	const char* Config::skipped( std::size_t index ) const noexcept {
		return index < m_impl->m_skipped.size( ) ? m_impl->m_skipped[ index ].c_str( ) : nullptr;
	}

}
