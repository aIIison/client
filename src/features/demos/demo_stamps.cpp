#include "demo_stamps.h"

#include "files.h"
#include "os.h"
#include "text.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <system_error>
#include <thread>

namespace p2sr::demos {
	namespace {
		namespace fs = std::filesystem;

		std::int64_t system_milliseconds( ) {
			return std::chrono::duration_cast< std::chrono::milliseconds >(
			           std::chrono::system_clock::now( ).time_since_epoch( ) )
			    .count( );
		}

		bool ends_with( const std::string& text, const char* suffix ) noexcept {
			const std::size_t length = std::strlen( suffix );
			return text.size( ) >= length && text.compare( text.size( ) - length, length, suffix ) == 0;
		}

		const char* timer_name( timer_kind_t timer ) noexcept {
			return timer == timer_kind_t::fullgame ? "fullgame" : "cm";
		}
	}

	bool run_file( const std::string& path ) noexcept {
		std::string lower = path;
		std::transform( lower.begin( ), lower.end( ), lower.begin( ), []( unsigned char character ) {
			return static_cast< char >( character >= 'A' && character <= 'Z' ? character - 'A' + 'a' : character );
		} );

		if( ends_with( lower, ".nut" ) || lower.find( "/scripts/talker/" ) != std::string::npos )
			return true;
		if( !ends_with( lower, ".vpk" ) )
			return false;

		// the base game's and the two shipped DLCs' directories hold every
		// stock map's CRC; any other DLC folder is a mod's, whole.
		if( ends_with( lower, "/portal2/pak01_dir.vpk" ) || ends_with( lower, "/portal2_dlc1/pak01_dir.vpk" ) ||
		    ends_with( lower, "/portal2_dlc2/pak01_dir.vpk" ) )
			return true;
		const std::size_t dlc = lower.find( "/portal2_dlc" );
		return dlc != std::string::npos && lower.find( "/portal2_dlc1/" ) == std::string::npos &&
		       lower.find( "/portal2_dlc2/" ) == std::string::npos;
	}

	std::vector< std::string > run_files( const std::string& game_root ) {
		std::vector< std::string > files;
		std::error_code            error;
		const fs::path             root = fs::u8path( game_root );
		for( fs::directory_iterator folder{ root, error }, end; !error && folder != end; folder.increment( error ) ) {
			const std::string name = folder->path( ).filename( ).u8string( );
			if( !folder->is_directory( error ) || ( name.rfind( "portal2", 0 ) != 0 && name != "update" ) )
				continue;

			for( fs::recursive_directory_iterator
			         entry{ folder->path( ), fs::directory_options::skip_permission_denied, error },
			     last;
			     !error && entry != last; entry.increment( error ) ) {
				if( !entry->is_regular_file( error ) )
					continue;
				// relative to the game folder: a demo never carries where
				// the player installed the game.
				std::string path = entry->path( ).lexically_relative( root ).u8string( );
				std::replace( path.begin( ), path.end( ), '\\', '/' );
				if( run_file( "/" + path ) )
					files.push_back( std::move( path ) );
			}
			error.clear( );
		}
		std::sort( files.begin( ), files.end( ) );

		return files;
	}

	void feature_text( char* out, std::size_t size, feature_t which, const stamp_feature_t& feature ) noexcept {
		const char*        state  = !feature.m_available ? "unavailable" : feature.m_active ? "active" : "off";
		const run_status_t status = feature.m_run_allowed ? run_status_t::allowed : feature_info( which ).m_run_status;
		std::snprintf( out, size, "%d %s %s", feature.m_value, state, run_status_name( status ) );
	}

	std::string badge_reasons( std::uint32_t reasons ) {
		std::string text;
		for( std::uint32_t reason = 0; reason < static_cast< std::uint32_t >( run_mode::reason_t::count ); ++reason ) {
			if( reasons >> reason & 1u )
				text += std::string{ text.empty( ) ? "" : "; " } +
				        run_mode::reason_text( static_cast< run_mode::reason_t >( reason ) );
		}

		return text.empty( ) ? "none" : text;
	}

