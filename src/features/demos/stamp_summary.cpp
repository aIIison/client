#include "stamp_summary.h"

#include "display_format.h"
#include "ticks.h"
#include "text.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace p2sr::demos {
	namespace {
		// the worst of the run statuses the demo went through.
		int status_rank( const std::string& status ) noexcept {
			if( status == "practice_only" )
				return 2;

			return status == "pending_approval" ? 1 : 0;
		}

		const char* status_label( int rank ) noexcept {
			static constexpr const char* labels[]{ "Allowed", "Pending approval", "Practice only" };
			return labels[ rank ];
		}

		// the n-th space separated field of a timer entry (0 is the event).
		std::string timer_field( const std::string& value, int index ) {
			std::size_t start = 0;

			for( int field = 0; field < index; ++field ) {
				start = value.find( ' ', start );

				if( start == std::string::npos )
					return { };

				++start;
			}

			const std::size_t end = value.find( ' ', start );

			return value.substr( start, end == std::string::npos ? std::string::npos : end - start );
		}

		void print_line( print_fn_t print, void* context, const char* format, const char* first, const char* second ) {
			char line[ 1024 ]{ };
			std::snprintf( line, sizeof( line ), format, first, second );
			print( context, line );
		}
	}

	const char* signature_text( stamp::signed_t signed_state ) noexcept {
		switch( signed_state ) {
		case stamp::signed_t::development:
			return "Development build";
		case stamp::signed_t::release:
			return "Valid (release build)";
		case stamp::signed_t::invalid:
			return "Invalid (edited after signing)";
		case stamp::signed_t::missing:
			break;
		}

		return "Missing";
	}

	namespace {
		// the loaded-plugin record: how many libraries the signature covers,
		// or why the demo doesn't pass.
		void summarize_plugins( const stamp::report_t& report, stamp_summary_t& summary ) {
			if( report.m_records.empty( ) && report.m_signed == stamp::signed_t::missing ) {
				summary.m_verdict = static_cast< std::int32_t >( stamp_verdict_t::none );
				copy_text( summary.m_plugins,
				           report.m_legacy > 0 ? "SourceAutoRecord's older data" : "No plugin data" );
			} else if( stamp::valid( report ) ) {
				summary.m_verdict = static_cast< std::int32_t >( stamp_verdict_t::valid );

				// a library without its hash leaves the check to the verifier.
				const std::size_t missing = stamp::missing_hashes( report ).size( );

				if( missing > 0 )
					std::snprintf(
					    summary.m_plugins, sizeof( summary.m_plugins ), "%u recorded \xC2\xB7 %u without a hash",
					    static_cast< unsigned >( report.m_summary.size( ) ), static_cast< unsigned >( missing ) );
				else
					std::snprintf( summary.m_plugins, sizeof( summary.m_plugins ), "%u recorded",
					               static_cast< unsigned >( report.m_summary.size( ) ) );
			} else {
				summary.m_verdict = static_cast< std::int32_t >( stamp_verdict_t::modified );
				copy_text( summary.m_plugins,
				           report.m_signed == stamp::signed_t::missing ? "Not signed" : "Breaks the demo data format" );
			}
		}

		// what the client's messages add up to.
		struct entry_counts_t {
			bool                  m_practice{ };
			int                   m_status{ };    // status_rank
			std::size_t           m_snapshot{ };  // the console variables at the start
			std::size_t           m_changes{ };   // every change of them and of the client's state after it
			std::size_t           m_files{ };
			std::size_t           m_splits{ };
			std::size_t           m_pauses{ };
			const stamp::entry_t* m_end{ };  // the timer's finish or reset
		};

		entry_counts_t count_entries( const stamp::report_t& report ) {
			entry_counts_t counts;

			for( const stamp::entry_t& entry : report.m_entries ) {
				switch( entry.m_type ) {
				case stamp::message_file:
					++counts.m_files;
					break;
				case stamp::message_pause:
					++counts.m_pauses;
					break;
				case stamp::message_timer:
					if( starts_with( entry.m_value, "split " ) )
						++counts.m_splits;
					else if( starts_with( entry.m_value, "finish " ) || starts_with( entry.m_value, "reset " ) )
						counts.m_end = &entry;

					break;

				case stamp::message_variable:
					if( entry.m_change )
						++counts.m_changes;
					else
						++counts.m_snapshot;

					break;

				// the client's own settings are all written at the start: only
				// their changes count.
				case stamp::message_setting:
				case stamp::message_picture:
				case stamp::message_modpacks:
				case stamp::message_feature:
					counts.m_changes += entry.m_change ? 1 : 0;
					break;
				case stamp::message_mode:
					counts.m_practice = counts.m_practice || entry.m_value == "practice";
					counts.m_changes += entry.m_change ? 1 : 0;
					break;

				case stamp::message_run_status:
					counts.m_status = std::max( counts.m_status, status_rank( entry.m_value ) );
					counts.m_changes += entry.m_change ? 1 : 0;
					break;

				default:
					break;
				}
			}

			return counts;
		}
	}

	void summarize( const stamp::report_t& report, stamp_summary_t& summary, float interval_per_tick ) {
		summary = { };

		if( !report.m_demo ) {
			copy_text( summary.m_plugins, "Not a demo the client can read" );
			copy_text( summary.m_signature, display::missing_text );
			return;
		}

		summary.m_signed = static_cast< std::int32_t >( report.m_signed ) + 1;
		copy_text( summary.m_signature, signature_text( report.m_signed ) );
		summarize_plugins( report, summary );

		const entry_counts_t counts = count_entries( report );

		if( const stamp::entry_t* client = stamp::find( report, stamp::message_client ) )
			std::snprintf( summary.m_client, sizeof( summary.m_client ), "%s \xC2\xB7 %s \xC2\xB7 %s",
			               client->m_value.substr( 0, client->m_value.find( " (" ) ).c_str( ),
			               counts.m_practice ? "Practice mode" : "Run mode", status_label( counts.m_status ) );
		else
			copy_text( summary.m_client, display::missing_text );

		std::snprintf( summary.m_settings, sizeof( summary.m_settings ), "%u at the start \xC2\xB7 %u changes",
		               static_cast< unsigned >( counts.m_snapshot ), static_cast< unsigned >( counts.m_changes ) );

		if( counts.m_files > 0 )
			std::snprintf( summary.m_files, sizeof( summary.m_files ), "%u checked",
			               static_cast< unsigned >( counts.m_files ) );
		else
			copy_text( summary.m_files, display::missing_text );

		if( !counts.m_end ) {
			copy_text( summary.m_timer, display::missing_text );
			return;
		}

		// "<event> <date> <time> UTC <timer> <ticks>"
		const std::string& end = counts.m_end->m_value;
		char               time[ 24 ]{ };
		const auto ticks = static_cast< std::int32_t >( std::strtol( timer_field( end, 5 ).c_str( ), nullptr, 10 ) );

		display::format_time( ticks, time, sizeof( time ), interval_per_tick );
		std::snprintf( summary.m_timer, sizeof( summary.m_timer ), "%s %s \xC2\xB7 %u splits \xC2\xB7 %u pauses",
		               starts_with( end, "finish " ) ? "Finished" : "Reset", time,
		               static_cast< unsigned >( counts.m_splits ), static_cast< unsigned >( counts.m_pauses ) );
	}

	namespace {
		void print_libraries( const stamp::report_t& report, print_fn_t print, void* context ) {
			for( const stamp::plugin_entry_t& entry : report.m_summary )
				print_line( print, context, "signed library: %s %s", stamp::kind_name( entry.m_kind ),
				            ( ( entry.m_name.empty( ) ? "" : entry.m_name + " " ) + entry.m_file + " " +
				              ( stamp::hash_available( entry ) ? blake3_hex( entry.m_hash ) : "hash unavailable" ) )
				                .c_str( ) );

			// each library the client couldn't hash, and why: the signature
			// still holds, the verifier decides.
			const std::vector< stamp::missing_hash_t > missing = stamp::missing_hashes( report );

			if( !report.m_summary.empty( ) )
				print( context,
				       missing.empty( ) ? "library verification: complete" : "library verification: INCOMPLETE" );

			for( const stamp::missing_hash_t& item : missing )
				print_line( print, context, "hash unavailable: %s %s", stamp::kind_name( item.m_entry.m_kind ),
				            ( ( item.m_entry.m_name.empty( ) ? "" : item.m_entry.m_name + " " ) + item.m_entry.m_file +
				              ": " + item.m_reason )
				                .c_str( ) );
		}

		// a line per mounted modpack: "modpack <name> <manifest BLAKE3 hash>",
		// or "modpacks none".
		void print_modpacks( const std::string& where, const std::string& modpacks, print_fn_t print, void* context ) {
			if( modpacks == "none" ) {
				print_line( print, context, "%s: modpacks %s", where.c_str( ), "none" );
				return;
			}

			for( std::size_t start = 0; start < modpacks.size( ); ) {
				const std::size_t end = std::min( modpacks.find( "; ", start ), modpacks.size( ) );
				print_line( print, context, "%s: modpack %s", where.c_str( ),
				            modpacks.substr( start, end - start ).c_str( ) );
				start = end + 2;
			}
		}

		void print_entry( const stamp::entry_t& entry, print_fn_t print, void* context ) {
			char tick[ 16 ]{ };
			std::snprintf( tick, sizeof( tick ), "%d", static_cast< int >( entry.m_tick ) );

			const std::string where = std::string{ entry.m_change ? "change at tick " : "start, tick " } + tick;

			switch( entry.m_type ) {
			case stamp::message_variable:
			case stamp::message_feature:
			case stamp::message_setting:
				print_line( print, context, "%s: %s", where.c_str( ),
				            ( entry.m_name + " = " + entry.m_value ).c_str( ) );
				break;

			case stamp::message_picture:
				print_line( print, context, "%s: picture %s", where.c_str( ),
				            ( entry.m_name + " = " + entry.m_value ).c_str( ) );
				break;

			case stamp::message_file:
				print_line( print, context, "%s: file %s", where.c_str( ),
				            ( entry.m_value + " " + entry.m_name ).c_str( ) );
				break;

			case stamp::message_input:
				print_line( print, context, "tick %s: %s", tick, ( entry.m_name + " ran " + entry.m_value ).c_str( ) );
				break;
			// set by the client, not the player.
			case stamp::message_place:
				print_line( print, context, "%s: %s", where.c_str( ),
				            ( ( entry.m_change ? "automatic by place: " : "by place: " ) + entry.m_name + " = " +
				              entry.m_value )
				                .c_str( ) );
				break;

			case stamp::message_modpacks:
				print_modpacks( where, entry.m_value, print, context );
				break;
			default:
				print_line( print, context, "%s: %s", where.c_str( ),
				            ( entry.m_name + ( entry.m_value.empty( ) ? "" : " " + entry.m_value ) ).c_str( ) );
				break;
			}
		}

		// the pauses the timer counted add up to what it added for them, each
		// once.
		void print_pauses( const stamp::report_t& report, print_fn_t print, void* context ) {
			std::size_t pauses{ }, timed{ };
			long        counted{ };

			for( const stamp::entry_t& entry : report.m_entries ) {
				if( entry.m_type != stamp::message_pause )
					continue;

				++pauses;

				const std::size_t at = entry.m_value.find( "timed: " );

				if( at != std::string::npos ) {
					++timed;
					counted += std::strtol( entry.m_value.c_str( ) + at + 7, nullptr, 10 );
				}
			}

			if( pauses == 0 )
				return;

			char line[ 200 ]{ };
			std::snprintf( line, sizeof( line ), "pauses: %u, %u timed, %ld ticks the timer counted for them",
			               static_cast< unsigned >( pauses ), static_cast< unsigned >( timed ), counted );
			print( context, line );
		}
	}

	void print_report( const stamp::report_t& report, print_fn_t print, void* context ) {
		if( !print )
			return;

		char line[ 200 ]{ };
		// "signature: valid (release build)", and so on, in lowercase.
		std::snprintf( line, sizeof( line ), "signature: %s, client binaries %08x", signature_text( report.m_signed ),
		               static_cast< unsigned >( report.m_client_crc ) );
		line[ 11 ] = lowercase( line[ 11 ] );
		print( context, line );

		if( !report.m_demo )
			print( context, "the demo's frames couldn't be read to the end" );

		print( context, report.m_problems.empty( ) ? "format: follows the Plugin Demo Data format" : "format: BROKEN" );

		for( const std::string& problem : report.m_problems )
			print_line( print, context, "problem: %s%s", problem.c_str( ), "" );

		print_libraries( report, print, context );

		for( const stamp::record_t& record : report.m_records ) {
			std::snprintf( line, sizeof( line ), "record at tick %d: %u libraries", static_cast< int >( record.m_tick ),
			               static_cast< unsigned >( record.m_entries.size( ) ) );
			print( context, line );
		}

		for( const stamp::entry_t& entry : report.m_entries )
			print_entry( entry, print, context );

		for( const std::string& flag : stamp::input_flags( report ) )
			print_line( print, context, "flag: %s%s", flag.c_str( ), "" );

		print_pauses( report, print, context );

		for( const stamp::plugin_message_t& message : report.m_plugin_data ) {
			std::snprintf( line, sizeof( line ), "tick %d: %s data, format %u, %u bytes",
			               static_cast< int >( message.m_tick ), message.m_name.c_str( ),
			               static_cast< unsigned >( message.m_version ),
			               static_cast< unsigned >( message.m_data.size( ) ) );
			print( context, line );
		}
	}

	// ---- StampReader --------------------------------------------------------------

	StampReader::~StampReader( ) {
		if( m_thread.joinable( ) ) {
			{
				const std::lock_guard lock{ m_mutex };
				m_stop = true;
			}
			m_wake.notify_all( );
			m_thread.join( );
		}
	}

	void StampReader::request( const std::string& path ) {
		{
			const std::lock_guard lock{ m_mutex };
			m_path  = path;
			m_fresh = false;
			++m_requested;
			if( path.empty( ) )
				m_done = m_requested;
		}

		if( !path.empty( ) && !m_thread.joinable( ) )
			m_thread = std::thread( [ this ] { worker( ); } );

		m_wake.notify_one( );
	}

	bool StampReader::poll( stamp_summary_t& summary ) {
		const std::lock_guard lock{ m_mutex };

		if( !m_fresh )
			return false;

		summary = m_result;
		m_fresh = false;

		return true;
	}

	void StampReader::worker( ) {
		std::unique_lock lock{ m_mutex };

		while( true ) {
			m_wake.wait( lock, [ this ] { return m_stop || m_done != m_requested; } );

			if( m_stop )
				return;

			const std::string   path    = m_path;
			const std::uint64_t request = m_requested;

			lock.unlock( );

			stamp::report_t report;
			stamp::read_file( path, report );

			stamp_summary_t summary{ };
			summarize( report, summary, default_interval_per_tick );
			lock.lock( );

			// a newer request takes its place.
			m_done = request;

			if( request == m_requested ) {
				m_result = summary;
				m_fresh  = true;
			}
		}
	}
}
