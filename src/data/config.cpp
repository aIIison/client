#include "config.h"

#include "config_file.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <condition_variable>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <mutex>
#include <string>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

// threading model: everything but the file write runs on the game thread.
// reads are an index into m_entries and never allocate or lock. save( )
// formats the file text on the caller (settings change on a click, never per
// frame) and hands it to a worker thread, which replaces the file through a
// temporary and a rename, so a crash mid-write leaves the old file whole.

namespace p2sr {

	namespace {
		namespace fs = std::filesystem;

		// iostreams are the one portable way to open a UTF-8 path on Windows
		// without os/ (a user name may have any letter in it).
		bool read_file( const fs::path& path, std::string& text ) {
			std::ifstream file{ path, std::ios::binary };
			if( !file )
				return false;

			text.assign( std::istreambuf_iterator< char >{ file }, std::istreambuf_iterator< char >{ } );
			return !file.bad( );
		}

		bool write_file( const fs::path& path, const std::string& text ) {
			fs::path temporary = path;
			temporary += ".tmp";
			{
				std::ofstream file{ temporary, std::ios::binary | std::ios::trunc };
				if( !file )
					return false;

				file.write( text.data( ), static_cast< std::streamsize >( text.size( ) ) );
				file.flush( );
				if( !file )
					return false;
			}

			std::error_code error;
			fs::rename( temporary, path, error );
			if( error )
				fs::remove( temporary, error );
			return !error;
		}

		// keep an unusable file for the user instead of overwriting it.
		void move_aside( const fs::path& path ) {
			for( int suffix = 0; suffix <= 100; ++suffix ) {
				fs::path target = path;
				target += ".corrupt-" + std::to_string( static_cast< long long >( std::time( nullptr ) ) ) + ( suffix ? "-" + std::to_string( suffix ) : std::string{ } );

				std::error_code error;
				if( fs::exists( target, error ) )
					continue;

				fs::rename( path, target, error );
				return;
			}
		}
	}

	// the in-memory model: registered settings, one value per profile, and
	// listeners, plus the file: lines for settings that aren't registered yet
	// and the worker that writes it.
	struct Config::impl_t {
		struct entry_t {
			setting_info_t                                  m_info;
			std::array< double, config_profile_count >      m_values;
			std::array< std::string, config_profile_count > m_texts;
		};

		struct listener_t {
			listener_fn_t m_function;
			void*         m_context;
		};

		std::vector< entry_t >                  m_entries;
		std::array< listener_t, max_listeners > m_listeners{ };
		config_profile_t                        m_profile{ config_profile_t::challenge_mode };

		// the file: where it is, values waiting for their setting to be
		// added (kept and written back, so a mod that isn't loaded keeps its
		// settings), and whether it may be written.
		fs::path                     m_file;
		std::vector< config_line_t > m_unknown;
		bool                         m_read_only{ };

		// the writer, guarded by m_mutex.
		std::thread             m_worker;
		std::mutex              m_mutex;
		std::condition_variable m_wake;
		std::condition_variable m_idle;
		std::string             m_pending;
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

		void run( ) {
			for( ;; ) {
				std::string text;
				fs::path    file;
				{
					std::unique_lock lock{ m_mutex };
					m_wake.wait( lock, [ this ] {
						return m_stop || m_has_pending;
					} );
					if( !m_has_pending )
						return;

					text          = std::move( m_pending );
					file          = m_file;
					m_has_pending = false;
					m_writing     = true;
				}

				write_file( file, text );

				{
					const std::lock_guard lock{ m_mutex };
					m_writing = false;
				}
				m_idle.notify_all( );
			}
		}

		// wait for a save in flight, before the file is read or moved.
		void wait_idle( ) {
			std::unique_lock lock{ m_mutex };
			m_idle.wait( lock, [ this ] {
				return !m_has_pending && !m_writing;
			} );
		}

		entry_t* find( setting_id_t setting ) noexcept {
			return setting < m_entries.size( ) ? &m_entries[ setting ] : nullptr;
		}

		const entry_t* find( setting_id_t setting ) const noexcept {
			return setting < m_entries.size( ) ? &m_entries[ setting ] : nullptr;
		}

		// shared settings keep their value in the first slot.
		std::size_t slot( const entry_t& entry ) const noexcept {
			return entry.m_info.m_per_profile ? static_cast< std::size_t >( m_profile ) : 0;
		}

		double number( setting_id_t setting, setting_type_t type ) const noexcept {
			const entry_t* entry = find( setting );
			return entry && entry->m_info.m_type == type ? entry->m_values[ slot( *entry ) ] : 0.0;
		}

