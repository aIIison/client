#include "stamp_summary.h"

#include "display_format.h"
#include "game_stamps.h"
#include "gameplay_messages.h"
#include "input_messages.h"
#include "run_messages.h"
#include "ticks.h"
#include "text.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string_view>

// says what a demo's verification data means: as the card's summary, and as the lines of p2sr_demo_verify.
namespace p2sr::demos {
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

	const char* history_text( const stamp::report_t& report ) noexcept {
		switch( stamp::history( report ) ) {
		case stamp::history_t::complete:
			break;

		case stamp::history_t::incomplete:
			return "INCOMPLETE, the dropped and history messages say what is missing";

		case stamp::history_t::unknown:
			return "NOT CONFIRMED, no end message: an older client's demo, or its last messages are missing";
		}

		return report.m_entries.back( ).m_value == "stopped" ? "complete until the recording stopped"
		                                                     : "complete until the level was over";
	}

	// -- what the client's messages add up to --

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

		struct entry_counts_t {
			bool m_practice{ };
			int  m_status{ };  // status_rank

			std::size_t m_snapshot{ };  // the console variables at the start
			std::size_t m_changes{ };   // every change of them and of the client's state after it
			std::size_t m_files{ };
			std::size_t m_splits{ };
			std::size_t m_pauses{ };

			const stamp::entry_t* m_end{ };  // the timer's finish or reset