	std::string fold_path( const std::string& path ) {
		std::string folded = path;
		for( char& character : folded ) {
			if( character == '\\' )
				character = '/';
			else if( character >= 'A' && character <= 'Z' )
				character = static_cast< char >( character - 'A' + 'a' );
		}

		return folded;
	}

	namespace {
		// path's part below folder (both folded), with '/': false when path
		// isn't inside folder.
		bool inside( const std::string& folded, const std::string& folder, const char* path, std::string& below ) {
			if( folder.empty( ) || folded.size( ) <= folder.size( ) + 1 ||
			    folded.compare( 0, folder.size( ), folder ) != 0 || folded[ folder.size( ) ] != '/' )
				return false;
			below = std::string( path ).substr( folder.size( ) + 1 );
			std::replace( below.begin( ), below.end( ), '\\', '/' );
			return true;
		}
	}

	bool classify( const classify_t& where, const char* path, bool server_plugin, stamp_module_t& out ) {
		if( !path || !path[ 0 ] )
			return false;

		const std::string folded = fold_path( path );
		const std::size_t slash  = folded.rfind( '/' );
		out                      = { };
		out.m_path               = path;
		out.m_file               = std::string( path ).substr( slash == std::string::npos ? 0 : slash + 1 );
		if( server_plugin ) {
			out.m_kind = stamp::kind_server_plugin;
			return true;
		}

		const auto name = where.m_names.find( folded );
		if( folded == where.m_client_library ||
		    std::find( where.m_mods.begin( ), where.m_mods.end( ), folded ) != where.m_mods.end( ) ) {
			out.m_kind = stamp::kind_registered;
			out.m_name = folded == where.m_client_library ? stamp::client_name
			             : name != where.m_names.end( )   ? name->second
			                                              : std::string{ };
			return true;
		}

		// anything else the client loads from its own folder (the bundled
		// DXVK, helper libraries): part of the client, under no name, by its
		// path in that folder.
		const std::size_t client_slash = where.m_client_library.rfind( '/' );
		if( client_slash != std::string::npos &&
		    inside( folded, where.m_client_library.substr( 0, client_slash ), path, out.m_file ) ) {
			out.m_kind = stamp::kind_registered;
			return true;
		}

		// the game's own binaries, by their path in its folder: a demo never
		// carries where the player installed the game.
		if( !inside( folded, where.m_game_root, path, out.m_file ) )
			return false;
		out.m_kind = stamp::kind_first_party;
		return true;
	}

	// ---- DemoStamps ---------------------------------------------------------------

	DemoStamps::~DemoStamps( ) {
		remove( );
	}

	bool DemoStamps::install( const stamps_sources_t& sources ) {
		remove( );
		if( !sources.m_events || !sources.m_sink || !sources.m_state )
			return false;

		m_sources = sources;
		if( !m_sources.m_unix_milliseconds )
			m_sources.m_unix_milliseconds = &system_milliseconds;

		Events&    events = *m_sources.m_events;
		const bool added  = events.add_listener< frame_event_t >( &on_frame, this ) &&
		                   events.add_listener< map_loaded_event_t >( &on_map_loaded, this ) &&
		                   events.add_listener< timer_start_event_t >( &on_timer_start, this ) &&
		                   events.add_listener< timer_split_event_t >( &on_timer_split, this ) &&
		                   events.add_listener< timer_reset_event_t >( &on_timer_reset, this ) &&
		                   events.add_listener< timer_finish_event_t >( &on_timer_finish, this ) &&
		                   events.add_listener< cm_timer_stop_event_t >( &on_cm_timer_stop, this ) &&
		                   events.add_listener< restart_event_t >(
		                       []( void* context, const restart_event_t& ) {
			                       auto* stamps = static_cast< DemoStamps* >( context );
			                       stamps->speedrun( false, stamps->m_tick - stamps->m_start_tick );
		                       },
		                       this ) &&
		                   events.add_listener< client_shutdown_event_t >(
		                       []( void* context, const client_shutdown_event_t& ) {
			                       // the game quits: the engine stopped a recording
			                       // still running just before, and its signature is
			                       // appended now, before the process can end. the
			                       // worker's hashing stops short; signatures don't.
			                       auto* stamps   = static_cast< DemoStamps* >( context );
			                       stamps->m_stop = true;
			                       if( stamps->m_sources.m_files )
				                       stamps->m_sources.m_files->flush( );
			                       stamps->m_hashing.flush( );
		                       },
		                       this ) &&
		                   events.add_listener< level_end_event_t >(
		                       []( void* context, const level_end_event_t& ) {
			                       auto* stamps = static_cast< DemoStamps* >( context );
			                       stamps->speedrun( false, stamps->m_tick - stamps->m_start_tick );
			                       stamps->m_pending_count = 0;
		                       },
		                       this );
		Config* const config = m_sources.m_settings.m_config;
		if( !added || ( config && !config->add_listener( &on_setting, this ) ) ) {
			events.remove_listeners( this );
			m_sources = { };
			return false;
		}

		StampSink::file_listener_t listener{ };
		listener.m_context = this;
		listener.m_ready   = []( void* context ) { static_cast< DemoStamps* >( context )->file_ready( ); };
		listener.m_closed  = []( void* context, const char* path, bool continues ) {
            static_cast< DemoStamps* >( context )->file_closed( path, continues );
		};
		m_sources.m_sink->set_file_listener( listener );

		m_stop      = false;
		m_installed = true;
		m_hashing.start( );
		m_hashing.post( [ this ] { hash_files( ); } );
		return true;
	}

