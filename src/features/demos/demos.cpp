#include "demos.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <vector>

namespace p2sr::demos {
	namespace {
		namespace fs = std::filesystem;

		constexpr char magic[ 8 ]{ 'H', 'L', '2', 'D', 'E', 'M', 'O', '\0' };

		std::int64_t system_unix_time( ) {
			return static_cast< std::int64_t >( std::time( nullptr ) );
		}

		template < typename value_t >
		value_t read( const std::uint8_t* bytes, std::size_t& offset ) noexcept {
			value_t value;
			std::memcpy( &value, bytes + offset, sizeof( value ) );
			offset += sizeof( value );
			return value;
		}

		// a 260-byte string; false without a terminator inside it.
		bool read_string( const std::uint8_t* bytes, std::size_t& offset, char ( &out )[ 260 ] ) noexcept {
			std::memcpy( out, bytes + offset, sizeof( out ) );
			offset += sizeof( out );
			return std::memchr( out, '\0', sizeof( out ) ) != nullptr;
		}

		// days since 1970-01-01 to a civil date (Howard Hinnant's algorithm).
		void civil_date( std::int64_t days, int& year, unsigned& month, unsigned& day ) noexcept {
			days += 719468;
			const std::int64_t era = ( days >= 0 ? days : days - 146096 ) / 146097;
			const auto         doe = static_cast< unsigned >( days - era * 146097 );
			const unsigned     yoe = ( doe - doe / 1460 + doe / 36524 - doe / 146096 ) / 365;
			const unsigned     doy = doe - ( 365 * yoe + yoe / 4 - yoe / 100 );
			const unsigned     mp  = ( 5 * doy + 2 ) / 153;
			day                    = doy - ( 153 * mp + 2 ) / 5 + 1;
			month                  = mp < 10 ? mp + 3 : mp - 9;
			year                   = static_cast< int >( yoe ) + static_cast< int >( era ) * 400 + ( month <= 2 ? 1 : 0 );
		}
	}

	bool parse_header( const std::uint8_t* bytes, std::size_t size, demo_header_t& header ) noexcept {
		if( !bytes || size < header_size || std::memcmp( bytes, magic, sizeof( magic ) ) != 0 )
			return false;

		std::size_t offset        = sizeof( magic );
		header.m_demo_protocol    = read< std::int32_t >( bytes, offset );
		header.m_network_protocol = read< std::int32_t >( bytes, offset );
		if( !read_string( bytes, offset, header.m_server ) || !read_string( bytes, offset, header.m_client ) || !read_string( bytes, offset, header.m_map ) ||
		    !read_string( bytes, offset, header.m_game_directory ) )
			return false;
		header.m_playback_time = read< float >( bytes, offset );
		header.m_ticks         = read< std::int32_t >( bytes, offset );
		header.m_frames        = read< std::int32_t >( bytes, offset );
		header.m_signon_length = read< std::int32_t >( bytes, offset );

		return true;
	}

	bool read_header( const std::string& path, demo_header_t& header ) {
		std::ifstream file( fs::u8path( path ), std::ios::binary );
		std::uint8_t  bytes[ header_size ]{ };
		if( !file.read( reinterpret_cast< char* >( bytes ), sizeof( bytes ) ) )
			return false;

		return parse_header( bytes, sizeof( bytes ), header );
	}

	std::string file_name( const char* map, std::int64_t unix_time, std::int32_t ticks, float interval_per_tick ) {
		int                year{ };
		unsigned           month{ }, day{ };
		const std::int64_t days    = ( unix_time >= 0 ? unix_time : unix_time - 86399 ) / 86400;
		const std::int64_t seconds = unix_time - days * 86400;
		civil_date( days, year, month, day );

		char stamp[ 32 ]{ };
		std::snprintf( stamp, sizeof( stamp ), "%04d%02u%02u-%02u%02u%02u", year, month, day, static_cast< unsigned >( seconds / 3600 ), static_cast< unsigned >( seconds / 60 % 60 ),
		               static_cast< unsigned >( seconds % 60 ) );

		char time[ 24 ]{ "reset" };
		if( ticks >= 0 ) {
			const auto centi   = static_cast< std::int64_t >( std::llround( static_cast< double >( ticks ) * interval_per_tick * 100.0 ) );
			const auto minutes = static_cast< unsigned >( centi / 6000 > 9999 ? 9999 : centi / 6000 );
			if( minutes > 0 )
				std::snprintf( time, sizeof( time ), "%u-%02u.%02u", minutes, static_cast< unsigned >( centi / 100 % 60 ), static_cast< unsigned >( centi % 100 ) );
			else
				std::snprintf( time, sizeof( time ), "%u.%02u", static_cast< unsigned >( centi / 100 ), static_cast< unsigned >( centi % 100 ) );
		}

		return std::string( map ? map : "unknown" ) + "_" + stamp + "_" + time + ".dem";
	}