		void notify( setting_id_t setting ) {
			for( const listener_t& listener : m_listeners )
				if( listener.m_function )
					listener.m_function( listener.m_context, setting );
		}

		static bool in_range( const setting_info_t& info, double value ) noexcept {
			const bool bounded = info.m_type == setting_type_t::integer || info.m_type == setting_type_t::decimal;
			return !bounded || ( value >= info.m_minimum && value <= info.m_maximum );
		}

		bool set_number( setting_id_t setting, setting_type_t type, double value ) {
			entry_t* entry = find( setting );
			if( !entry || entry->m_info.m_type != type || !in_range( entry->m_info, value ) )
				return false;

			double& current = entry->m_values[ slot( *entry ) ];
			if( current != value ) {
				current = value;
				notify( setting );
			}

			return true;
		}

		static void reset_entry( entry_t& entry ) {
			const setting_info_t& info = entry.m_info;
			entry.m_values.fill( info.m_type == setting_type_t::toggle ? ( info.m_default != 0.0 ? 1.0 : 0.0 ) : info.m_default );
			entry.m_texts.fill( info.m_default_text ? info.m_default_text : "" );
		}

		// put a file value into a profile slot; a value of the wrong type or
		// out of range is dropped and the slot keeps what it had.
		static void apply_value( entry_t& entry, std::size_t slot, const config_line_t& line ) {
			if( entry.m_info.m_type == setting_type_t::text ) {
				entry.m_texts[ slot ] = line.m_value;
				return;
			}

			double value{ };
			if( line.m_quoted || !parse_config_number( entry.m_info.m_type, line.m_value, value ) || !in_range( entry.m_info, value ) )
				return;

			entry.m_values[ slot ] = value;
		}

		// apply every file line for this entry: [shared] first, then the
		// profile sections, which win for per-profile settings.
		static void apply_lines( entry_t& entry, const std::vector< config_line_t >& lines ) {
			for( int pass = 0; pass < 2; ++pass ) {
				for( const config_line_t& line : lines ) {
					if( line.m_name != entry.m_info.m_name )
						continue;

					const int section = config_section( line.m_section );
					if( pass == 0 && section == 0 ) {
						for( std::size_t slot = 0; slot < config_profile_count; ++slot )
							apply_value( entry, slot, line );
					} else if( pass == 1 && section > 0 && entry.m_info.m_per_profile ) {
						apply_value( entry, static_cast< std::size_t >( section - 1 ), line );
					}
				}
			}
		}

		// the active value as text, to tell whether a load changed it.
		std::string active( const entry_t& entry ) const {
			return entry.m_info.m_type == setting_type_t::text ? entry.m_texts[ slot( entry ) ] : std::to_string( entry.m_values[ slot( entry ) ] );
		}

		// replace every value with the file's (or the defaults, for an empty
		// document) and tell listeners what changed.
		void apply_document( const config_document_t& document ) {
			std::vector< std::string > before;
			before.reserve( m_entries.size( ) );
			for( const entry_t& entry : m_entries )
				before.push_back( active( entry ) );

			const int profile = config_section( document.m_profile );
			if( profile > 0 )
				m_profile = static_cast< config_profile_t >( profile - 1 );

			m_unknown.clear( );
			for( const config_line_t& line : document.m_lines ) {
				const bool known = std::any_of( m_entries.begin( ), m_entries.end( ), [ & ]( const entry_t& entry ) {
					return line.m_name == entry.m_info.m_name;
				} );
				if( !known )
					m_unknown.push_back( line );
			}

			for( entry_t& entry : m_entries ) {
				reset_entry( entry );
				apply_lines( entry, document.m_lines );
			}

			for( std::size_t index = 0; index < m_entries.size( ); ++index )
				if( active( m_entries[ index ] ) != before[ index ] )
					notify( static_cast< setting_id_t >( index ) );
		}

		config_line_t line( const char* section, const entry_t& entry, std::size_t slot ) const {
			if( entry.m_info.m_type == setting_type_t::text )
				return { section, entry.m_info.m_name, entry.m_texts[ slot ], true };
			return { section, entry.m_info.m_name, format_config_number( entry.m_info.m_type, entry.m_values[ slot ] ), false };
		}

		std::string format( ) const {
			config_document_t document{ config_file_version, config_profile_name( m_profile ), {} };
			for( const entry_t& entry : m_entries ) {
				if( !entry.m_info.m_per_profile ) {
					document.m_lines.push_back( line( config_shared_section, entry, 0 ) );
					continue;
				}

				for( std::size_t slot = 0; slot < config_profile_count; ++slot )
					document.m_lines.push_back( line( config_profile_name( static_cast< config_profile_t >( slot ) ), entry, slot ) );
			}

			document.m_lines.insert( document.m_lines.end( ), m_unknown.begin( ), m_unknown.end( ) );
			return format_config( document );
		}
	};