	void DemoStamps::remove( ) {
		if( m_sources.m_events )
			m_sources.m_events->remove_listeners( this );
		if( m_sources.m_settings.m_config )
			m_sources.m_settings.m_config->remove_listener( &on_setting, this );
		if( m_sources.m_sink ) {
			m_sources.m_sink->set_variable_listener( nullptr, nullptr );
			m_sources.m_sink->set_file_listener( { } );
		}
		m_stop = true;
		m_hashing.stop( );
		m_sources        = { };
		m_installed      = false;
		m_recording      = false;
		m_stamping       = false;
		m_pending_count  = 0;
		m_queued_count   = 0;
		m_has_run_save   = false;
		m_dropped        = 0;
		m_start_listener = nullptr;
		m_start_context  = nullptr;
		m_bindings.clear( );
		m_record.clear( );
		m_seen.clear( );
		m_missing.clear( );
		m_modpacks.clear( );
		m_files.clear( );
		m_files_ready = false;
		const std::lock_guard lock{ m_hash_mutex };
		m_hashes.clear( );
	}

	// the binaries first: every demo's signature carries them. the game
	// files after, a few hundred at most.
	void DemoStamps::hash_files( ) {
		std::uint32_t crc{ };
		for( const std::string& binary : m_sources.m_binaries ) {
			std::string bytes;
			if( p2sr::read_file( binary, bytes, 256 * 1024 * 1024 ) )
				crc = crc32( bytes.data( ), bytes.size( ), crc );
		}
		m_binaries_crc.store( crc, std::memory_order_release );

		// the client starts before the engine: the game folder is known
		// once the engine is loaded.
		std::string root;
		while( m_sources.m_game_root && !m_stop ) {
			root = m_sources.m_game_root( );
			if( !root.empty( ) )
				break;
			std::this_thread::sleep_for( std::chrono::milliseconds( 250 ) );
		}
		if( !root.empty( ) ) {
			for( std::string& path : run_files( root ) ) {
				if( m_stop )
					return;
				std::uint32_t sum{ };
				if( file_crc32( ( fs::u8path( root ) / fs::u8path( path ) ).u8string( ), sum ) )
					m_files.push_back( { std::move( path ), sum } );
			}
		}
		m_files_ready.store( true, std::memory_order_release );
	}

	const char* DemoStamps::hash( const std::string& path, blake3_digest_t& digest ) {
		const std::string folded = fold_path( path );
		{
			const std::lock_guard lock{ m_hash_mutex };
			const auto            found = m_hashes.find( folded );
			if( found != m_hashes.end( ) ) {
				digest = found->second;
				return nullptr;
			}
		}

		if( !file_blake3( path, digest ) ) {
			std::error_code error;
			return fs::exists( fs::u8path( path ), error ) ? "the file couldn't be read" : "the file isn't on disk";
		}
		const std::lock_guard lock{ m_hash_mutex };
		m_hashes[ folded ] = digest;
		return nullptr;
	}