	std::vector< std::string > to_prune( const demo_t* demos, std::size_t count, std::size_t keep ) {
		std::vector< std::string > prune;
		if( keep == 0 )
			return prune;

		std::size_t kept = 0;
		for( std::size_t index = 0; index < count; ++index ) {
			if( demos[ index ].m_pb )
				continue;
			if( kept < keep )
				++kept;
			else
				prune.emplace_back( demos[ index ].m_file );
		}
		return prune;
	}

	// ---- Demos ------------------------------------------------------------------

	Demos::~Demos( ) {
		remove( );
	}

	bool Demos::install( const demos_sources_t& sources ) {
		if( !sources.m_events || sources.m_folder.empty( ) )
			return false;
		remove( );
		m_sources = sources;
		if( !m_sources.m_unix_time )
			m_sources.m_unix_time = &system_unix_time;

		std::error_code error;
		fs::create_directories( fs::u8path( m_sources.m_folder ), error );

		m_stop   = false;
		m_thread = std::thread( [ this ] {
			worker( );
		} );

		Events& events = *sources.m_events;
		events.add_listener< frame_event_t >( &on_frame, this );
		events.add_listener< level_start_event_t >( &on_level_start, this );
		events.add_listener< cm_timer_stop_event_t >( &on_timer_stop, this );
		events.add_listener< restart_event_t >( &on_restart, this );
		events.add_listener< level_end_event_t >( &on_level_end, this );
		return true;
	}

	void Demos::remove( ) {
		if( m_sources.m_events ) {
			m_sources.m_events->remove_listeners( this );
			if( m_recording )
				finish( -1 );
		}
		if( m_thread.joinable( ) ) {
			{
				const std::lock_guard lock{ m_mutex };
				m_stop = true;
			}
			m_wake.notify_all( );
			m_thread.join( );
		}
		m_sources = { };
	}

	void Demos::post( std::function< void( ) > job ) {
		{
			const std::lock_guard lock{ m_mutex };
			m_jobs.push_back( std::move( job ) );
		}
		m_wake.notify_one( );
	}

	void Demos::worker( ) {
		std::unique_lock lock{ m_mutex };
		while( true ) {
			m_wake.wait( lock, [ this ] {
				return m_stop || !m_jobs.empty( );
			} );
			if( m_jobs.empty( ) && m_stop )
				break;

			std::function< void( ) > job = std::move( m_jobs.front( ) );
			m_jobs.pop_front( );
			m_busy = true;
			lock.unlock( );
			job( );
			lock.lock( );
			m_busy = false;
			if( m_jobs.empty( ) )
				m_idle.notify_all( );
		}
		m_idle.notify_all( );
	}

	void Demos::flush( ) {
		std::unique_lock lock{ m_mutex };
		m_idle.wait( lock, [ this ] {
			return ( m_jobs.empty( ) && !m_busy ) || !m_thread.joinable( );
		} );
	}