			void add( const stamp::entry_t& entry ) {
				switch( entry.m_type ) {
				// something else is mounted: every file is listed again.
				case stamp::message_mounts:
					m_files = 0;
					break;

				case stamp::message_file:
					++m_files;
					break;

				case stamp::message_pause:
					++m_pauses;
					break;

				case stamp::message_timer:
					if( starts_with( entry.m_value, "split " ) )
						++m_splits;
					else if( starts_with( entry.m_value, "finish " ) || starts_with( entry.m_value, "reset " ) )
						m_end = &entry;

					break;

				case stamp::message_variable:
					if( entry.m_change )
						++m_changes;
					else
						++m_snapshot;

					break;

				// the client's own settings are all written at the start: only their changes count.
				case stamp::message_setting:
				case stamp::message_picture:
				case stamp::message_modpacks:
				case stamp::message_content_mods:
				case stamp::message_content_hud:
				case stamp::message_feature:
				case stamp::message_state:
					m_changes += entry.m_change ? 1 : 0;
					break;

				case stamp::message_mode:
					m_practice = m_practice || entry.m_value == "practice";
					m_changes += entry.m_change ? 1 : 0;
					break;

				case stamp::message_run_status:
					m_status = std::max( m_status, status_rank( entry.m_value ) );
					m_changes += entry.m_change ? 1 : 0;
					break;

				default:
					break;
				}
			}
		};
	}

	// -- the card's lines --

	namespace {
		std::int32_t verdict( stamp_verdict_t which ) noexcept {
			return static_cast< std::int32_t >( which );
		}

		// the loaded-plugin record: how many libraries the signature covers, or why the demo doesn't pass.
		void summarize_plugins( const stamp::report_t& report, stamp_summary_t& summary ) {
			const bool unsigned_demo = report.m_signed == stamp::signed_t::missing;

			// recorded without the client.
			if( report.m_records.empty( ) && unsigned_demo ) {
				summary.m_verdict = verdict( stamp_verdict_t::none );
				copy_text( summary.m_plugins,
				           report.m_legacy > 0 ? "SourceAutoRecord's older data" : "No plugin data" );
				return;
			}

			if( !stamp::valid( report ) ) {
				summary.m_verdict = verdict( stamp_verdict_t::modified );
				copy_text( summary.m_plugins, unsigned_demo ? "Not signed" : "Breaks the demo data format" );
				return;
			}

			summary.m_verdict = verdict( stamp_verdict_t::valid );

			// a library without its hash leaves the check to the verifier.
			const auto recorded = static_cast< unsigned >( report.m_summary.size( ) );
			const auto missing  = static_cast< unsigned >( stamp::missing_hashes( report ).size( ) );

			if( missing > 0 )
				std::snprintf( summary.m_plugins, sizeof( summary.m_plugins ), "%u recorded \xC2\xB7 %u without a hash",
				               recorded, missing );
			else
				std::snprintf( summary.m_plugins, sizeof( summary.m_plugins ), "%u recorded", recorded );
		}

		// its version, the mode and the worst run status.
		void summarize_client( const stamp::report_t& report, const entry_counts_t& counts, stamp_summary_t& summary ) {
			const stamp::entry_t* client = stamp::find( report, stamp::message_client );

			if( !client ) {
				copy_text( summary.m_client, display::missing_text );
				return;
			}

			// "<version> (<build> build), ..."
			const std::string version = client->m_value.substr( 0, client->m_value.find( " (" ) );

			std::snprintf( summary.m_client, sizeof( summary.m_client ), "%s \xC2\xB7 %s \xC2\xB7 %s", version.c_str( ),
			               counts.m_practice ? "Practice mode" : "Run mode", status_label( counts.m_status ) );
		}

		const char* history_label( stamp::history_t history ) noexcept {
			static constexpr const char* labels[]{ "Complete", "Incomplete", "Not confirmed" };

			return labels[ static_cast< std::size_t >( history ) ];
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

		// how the run ended, its time, and its splits and pauses.
		void summarize_timer( const entry_counts_t& counts, stamp_summary_t& summary, float interval_per_tick ) {
			if( !counts.m_end ) {
				copy_text( summary.m_timer, display::missing_text );
				return;
			}

			// "<event> <date> <time> UTC <timer> <ticks>"
			const std::string& end    = counts.m_end->m_value;
			const std::string  field  = timer_field( end, 5 );
			const auto         ticks  = static_cast< std::int32_t >( std::strtol( field.c_str( ), nullptr, 10 ) );
			const char*        event  = starts_with( end, "finish " ) ? "Finished" : "Reset";
			const std::string  splits = display::count_text( counts.m_splits, "split", "splits" );
			const std::string  pauses = display::count_text( counts.m_pauses, "pause", "pauses" );

			char time[ 24 ]{ };
			display::format_time( ticks, time, sizeof( time ), interval_per_tick );
			std::snprintf( summary.m_timer, sizeof( summary.m_timer ), "%s %s \xC2\xB7 %s \xC2\xB7 %s", event, time,
			               splits.c_str( ), pauses.c_str( ) );
		}
	}

	void summarize( const stamp::report_t& report, stamp_summary_t& summary, float interval_per_tick ) {
		summary = { };

		if( !report.m_demo ) {
			copy_text( summary.m_plugins, "Not a demo the client can read" );
			copy_text( summary.m_signature, display::missing_text );
			return;
		}

		// the signature and the format.
		summary.m_signed = static_cast< std::int32_t >( report.m_signed ) + 1;
		copy_text( summary.m_signature, signature_text( report.m_signed ) );
		summarize_plugins( report, summary );

		// what the client wrote, and whether that is everything.
		if( stamp::find( report, stamp::message_client ) )
			copy_text( summary.m_history, history_label( stamp::history( report ) ) );

		entry_counts_t counts;

		for( const stamp::entry_t& entry : report.m_entries )
			counts.add( entry );

		summarize_client( report, counts, summary );

		std::snprintf( summary.m_settings, sizeof( summary.m_settings ), "%u at the start \xC2\xB7 %u changes",
		               static_cast< unsigned >( counts.m_snapshot ), static_cast< unsigned >( counts.m_changes ) );

		if( counts.m_files > 0 )
			std::snprintf( summary.m_files, sizeof( summary.m_files ), "%u checked",
			               static_cast< unsigned >( counts.m_files ) );
		else
			copy_text( summary.m_files, display::missing_text );

		summarize_timer( counts, summary, interval_per_tick );
	}

	// -- the lines p2sr_demo_verify prints --

	namespace {
		void print_line( print_fn_t print, void* context, const char* format, const char* first, const char* second ) {
			char line[ 1024 ]{ };
			std::snprintf( line, sizeof( line ), format, first, second );

			print( context, line );
		}

		// the name, when it has one, then the file.
		std::string library_name( const stamp::plugin_entry_t& entry ) {
			return ( entry.m_name.empty( ) ? "" : entry.m_name + " " ) + entry.m_file;
		}

		void print_libraries( const stamp::report_t& report, print_fn_t print, void* context ) {
			for( const stamp::plugin_entry_t& entry : report.m_summary ) {
				const std::string hash = stamp::hash_available( entry ) ? blake3_hex( entry.m_hash )
				                                                        : "hash unavailable";
				const std::string text = library_name( entry ) + " " + hash;

				print_line( print, context, "signed library: %s %s", stamp::kind_name( entry.m_kind ), text.c_str( ) );
			}

			// each library the client couldn't hash, and why: the signature still holds, the verifier decides.
			const std::vector< stamp::missing_hash_t > missing = stamp::missing_hashes( report );

			if( !report.m_summary.empty( ) )
				print( context,
				       missing.empty( ) ? "library verification: complete" : "library verification: INCOMPLETE" );

			for( const stamp::missing_hash_t& item : missing ) {
				const std::string text = library_name( item.m_entry ) + ": " + item.m_reason;

				print_line( print, context, "hash unavailable: %s %s", stamp::kind_name( item.m_entry.m_kind ),
				            text.c_str( ) );
			}
		}

		// a line per item of a list, "<one> <item>" ("modpack <name> <manifest BLAKE3 hash>"), or "<list> none".
		void print_list( const std::string& where, const stamp::entry_t& list, const std::string& one,
		                 std::string_view separator, print_fn_t print, void* context ) {
			const std::string& items = list.m_value;

			if( items == "none" ) {
				print_line( print, context, "%s: %s none", where.c_str( ), list.m_name.c_str( ) );
				return;
			}

			for( std::size_t start = 0; start < items.size( ); ) {
				const std::size_t end  = std::min( items.find( separator, start ), items.size( ) );
				const std::string item = one + " " + items.substr( start, end - start );

				print_line( print, context, "%s: %s", where.c_str( ), item.c_str( ) );
				start = end + separator.size( );
			}
		}

		void print_entry( const stamp::entry_t& entry, print_fn_t print, void* context ) {
			const std::string tick  = std::to_string( entry.m_tick );
			const std::string value = entry.m_name + " = " + entry.m_value;
			std::string       when  = "tick " + tick;
			std::string       where = ( entry.m_change ? "change at tick " : "start, tick " ) + tick;

			// one that waited is of an earlier moment than the demo's tick.
			if( !entry.m_held.empty( ) ) {
				when  = "held, " + entry.m_held;
				where = when;
			}

			switch( entry.m_type ) {
			case stamp::message_variable:
			case stamp::message_feature:
			case stamp::message_setting:
				print_line( print, context, "%s: %s", where.c_str( ), value.c_str( ) );
				break;

			case stamp::message_picture:
				print_line( print, context, "%s: picture %s", where.c_str( ), value.c_str( ) );
				break;

			case stamp::message_file: {
				const std::string file = entry.m_value + " " + entry.m_name;

				print_line( print, context, "%s: file %s", where.c_str( ), file.c_str( ) );
				break;
			}

			case stamp::message_input: {
				const std::string input = entry.m_name + " ran " + entry.m_value;

				print_line( print, context, "%s: %s", when.c_str( ), input.c_str( ) );
				break;
			}

			case stamp::message_command:
			case stamp::message_custom_action: {
				const std::string what = entry.m_name + " " + entry.m_value;

				print_line( print, context, "%s: %s", when.c_str( ), what.c_str( ) );
				break;
			}

			// set by the client, not the player.
			case stamp::message_place: {
				const std::string place = ( entry.m_change ? "automatic by place: " : "by place: " ) + value;

				print_line( print, context, "%s: %s", where.c_str( ), place.c_str( ) );
				break;
			}

			case stamp::message_modpacks:
				print_list( where, entry, "modpack", "; ", print, context );
				break;

			case stamp::message_content_mods:
				print_list( where, entry, "content mod", "; ", print, context );
				break;

			case stamp::message_content_hud:
				print_list( where, entry, "content HUD element", "; ", print, context );
				break;

			case stamp::message_mounts:
				print_list( where, entry, "mounted", "\n", print, context );
				break;

			case stamp::message_archive:
				print_line( print, context, "%s: VPK %s", where.c_str( ), value.c_str( ) );
				break;

			case stamp::message_archive_files:
				print_list( where, entry, "VPK entry", "\n", print, context );
				break;

			case stamp::message_unread:
				print_line( print, context, "%s: not read: %s", where.c_str( ), value.c_str( ) );
				break;

			case stamp::message_script:
				print_line( print, context, "%s: compile input %s", when.c_str( ), value.c_str( ) );
				break;

			case stamp::message_clamped_frames:
				print_list( when, entry, "clamped frame", "; ", print, context );
				break;

			case stamp::message_entity_inputs:
				print_list( when, entry, "input", "\n", print, context );
				break;

			case stamp::message_run_rules:
				print_list( when, entry, "run rule", "; ", print, context );
				break;

			case stamp::message_run_visits:
				print_list( when, entry, "run visit", "; ", print, context );
				break;

			case stamp::message_state:
				print_line( print, context, "%s: state %s = %s", where.c_str( ), entry.m_name.c_str( ),
				            entry.m_value.c_str( ) );
				break;

			default: {
				const std::string text = entry.m_name + ( entry.m_value.empty( ) ? "" : " " + entry.m_value );

				print_line( print, context, "%s: %s", where.c_str( ), text.c_str( ) );
				break;
			}
			}
		}

		// a client from before the content mods were recorded says nothing of them, which isn't "none".
		void print_missing_content( const stamp::report_t& report, print_fn_t print, void* context ) {
			const bool ours = stamp::find( report, stamp::message_client ) != nullptr;

			if( ours && !stamp::find( report, stamp::message_content_mods ) )
				print( context, "content mods: not recorded" );
		}

		// the pauses the timer counted add up to what it added for them, each once.
		void print_pauses( const stamp::report_t& report, print_fn_t print, void* context ) {
			constexpr std::string_view timed_text{ "timed: " };

			std::size_t pauses{ }, timed{ };
			long        counted{ };

			for( const stamp::entry_t& entry : report.m_entries ) {
				if( entry.m_type != stamp::message_pause )
					continue;

				++pauses;

				// "<ticks> ticks paused, timed: <counted> ticks counted"
				const std::size_t at = entry.m_value.find( timed_text );

				if( at == std::string::npos )
					continue;

				++timed;
				counted += std::strtol( entry.m_value.c_str( ) + at + timed_text.size( ), nullptr, 10 );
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

		// "signature: valid (release build)", and so on, in lowercase.
		char line[ 200 ]{ };
		std::snprintf( line, sizeof( line ), "signature: %s, client binaries %08x", signature_text( report.m_signed ),
		               static_cast< unsigned >( report.m_client_crc ) );
		line[ 11 ] = lowercase( line[ 11 ] );
		print( context, line );

		if( !report.m_demo )
			print( context, "the demo's frames couldn't be read to the end" );

		// does it follow the format?
		print( context, report.m_problems.empty( ) ? "format: follows the Plugin Demo Data format" : "format: BROKEN" );

		for( const std::string& problem : report.m_problems )
			print_line( print, context, "problem: %s%s", problem.c_str( ), "" );

		print_line( print, context, "event history: %s%s", history_text( report ), "" );
		print_line( print, context, "game files: %s%s", stamp::files_text( report ).c_str( ), "" );
		print_line( print, context, "scripts: %s%s", stamp::scripts_text( report ).c_str( ), "" );
		print_line( print, context, "gameplay: %s%s", stamp::gameplay_text( report ).c_str( ), "" );
		print_line( print, context, "commands: %s%s", stamp::commands_text( report ).c_str( ), "" );

		// what was loaded.
		print_libraries( report, print, context );

		for( const stamp::record_t& record : report.m_records ) {
			std::snprintf( line, sizeof( line ), "record at tick %d: %u libraries", static_cast< int >( record.m_tick ),
			               static_cast< unsigned >( record.m_entries.size( ) ) );
			print( context, line );
		}

		// what the client wrote, and what a verifier looks at twice.
		for( const stamp::entry_t& entry : report.m_entries )
			print_entry( entry, print, context );

		print_missing_content( report, print, context );

		for( const std::string& flag : stamp::input_flags( report ) )
			print_line( print, context, "flag: %s%s", flag.c_str( ), "" );

		print_pauses( report, print, context );

		for( const std::string& run : stamp::run_lines( report ) )
			print_line( print, context, "%s%s", run.c_str( ), "" );

		// the other plugins' data.
		for( const stamp::plugin_message_t& message : report.m_plugin_data ) {
			std::snprintf( line, sizeof( line ), "tick %d: %s data, format %u, %u bytes",
			               static_cast< int >( message.m_tick ), message.m_name.c_str( ),
			               static_cast< unsigned >( message.m_version ),
			               static_cast< unsigned >( message.m_data.size( ) ) );
			print( context, line );
		}
	}

	// -- reading on a thread --

	StampReader::~StampReader( ) {
		if( !m_thread.joinable( ) )
			return;

		{
			const std::lock_guard lock{ m_mutex };
			m_stop = true;
		}

		m_wake.notify_all( );
		m_thread.join( );
	}

	void StampReader::request( const std::string& path ) {
		{
			const std::lock_guard lock{ m_mutex };
			m_path  = path;
			m_fresh = false;
			++m_requested;

			// nothing to read: it is done already.
			if( path.empty( ) )
				m_done = m_requested;
		}

		// the thread starts with the first demo.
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

			// read the demo without the lock, so the game thread never waits.
			const std::string   path    = m_path;
			const std::uint64_t request = m_requested;

			lock.unlock( );

			stamp::report_t report;
			stamp::read_file( path, report );

			stamp_summary_t summary{ };
			summarize( report, summary, default_interval_per_tick );

			lock.lock( );
			m_done = request;

			// a newer request takes its place.
			if( request == m_requested ) {
				m_result = summary;
				m_fresh  = true;
			}
		}
	}
}