	std::vector< stamp::plugin_entry_t > DemoStamps::scan( ) {
		struct context_t {
			DemoStamps*                   m_stamps;
			classify_t                    m_where;
			std::vector< stamp_module_t > m_modules;
		};
		context_t   context{ this, { }, {} };
		classify_t& where      = context.m_where;
		where.m_client_library = fold_path( m_sources.m_client_library );
		if( m_sources.m_game_root )
			where.m_game_root = fold_path( m_sources.m_game_root( ) );
		if( m_sources.m_native_mods ) {
			std::vector< stamp_mod_t > mods;
			m_sources.m_native_mods( m_sources.m_context, mods );
			for( const stamp_mod_t& mod : mods )
				where.m_mods.push_back( fold_path( mod.m_library ) );
		}
		for( const auto& [ library, binding ] : m_bindings )
			where.m_names[ library ] = binding.m_name;

		os::for_each_module(
		    []( const os::module_info_t& module, void* data ) {
			    auto&      context       = *static_cast< context_t* >( data );
			    const bool server_plugin = context.m_stamps->m_sources.m_server_plugin &&
			                               context.m_stamps->m_sources.m_server_plugin( module.m_base );
			    stamp_module_t found{ };
			    if( classify( context.m_where, module.m_path, server_plugin, found ) )
				    context.m_modules.push_back( std::move( found ) );
			    return true;
		    },
		    &context );

		// the client's own entry first: its messages come under its name.
		std::stable_partition( context.m_modules.begin( ), context.m_modules.end( ),
		                       []( const stamp_module_t& module ) { return module.m_name == stamp::client_name; } );
		// one that can't be hashed stays listed, its hash zeros.
		std::vector< stamp::plugin_entry_t > entries;
		m_missing.clear( );
		for( const stamp_module_t& module : context.m_modules ) {
			stamp::plugin_entry_t entry{ module.m_kind, module.m_name, module.m_file, {} };
			if( const char* reason = hash( module.m_path, entry.m_hash ) )
				m_missing.emplace_back( module.m_file, reason );
			if( std::find( m_seen.begin( ), m_seen.end( ), entry ) == m_seen.end( ) )
				m_seen.push_back( entry );
			entries.push_back( std::move( entry ) );
		}

		return entries;
	}

	void DemoStamps::write_record( bool always ) {
		std::vector< stamp::plugin_entry_t > entries = scan( );
		if( !always && entries == m_record )
			return;

		m_record = std::move( entries );
		for( const stamp::MessageWriter& message : stamp::record( m_record ) )
			write( message );
		for( const auto& [ file, reason ] : m_missing )
			write( stamp::hash_missing( file.c_str( ), reason ) );
	}

	// the libraries loaded now, hashed on the worker so the next file's
	// record doesn't wait for them.
	void DemoStamps::prefetch( ) {
		std::vector< std::string > paths;
		os::for_each_module(
		    []( const os::module_info_t& module, void* data ) {
			    static_cast< std::vector< std::string >* >( data )->emplace_back( module.m_path );
			    return true;
		    },
		    &paths );
		// the chosen run save too: a run's start reads its hash from the cache.
		stamp_run_save_t save{ };
		if( m_sources.m_run_save && m_sources.m_run_save( m_sources.m_context, save ) )
			paths.push_back( std::move( save.m_path ) );
		m_hashing.post( [ this, paths = std::move( paths ) ] {
			// only the record's: the classification needs the game thread's
			// state, so the worker takes what's under the game folder or the
			// client's and leaves the rest for the scan.
			for( const std::string& path : paths ) {
				if( m_stop )
					return;
				blake3_digest_t digest{ };
				hash( path, digest );
			}
		} );
	}