	Config::~Config( ) = default;

	Config::Config( )
	    : m_impl{ std::make_unique< impl_t >( ) } {
	}

	bool Config::load( const char* folder ) {
		if( !folder || !folder[ 0 ] )
			return false;

		impl_t& impl = *m_impl;
		impl.wait_idle( );

		std::error_code error;
		impl.m_file      = fs::u8path( folder ) / config_file_name;
		impl.m_read_only = false;

		// no file yet: the defaults are the settings.
		if( !fs::exists( impl.m_file, error ) && !error ) {
			impl.apply_document( { config_file_version, { }, {} } );
			return true;
		}

		// unreadable (no access): keep the defaults and don't overwrite it.
		std::string text;
		if( error || !read_file( impl.m_file, text ) ) {
			impl.m_read_only = true;
			impl.apply_document( { config_file_version, { }, {} } );
			return false;
		}

		config_document_t    document{ };
		const config_parse_t parsed = parse_config( text, document );
		if( parsed == config_parse_t::parsed ) {
			impl.apply_document( document );
			return true;
		}

		// a newer client's file is left alone; a corrupt one is kept beside
		// the new one so a hand edit isn't lost.
		if( parsed == config_parse_t::newer )
			impl.m_read_only = true;
		else
			move_aside( impl.m_file );

		impl.apply_document( { config_file_version, { }, {} } );
		return false;
	}

	bool Config::save( ) {
		impl_t& impl = *m_impl;
		if( impl.m_file.empty( ) || impl.m_read_only )
			return false;

		std::string text = impl.format( );
		{
			const std::lock_guard lock{ impl.m_mutex };
			impl.m_pending     = std::move( text );
			impl.m_has_pending = true;
			if( !impl.m_worker.joinable( ) ) {
				try {
					impl.m_worker = std::thread{ [ &impl ] {
						impl.run( );
					} };
				} catch( const std::system_error& ) {
					impl.m_has_pending = false;
					return false;
				}
			}
		}
		impl.m_wake.notify_one( );
		return true;
	}

	setting_id_t Config::add( const setting_info_t& info ) {
		// the name must be one the file can hold.
		if( !config_name_valid( info.m_name ) || !info.m_owner || !info.m_label || !info.m_description || find( info.m_name ) != invalid_setting )
			return invalid_setting;

		const bool bounded = info.m_type == setting_type_t::integer || info.m_type == setting_type_t::decimal;
		if( bounded && ( info.m_minimum > info.m_maximum || info.m_default < info.m_minimum || info.m_default > info.m_maximum ) )
			return invalid_setting;

		impl_t::entry_t entry{ };
		entry.m_info = info;
		impl_t::reset_entry( entry );

		// values the file had for this setting before it was added.
		std::vector< config_line_t >& unknown = m_impl->m_unknown;
		impl_t::apply_lines( entry, unknown );
		unknown.erase( std::remove_if( unknown.begin( ), unknown.end( ), [ & ]( const config_line_t& line ) {
			               return line.m_name == info.m_name;
		               } ),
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
		if( !entry || entry->m_info.m_type != setting_type_t::text )
			return "";

		return entry->m_texts[ m_impl->slot( *entry ) ].c_str( );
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
		if( !entry || entry->m_info.m_type != setting_type_t::text || !value )
			return false;

		std::string& current = entry->m_texts[ m_impl->slot( *entry ) ];
		if( current != value ) {
			current = value;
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
			return set_text( setting, info.m_default_text ? info.m_default_text : "" );
		default:
			return m_impl->set_number( setting, info.m_type, info.m_default );
		}
	}

	config_profile_t Config::profile( ) const noexcept {
		return m_impl->m_profile;
	}

	void Config::set_profile( config_profile_t profile ) {
		if( profile >= config_profile_t::count || profile == m_impl->m_profile )
			return;

		const auto previous = static_cast< std::size_t >( m_impl->m_profile );
		const auto next     = static_cast< std::size_t >( profile );
		m_impl->m_profile   = profile;
		for( std::size_t index = 0; index < m_impl->m_entries.size( ); ++index ) {
			const impl_t::entry_t& entry = m_impl->m_entries[ index ];
			if( !entry.m_info.m_per_profile )
				continue;

			const bool changed = entry.m_info.m_type == setting_type_t::text ? entry.m_texts[ previous ] != entry.m_texts[ next ]
			                                                                 : entry.m_values[ previous ] != entry.m_values[ next ];
			if( changed )
				m_impl->notify( static_cast< setting_id_t >( index ) );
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

}
