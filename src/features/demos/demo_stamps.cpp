#include "demo_stamps.h"

#include "files.h"
#include "text.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <system_error>

namespace p2sr::demos {
	namespace {
		namespace fs = std::filesystem;

		std::int64_t system_milliseconds( ) {
			return std::chrono::duration_cast< std::chrono::milliseconds >( std::chrono::system_clock::now( ).time_since_epoch( ) ).count( );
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
		if( ends_with( lower, "/portal2/pak01_dir.vpk" ) || ends_with( lower, "/portal2_dlc1/pak01_dir.vpk" ) || ends_with( lower, "/portal2_dlc2/pak01_dir.vpk" ) )
			return true;
		const std::size_t dlc = lower.find( "/portal2_dlc" );
		return dlc != std::string::npos && lower.find( "/portal2_dlc1/" ) == std::string::npos && lower.find( "/portal2_dlc2/" ) == std::string::npos;
	}

	std::vector< std::string > run_files( const std::string& game_root ) {
		std::vector< std::string > files;
		std::error_code            error;
		const fs::path             root = fs::u8path( game_root );
		for( fs::directory_iterator folder{ root, error }, end; !error && folder != end; folder.increment( error ) ) {
			const std::string name = folder->path( ).filename( ).u8string( );
			if( !folder->is_directory( error ) || ( name.rfind( "portal2", 0 ) != 0 && name != "update" ) )
				continue;

			for( fs::recursive_directory_iterator entry{ folder->path( ), fs::directory_options::skip_permission_denied, error }, last; !error && entry != last;
			     entry.increment( error ) ) {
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
		const char* state = !feature.m_available ? "unavailable" : feature.m_active ? "active"
		                                                                            : "off";
		std::snprintf( out, size, "%d %s %s", feature.m_value, state, run_status_name( feature_info( which ).m_run_status ) );
	}

	void badge_fields( run_mode::badge_level_t level, std::uint32_t reasons, stamp::seal_fields_t& fields ) {
		fields.m_badge = run_mode::level_class( level );
		fields.m_badge_reasons.clear( );
		for( std::uint32_t reason = 0; reason < static_cast< std::uint32_t >( run_mode::reason_t::count ); ++reason ) {
			if( reasons >> reason & 1u )
				fields.m_badge_reasons += std::string{ fields.m_badge_reasons.empty( ) ? "" : "; " } + run_mode::reason_text( static_cast< run_mode::reason_t >( reason ) );
		}
		if( fields.m_badge_reasons.empty( ) )
			fields.m_badge_reasons = "none";
	}

	std::string mods_field( const std::vector< stamp_mod_t >& mods ) {
		std::string field;
		for( const stamp_mod_t& mod : mods )
			field += ( field.empty( ) ? "" : ", " ) + mod.m_id + " " + mod.m_sha256;

		return field.empty( ) ? "none" : field;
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
		const bool added  = events.add_listener< demo_start_event_t >( &on_demo_start, this ) && events.add_listener< demo_stop_event_t >( &on_demo_stop, this ) &&
		                   events.add_listener< frame_event_t >( &on_frame, this ) && events.add_listener< timer_start_event_t >( &on_timer_start, this ) &&
		                   events.add_listener< timer_split_event_t >( &on_timer_split, this ) && events.add_listener< timer_reset_event_t >( &on_timer_reset, this ) &&
		                   events.add_listener< timer_finish_event_t >( &on_timer_finish, this ) && events.add_listener< cm_timer_stop_event_t >( &on_cm_timer_stop, this ) &&
		                   events.add_listener< restart_event_t >(
		                       []( void* context, const restart_event_t& ) {
			                       auto* stamps = static_cast< DemoStamps* >( context );
			                       stamps->speedrun( false, stamps->m_tick - stamps->m_start_tick );
		                       },
		                       this ) &&
		                   events.add_listener< level_end_event_t >(
		                       []( void* context, const level_end_event_t& ) {
			                       auto* stamps = static_cast< DemoStamps* >( context );
			                       stamps->speedrun( false, stamps->m_tick - stamps->m_start_tick );
			                       stamps->m_pending_count = 0;
		                       },
		                       this );
		if( !added ) {
			events.remove_listeners( this );
			m_sources = { };
			return false;
		}

		m_stop      = false;
		m_installed = true;
		m_worker    = std::thread( [ this ] {
            hash_files( );
        } );
		return true;
	}

	void DemoStamps::remove( ) {
		if( m_sources.m_events )
			m_sources.m_events->remove_listeners( this );
		if( m_sources.m_sink && m_stamping )
			m_sources.m_sink->set_variable_listener( nullptr, nullptr );
		m_stop = true;
		if( m_worker.joinable( ) )
			m_worker.join( );
		m_sources       = { };
		m_installed     = false;
		m_stamping      = false;
		m_pending_count = 0;
	}

	// the binaries first: every demo's checksum carries them. the game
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

	stamp::seal_fields_t DemoStamps::seal_fields( ) const {
		stamp::seal_fields_t fields;
		if( m_badge_seen )
			badge_fields( m_badge_level, m_badge_reasons, fields );
		if( m_sources.m_native_mods ) {
			std::vector< stamp_mod_t > mods;
			m_sources.m_native_mods( m_sources.m_context, mods );
			fields.m_mods = mods_field( mods );
		}
		if( m_sources.m_test_mode )
			fields.m_test_mode = m_sources.m_test_mode( m_sources.m_context ) ? "on" : "off";

		return fields;
	}

	bool DemoStamps::seal( const std::string& path, const stamp::seal_fields_t& fields ) const {
		return stamp::seal_file( path, binaries_checksum( ), fields );
	}

	void DemoStamps::write( const stamp::MessageWriter& message ) {
		if( m_stamping && message.ok( ) && m_enabled.load( std::memory_order_relaxed ) )
			m_sources.m_sink->write( message.data( ), message.size( ) );
	}

	void DemoStamps::write_variable( const char* name, const char* value ) {
		write( stamp::variable( name, value ) );
	}

	// the mode, the run status and the feature rows: all of them, or the
	// ones that changed since the last time.
	void DemoStamps::write_state( bool all ) {
		stamp_state_t state{ };
		m_sources.m_state( m_sources.m_context, state );
		// the seal keeps the worst badge of the recording and every reason it gave.
		if( !m_badge_seen || state.m_badge.m_level > m_badge_level )
			m_badge_level = state.m_badge.m_level;
		m_badge_reasons = ( m_badge_seen ? m_badge_reasons : 0u ) | state.m_badge.m_reasons;
		m_badge_seen    = true;
		if( all || state.m_mode != m_state.m_mode )
			write_variable( stamp::mode_entry, run_mode_name( state.m_mode ) );
		if( all || state.m_run_status != m_state.m_run_status )
			write_variable( stamp::run_status_entry, run_status_name( state.m_run_status ) );
		for( std::size_t index = 0; index < feature_count; ++index ) {
			const stamp_feature_t& now    = state.m_features[ index ];
			const stamp_feature_t& before = m_state.m_features[ index ];
			if( !all && now.m_value == before.m_value && now.m_available == before.m_available && now.m_active == before.m_active )
				continue;

			char name[ 96 ]{ };
			char value[ 64 ]{ };
			std::snprintf( name, sizeof( name ), "%s%s", stamp::feature_prefix, feature_table[ index ].m_name );
			feature_text( value, sizeof( value ), static_cast< feature_t >( index ), now );
			write_variable( name, value );
		}
		m_state = state;
	}

	void DemoStamps::write_files( ) {
		m_files_written = true;
		for( const file_sum_t& file : m_files )
			write( stamp::file_checksum( file.m_crc, file.m_path.c_str( ) ) );
	}

	// a timer entry now, or once the recording takes custom data.
	void DemoStamps::timer_entry( const char* event, const char* fields ) {
		char text[ 256 ]{ };
		stamp::timer_text( text, sizeof( text ), event, m_sources.m_unix_milliseconds( ), fields );
		if( m_stamping ) {
			write_variable( stamp::timer_entry, text );
			return;
		}

		if( m_pending_count == max_pending ) {
			std::move( m_pending.begin( ) + 1, m_pending.end( ), m_pending.begin( ) );
			--m_pending_count;
		}
		copy_text( m_pending[ m_pending_count++ ].m_text, text );
	}

	// the run's end as a timer entry, and a finished one's result as SAR's
	// message. a restart or the level's end is a reset at the game's tick:
	// the demos feature stops the recording there, before the timer says so.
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

	void DemoStamps::on_demo_start( void* context, const demo_start_event_t& event ) {
		auto*      stamps    = static_cast< DemoStamps* >( context );
		StampSink& sink      = *stamps->m_sources.m_sink;
		stamps->m_badge_seen = false;
		stamps->m_stamping   = stamps->m_enabled.load( std::memory_order_relaxed ) && sink.ours( event.m_name ) && sink.ready( );
		if( !stamps->m_stamping )
			return;

		// the snapshot: when, which client, its state, the variables, the
		// game files and the timer's entries so far.
		stamps->write( stamp::timestamp( stamps->m_sources.m_unix_milliseconds( ) / 1000 ) );
		const std::string client = "P2SR Client " + stamps->m_sources.m_version;
		stamps->write_variable( stamp::client_entry, client.c_str( ) );
		char checksum[ 12 ]{ };
		std::snprintf( checksum, sizeof( checksum ), "%08x", static_cast< unsigned >( stamps->binaries_checksum( ) ) );
		stamps->write_variable( stamp::binaries_entry, checksum );
		stamps->write_state( true );
		sink.visit_variables(
		    []( void* context, const char* name, const char* value ) {
			    static_cast< DemoStamps* >( context )->write_variable( name, value );
		    },
		    stamps );
		stamps->m_files_written = false;
		if( stamps->m_files_ready.load( std::memory_order_acquire ) )
			stamps->write_files( );
		for( std::size_t index = 0; index < stamps->m_pending_count; ++index )
			stamps->write_variable( stamp::timer_entry, stamps->m_pending[ index ].m_text );
		stamps->m_pending_count = 0;
		sink.set_variable_listener( &on_variable, stamps );
	}

	void DemoStamps::on_demo_stop( void* context, const demo_stop_event_t& ) {
		auto* stamps = static_cast< DemoStamps* >( context );
		if( stamps->m_stamping )
			stamps->m_sources.m_sink->set_variable_listener( nullptr, nullptr );
		stamps->m_stamping      = false;
		stamps->m_paused        = false;
		stamps->m_pending_count = 0;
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
			if( state.m_paused ) {
				stamps->m_paused_at = now;
				stamps->timer_entry( "pause", "" );
			} else {
				const double seconds = static_cast< double >( now - stamps->m_paused_at ) / 1000.0;
				const auto   ticks   = static_cast< std::uint32_t >( seconds / stamps->m_interval + 0.5 );
				char         fields[ 32 ]{ };
				std::snprintf( fields, sizeof( fields ), "%u", static_cast< unsigned >( ticks ) );
				stamps->timer_entry( "resume", fields );
				stamps->write( stamp::pause( ticks, false ) );
			}
		}
		if( !stamps->m_files_written && stamps->m_files_ready.load( std::memory_order_acquire ) )
			stamps->write_files( );
		stamps->write_state( false );
	}

	void DemoStamps::on_timer_start( void* context, const timer_start_event_t& event ) {
		auto* stamps = static_cast< DemoStamps* >( context );
		// a new run: what an earlier one left waiting is stale.
		if( !stamps->m_stamping )
			stamps->m_pending_count = 0;
		stamps->m_running       = true;
		stamps->m_timer         = event.m_timer;
		stamps->m_segment_count = 0;
		stamps->m_split_ticks   = 0;
		stamps->m_start_tick    = event.m_tick;

		char fields[ 200 ]{ };
		std::snprintf( fields, sizeof( fields ), "%s %d %s %s", timer_name( event.m_timer ), static_cast< int >( event.m_tick ), event.m_category ? event.m_category : "",
		               event.m_map ? event.m_map : "" );
		stamps->timer_entry( "start", fields );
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
		std::snprintf( fields, sizeof( fields ), "%s %d %d %d %s", timer_name( event.m_timer ), static_cast< int >( event.m_index ), static_cast< int >( event.m_ticks ),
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

	void DemoStamps::on_variable( void* context, const char* name, const char* value ) {
		auto* stamps = static_cast< DemoStamps* >( context );
		if( stamps->m_stamping )
			stamps->write_variable( name, value );
	}
}