	void DemoStamps::write( const stamp::MessageWriter& message ) {
		if( !m_recording || !message.ok( ) )
			return;
		if( m_stamping && m_sources.m_sink->ready( ) ) {
			write_now( message );
			return;
		}

		// the demo doesn't take data between a level's sign-on and its full
		// update, nor while a level change winds the old file down (its tick
		// below 0): it waits for the next file's start, the oldest going
		// first when there's no room.
		if( m_queued_count == max_queued ) {
			std::move( m_queued.begin( ) + 1, m_queued.end( ), m_queued.begin( ) );
			--m_queued_count;
			if( m_dropped++ == 0 )
				copy_text( m_dropped_from, m_file_map );
		}
		m_queued[ m_queued_count++ ] = message;
	}

	void DemoStamps::write_now( const stamp::MessageWriter& message ) {
		m_sources.m_sink->write( message.data( ), message.size( ) );
	}

	// the mode, the run status, the badge and the feature rows: all of them,
	// or the ones that changed since the last time.
	void DemoStamps::write_state( bool all ) {
		stamp_state_t state{ };
		m_sources.m_state( m_sources.m_context, state );
		if( all || state.m_mode != m_state.m_mode )
			write( stamp::text_message( stamp::message_mode, run_mode_name( state.m_mode ) ) );
		if( all || state.m_run_status != m_state.m_run_status )
			write( stamp::text_message( stamp::message_run_status, run_status_name( state.m_run_status ) ) );
		if( all || !m_badge_written || state.m_badge.m_level != m_badge_level ||
		    state.m_badge.m_reasons != m_badge_reasons ) {
			m_badge_written = true;
			m_badge_level   = state.m_badge.m_level;
			m_badge_reasons = state.m_badge.m_reasons;
			write( stamp::pair_message( stamp::message_badge, run_mode::level_class( m_badge_level ),
			                            badge_reasons( m_badge_reasons ).c_str( ) ) );
		}
		for( std::size_t index = 0; index < feature_count; ++index ) {
			const stamp_feature_t& now    = state.m_features[ index ];
			const stamp_feature_t& before = m_state.m_features[ index ];
			if( !all && now.m_value == before.m_value && now.m_available == before.m_available &&
			    now.m_active == before.m_active && now.m_run_allowed == before.m_run_allowed )
				continue;

			char value[ 64 ]{ };
			feature_text( value, sizeof( value ), static_cast< feature_t >( index ), now );
			write( stamp::pair_message( stamp::message_feature, feature_table[ index ].m_name, value ) );
		}
		m_state = state;
	}

	void DemoStamps::write_files( ) {
		m_files_written = true;
		for( const file_sum_t& file : m_files )
			write( stamp::file_checksum( file.m_crc, file.m_path.c_str( ) ) );
	}

	// a timer entry now, or once a recording takes custom data.
	void DemoStamps::timer_entry( const char* event, const char* fields ) {
		char text[ 256 ]{ };
		stamp::timer_text( text, sizeof( text ), event, m_sources.m_unix_milliseconds( ), fields );
		if( m_recording ) {
			write( stamp::text_message( stamp::message_timer, text ) );
			return;
		}

		if( m_pending_count == max_pending ) {
			std::move( m_pending.begin( ) + 1, m_pending.end( ), m_pending.begin( ) );
			--m_pending_count;
		}
		copy_text( m_pending[ m_pending_count++ ].m_text, text );
	}

	// the run's end as a timer entry, and a finished one's result. a
	// restart or the level's end is a reset at the game's tick: the demos
	// feature stops the recording there, before the timer says so.
	void DemoStamps::speedrun( bool finished, std::int32_t ticks ) {
		if( !m_running )
			return;

		m_running = false;
		char fields[ 64 ]{ };
		std::snprintf( fields, sizeof( fields ), "%s %d", timer_name( m_timer ), static_cast< int >( ticks ) );
		timer_entry( finished ? "finish" : "reset", fields );
		if( !finished )
			return;

		// the last segment runs from the last split to the end.
		std::array< stamp::segment_t, max_segments + 1 > segments{ };
		std::size_t                                      count = 0;
		for( ; count < m_segment_count; ++count )
			segments[ count ] = { m_segments[ count ].m_name, m_segments[ count ].m_ticks };
		segments[ count++ ] = { "finish", ticks - m_split_ticks };
		write( stamp::speedrun( true, segments.data( ), count ) );
	}