	// the attempt ended: stop, move the file into the demos folder under its
	// final name on the worker, index it and prune.
	void Demos::finish( std::int32_t ticks ) {
		m_recording = false;
		m_sources.m_recorder->stop( );

		const std::string source = m_sources.m_recorder->finished_path( m_name.c_str( ) );
		const std::string name   = file_name( m_map.c_str( ), m_started_at, ticks, m_interval );
		const std::string target = m_sources.m_folder + "/" + name;
		const bool        pb     = ticks >= 0 && ( m_previous_pb == no_time || ticks < m_previous_pb );
		post( [ source, target ] {
			std::error_code error;
			fs::rename( fs::u8path( source ), fs::u8path( target ), error );
			if( error ) {
				// another drive: copy, then remove the original.
				error.clear( );
				if( fs::copy_file( fs::u8path( source ), fs::u8path( target ), fs::copy_options::overwrite_existing, error ) )
					fs::remove( fs::u8path( source ), error );
			}
		} );

		Store* store = m_sources.m_store;
		if( !store )
			return;

		demo_t demo{ };
		std::snprintf( demo.m_file, sizeof( demo.m_file ), "%s", name.c_str( ) );
		std::snprintf( demo.m_map, sizeof( demo.m_map ), "%s", m_map.c_str( ) );
		demo.m_ticks       = ticks < 0 ? 0 : ticks;
		demo.m_recorded_at = m_started_at;
		demo.m_pb          = pb;
		store->record_demo( demo );

		// the index is newest first; what's over the limit goes, PBs never.
		if( m_sources.m_keep == 0 )
			return;
		// the store writes on its worker, so its index doesn't hold this
		// demo yet: it goes in front, as the newest.
		std::vector< demo_t > index( m_sources.m_keep + 65 );
		index[ 0 ]                  = demo;
		std::size_t           count = 1;
		std::vector< demo_t > stored( m_sources.m_keep + 64 );
		const std::size_t     found = store->demos( nullptr, stored.data( ), stored.size( ) );
		for( std::size_t entry = 0; entry < found; ++entry ) {
			if( std::strcmp( stored[ entry ].m_file, demo.m_file ) != 0 )
				index[ count++ ] = stored[ entry ];
		}
		for( const std::string& file : to_prune( index.data( ), count, m_sources.m_keep ) ) {
			store->forget_demo( file.c_str( ) );
			const std::string path = m_sources.m_folder + "/" + file;
			post( [ path ] {
				std::error_code error;
				fs::remove( fs::u8path( path ), error );
			} );
		}
	}

	void Demos::on_frame( void* context, const frame_event_t& event ) {
		auto* demos = static_cast< Demos* >( context );
		if( event.m_state->m_interval_per_tick > 0.0f )
			demos->m_interval = event.m_state->m_interval_per_tick;

		// recording that isn't ours means another tool (SAR) records.
		demos->m_other_recording = event.m_state->m_demo_recording && !demos->m_recording;
	}

	void Demos::on_level_start( void* context, const level_start_event_t& event ) {
		auto* demos = static_cast< Demos* >( context );
		if( !demos->m_enabled || demos->m_recording || demos->m_other_recording || !demos->m_sources.m_recorder || !event.m_map || !event.m_map[ 0 ] )
			return;

		demos->m_map            = event.m_map;
		demos->m_started_at     = demos->m_sources.m_unix_time( );
		demos->m_finished_ticks = -1;
		demos->m_name           = "p2sr_" + demos->m_map;

		// the PB before this attempt decides whether it becomes one.
		demos->m_previous_pb = no_time;
		chamber_stats_t stats{ };
		if( demos->m_sources.m_store && demos->m_sources.m_store->chamber( event.m_map, "cm", stats ) )
			demos->m_previous_pb = stats.m_pb_ticks;

		demos->m_recording = demos->m_sources.m_recorder->start( demos->m_name.c_str( ) );
	}

	void Demos::on_timer_stop( void* context, const cm_timer_stop_event_t& event ) {
		auto* demos = static_cast< Demos* >( context );
		if( demos->m_recording && event.m_finished )
			demos->m_finished_ticks = event.m_ticks;
	}

	void Demos::on_restart( void* context, const restart_event_t& ) {
		auto* demos = static_cast< Demos* >( context );
		if( demos->m_recording )
			demos->finish( demos->m_finished_ticks );
	}

	void Demos::on_level_end( void* context, const level_end_event_t& ) {
		auto* demos = static_cast< Demos* >( context );
		if( demos->m_recording )
			demos->finish( demos->m_finished_ticks );
	}
}