	// a demo file takes data: the record and the snapshot (when, which
	// client, its state, the variables, the game files and the timer's
	// entries so far), then what waited, then the mods' own.
	void DemoStamps::file_ready( ) {
		const bool continued = m_recording;
		m_recording          = true;
		m_stamping           = true;
		m_badge_written      = false;
		m_record.clear( );
		m_seen.clear( );
		write_record( true );

		StampSink& sink = *m_sources.m_sink;
		write( stamp::timestamp( m_sources.m_unix_milliseconds( ) / 1000 ) );
		write( stamp::client( binaries_checksum( ), signature::release_build( ) ? "release" : "development",
		                      m_sources.m_version.c_str( ) ) );
		write_state( true );
		write( stamp::text_message( stamp::message_test_mode,
		                            m_sources.m_test_mode && m_sources.m_test_mode( m_sources.m_context ) ? "on"
		                                                                                                  : "off" ) );
		sink.visit_variables(
		    []( void* context, const char* name, const char* value ) {
			    static_cast< DemoStamps* >( context )->write( stamp::variable( name, value ) );
		    },
		    this );
		write_settings( );
		write_modpacks( true );
		write_places( );
		m_files_written = false;
		if( m_files_ready.load( std::memory_order_acquire ) )
			write_files( );
		for( std::size_t index = 0; index < m_pending_count; ++index )
			write( stamp::text_message( stamp::message_timer, m_pending[ index ].m_text ) );
		m_pending_count = 0;
		if( m_running && m_has_run_save )
			write( m_run_save );
		for( std::size_t index = 0; index < m_queued_count; ++index )
			write_now( m_queued[ index ] );
		m_queued_count = 0;
		copy_text( m_file_map, m_map );
		if( m_dropped > 0 ) {
			write( stamp::dropped( m_dropped, m_dropped_from, m_file_map ) );
			m_dropped = 0;
		}
		if( !continued )
			sink.set_variable_listener( &on_variable, this );
		if( m_start_listener )
			m_start_listener( m_start_context );
	}

	// the engine closed a file: what it saw goes into its signature, which
	// is appended on the worker the demos move files on, before any move.
	void DemoStamps::file_closed( const char* path, bool continues ) {
		m_stamping = false;
		// a library loaded late is in the summary all the same.
		scan( );
		seal( path );
		m_record.clear( );
		m_seen.clear( );
		if( continues )
			return;

		m_sources.m_sink->set_variable_listener( nullptr, nullptr );
		m_recording    = false;
		m_paused       = false;
		m_queued_count = 0;
		m_dropped      = 0;
	}

	void DemoStamps::seal( std::string path ) {
		JobQueue::job_t job = [ path = std::move( path ), summary = m_seen, crc = binaries_checksum( ) ] {
			stamp::seal_file( path, summary, crc );
		};
		if( !m_sources.m_files || !m_sources.m_files->post( job ) )
			m_hashing.post( std::move( job ) );
	}

	void DemoStamps::on_map_loaded( void* context, const map_loaded_event_t& event ) {
		auto* stamps = static_cast< DemoStamps* >( context );
		copy_text( stamps->m_map, event.m_map ? event.m_map : "" );
		stamps->prefetch( );
	}

	// while stamping: pauses, the game files once the worker has them, and
	// changes of the client's state.
	void DemoStamps::on_frame( void* context, const frame_event_t& event ) {
		auto* stamps   = static_cast< DemoStamps* >( context );
		stamps->m_tick = event.m_state->m_tick;
		if( !stamps->m_stamping )
			return;

		const game_state_t& state = *event.m_state;
		if( state.m_interval_per_tick > 0.0f )
			stamps->m_interval = state.m_interval_per_tick;
		if( state.m_paused != stamps->m_paused ) {
			stamps->m_paused       = state.m_paused;
			const std::int64_t now = stamps->m_sources.m_unix_milliseconds( );
			// the ticks the timer added for the pause, by its own count:
			// the records add up to its total.
			const std::int32_t counted = stamps->m_sources.m_timed_pause_ticks
			                                 ? stamps->m_sources.m_timed_pause_ticks( stamps->m_sources.m_context )
			                                 : 0;
			if( state.m_paused ) {
				stamps->m_paused_at      = now;
				stamps->m_paused_counted = counted;
				stamps->timer_entry( "pause", "" );
			} else {
				const double seconds = static_cast< double >( now - stamps->m_paused_at ) / 1000.0;
				const auto   ticks   = static_cast< std::uint32_t >( seconds / stamps->m_interval + 0.5 );
				char         fields[ 32 ]{ };
				std::snprintf( fields, sizeof( fields ), "%u", static_cast< unsigned >( ticks ) );
				stamps->timer_entry( "resume", fields );
				// a run started during the pause counts from 0.
				const std::int32_t added = counted >= stamps->m_paused_counted ? counted - stamps->m_paused_counted
				                                                               : counted;
				stamps->write( stamp::pause( ticks, static_cast< std::uint32_t >( added ) ) );
			}
		}
		if( !stamps->m_files_written && stamps->m_files_ready.load( std::memory_order_acquire ) )
			stamps->write_files( );
		stamps->write_state( false );
	}

	void DemoStamps::on_timer_start( void* context, const timer_start_event_t& event ) {
		auto* stamps = static_cast< DemoStamps* >( context );
		// a new run: what an earlier one left waiting is stale.
		if( !stamps->m_recording )
			stamps->m_pending_count = 0;
		stamps->m_running       = true;
		stamps->m_timer         = event.m_timer;
		stamps->m_segment_count = 0;
		stamps->m_split_ticks   = 0;
		stamps->m_start_tick    = event.m_tick;

		char fields[ 200 ]{ };
		std::snprintf( fields, sizeof( fields ), "%s %d %s %s", timer_name( event.m_timer ),
		               static_cast< int >( event.m_tick ), event.m_category ? event.m_category : "",
		               event.m_map ? event.m_map : "" );
		stamps->timer_entry( "start", fields );

		// a save start: which, its ticks and the save's hash, here and in
		// every later file of the run.
		stamp_run_save_t save{ };
		stamps->m_has_run_save = event.m_timer == timer_kind_t::fullgame && stamps->m_sources.m_run_save &&
		                         stamps->m_sources.m_run_save( stamps->m_sources.m_context, save );
		if( !stamps->m_has_run_save )
			return;
		blake3_digest_t digest{ };
		stamps->hash( save.m_path, digest );
		stamps->m_run_save = stamp::run_save( save.m_start, save.m_ticks,
		                                      fs::u8path( save.m_path ).filename( ).u8string( ).c_str( ), digest );
		stamps->write( stamps->m_run_save );
	}

	void DemoStamps::on_timer_split( void* context, const timer_split_event_t& event ) {
		auto* stamps = static_cast< DemoStamps* >( context );
		if( stamps->m_running && stamps->m_segment_count < max_segments ) {
			segment_t& segment = stamps->m_segments[ stamps->m_segment_count++ ];
			copy_text( segment.m_name, event.m_name ? event.m_name : "" );
			segment.m_ticks       = event.m_segment;
			stamps->m_split_ticks = event.m_ticks;
		}

		char fields[ 160 ]{ };
		std::snprintf( fields, sizeof( fields ), "%s %d %d %d %s", timer_name( event.m_timer ),
		               static_cast< int >( event.m_index ), static_cast< int >( event.m_ticks ),
		               static_cast< int >( event.m_segment ), event.m_name ? event.m_name : "" );
		stamps->timer_entry( "split", fields );
	}

	void DemoStamps::on_timer_reset( void* context, const timer_reset_event_t& event ) {
		static_cast< DemoStamps* >( context )->speedrun( false, event.m_ticks );
	}

	// a challenge mode run ends at the game's own stop, which the demos
	// feature also stops its recording at: the result goes in first.
	void DemoStamps::on_cm_timer_stop( void* context, const cm_timer_stop_event_t& event ) {
		auto* stamps = static_cast< DemoStamps* >( context );
		if( event.m_finished && stamps->m_timer == timer_kind_t::challenge_mode )
			stamps->speedrun( true, event.m_ticks );
	}

	void DemoStamps::on_timer_finish( void* context, const timer_finish_event_t& event ) {
		static_cast< DemoStamps* >( context )->speedrun( true, event.m_ticks );
	}

	// every recorded client setting, with the pictures they draw.
	void DemoStamps::write_settings( ) {
		std::vector< stamp::MessageWriter > messages;
		all_setting_messages( m_sources.m_settings, messages );
		for( const stamp::MessageWriter& message : messages )
			write( message );
	}

	void DemoStamps::write_modpacks( bool always ) {
		std::vector< stamp::modpack_t > packs;
		if( m_sources.m_modpacks )
			m_sources.m_modpacks( m_sources.m_context, packs );
		if( !always && packs == m_modpacks )
			return;

		m_modpacks = std::move( packs );
		for( const stamp::MessageWriter& message : stamp::modpacks( m_modpacks ) )
			write( message );
	}

	void DemoStamps::input( bool pressed, const char* key, const char* actions ) {
		if( !m_recording || !m_stamping || !m_sources.m_sink->ready( ) )
			return;
		const stamp::MessageWriter message = stamp::input( pressed, key, actions );
		if( message.ok( ) )
			write_now( message );
	}

	// the values by place holding as the file starts, set before it too.
	void DemoStamps::write_places( ) {
		std::vector< stamp::place_t > places;
		if( m_sources.m_places )
			m_sources.m_places( m_sources.m_context, places );
		for( stamp::place_t& place : places ) {
			place.m_trigger = "holding at the start";
			write( stamp::place( place ) );
		}
	}

	void DemoStamps::place_changed( const stamp::place_t& change ) {
		if( m_recording )
			write( stamp::place( change ) );
	}

	void DemoStamps::modpacks_changed( ) {
		if( m_recording )
			write_modpacks( false );
	}

	void DemoStamps::on_setting( void* context, setting_id_t setting ) {
		auto* stamps = static_cast< DemoStamps* >( context );
		if( !stamps->m_recording )
			return;
		std::vector< stamp::MessageWriter > messages;
		setting_messages( stamps->m_sources.m_settings, setting, messages );
		for( const stamp::MessageWriter& message : messages )
			stamps->write( message );
	}

	void DemoStamps::on_variable( void* context, const char* name, const char* value ) {
		static_cast< DemoStamps* >( context )->write( stamp::variable( name, value ) );
	}

	// ---- PluginDataHost: the native mods' demo data -----------------------------------

	bool DemoStamps::register_name( const char* library, const char* name, std::uint8_t version ) {
		if( !library || !stamp::valid_name( name ) )
			return false;

		// SAR's is reserved, the client's is its own, and a name is one
		// library's in any case (S7).
		const std::string folded = fold_path( library );
		const std::string lower  = fold_path( name );
		if( lower == "sar" || lower == fold_path( stamp::client_name ) || m_bindings.count( folded ) )
			return false;
		for( const auto& [ other, binding ] : m_bindings ) {
			if( fold_path( binding.m_name ) == lower )
				return false;
		}

		m_bindings[ folded ] = { name, version };
		// the record in effect lists the name before the mod's first message.
		if( m_stamping )
			write_record( false );
		return true;
	}

	bool DemoStamps::write( const char* library, const void* data, std::size_t size ) {
		const auto binding = library ? m_bindings.find( fold_path( library ) ) : m_bindings.end( );
		if( binding == m_bindings.end( ) || !m_recording || ( size && !data ) )
			return false;

		stamp::MessageWriter message = stamp::plugin_data( binding->second.m_name.c_str( ), binding->second.m_version );
		message.bytes( data, size );
		if( !message.ok( ) )
			return false;

		write( message );
		return true;
	}

	void DemoStamps::libraries_changed( ) {
		if( m_stamping )
			write_record( false );
	}

	void DemoStamps::set_start_listener( start_fn_t listener, void* context ) {
		m_start_listener = listener;
		m_start_context  = context;
	}
}
