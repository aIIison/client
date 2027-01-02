#include "demo_folder.h"

#include "clock.h"
#include "demos.h"
#include "files.h"
#include "folders.h"
#include "text.h"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <map>
#include <set>
#include <thread>
#include <utility>

// moves recordings into the demos folder, and keeps each file and what the index says of it together.
namespace p2sr::demos {
	namespace {
		namespace fs = std::filesystem;

		// how often a finished run's files are tried, and how long after each other: half a second in all, as an
		// antivirus may hold a new file for a moment.
		constexpr int                       move_attempts{ 10 };
		constexpr std::chrono::milliseconds move_pause{ 50 };

		std::string error_text( const std::error_code& error ) {
			return "(error " + std::to_string( error.value( ) ) + ")";
		}

		bool there( const std::string& path ) {
			std::error_code error;
			return fs::exists( fs::u8path( path ), error );
		}

		// false when the file is still there.
		bool remove_file( const fs::path& path ) {
			std::error_code error;
			fs::remove( path, error );

			return !error;
		}

		// whatever a file says, nothing outside the demos folder is ever named by it.
		bool inside( const fs::path& name ) {
			return !name.has_root_path( ) && std::find( name.begin( ), name.end( ), ".." ) == name.end( );
		}

		// -- a recording's note --

		// beside a recording that didn't move at once: the name it is meant to get, for the next start. an empty one says
		// that it is filed already and only has to go.
		constexpr const char* note_ending{ ".name" };

		// a copy until it is whole.
		constexpr const char* copy_ending{ ".part" };

		// a recording to its place, the folder made first. false when it is still where it was, with its note.
		bool move_recording( const std::string& source, const std::string& target, const std::string& file ) {
			const fs::path from = fs::u8path( source );
			const fs::path to   = fs::u8path( target );
			const fs::path note = fs::u8path( source + note_ending );

			std::error_code error;
			fs::create_directories( to.parent_path( ), error );
			fs::rename( from, to, error );

			if( !error ) {
				remove_file( note );
				return true;
			}

			// a program has it open: a copy does as well. it only gets the name once it is whole.
			write_file( note.u8string( ), file );
			const fs::path copy = fs::u8path( source + copy_ending );
			fs::copy_file( from, copy, fs::copy_options::overwrite_existing, error );

			if( !error )
				fs::rename( copy, to, error );

			if( error ) {
				remove_file( copy );
				return false;
			}

			// an original that can't go yet goes at the next start.
			if( remove_file( from ) )
				remove_file( note );
			else
				write_file( note.u8string( ), "" );

			return true;
		}
	}

	// -- deleting --

	namespace {
		// deletes a demo's file, as the index names it. false when it is still there.
		bool remove_demo( const std::string& folder, const std::string& file ) {
			const fs::path name = fs::u8path( file );

			if( !inside( name ) )
				return false;

			const fs::path path = fs::u8path( folder ) / name;

			if( !remove_file( path ) )
				return false;

			// a run's folder goes with its last demo; one that still holds a file of the player's stays.
			if( name.has_parent_path( ) )
				remove_file( path.parent_path( ) );

			return true;
		}
	}

	std::vector< std::string > remove_demos( const std::string& folder, const std::vector< std::string >& files ) {
		std::vector< std::string > gone;

		for( const std::string& file : files ) {
			if( remove_demo( folder, file ) )
				gone.push_back( file );
		}

		return gone;
	}

	void DemoFolder::remove( const std::vector< std::string >& files ) {
		const std::vector< std::string > gone = remove_demos( m_folder, files );

		const std::lock_guard lock{ m_mutex };
		m_changes.m_gone.insert( m_changes.m_gone.end( ), gone.begin( ), gone.end( ) );
		m_changed = true;
	}

	void DemoFolder::discard( const std::string& recording ) {
		if( remove_file( fs::u8path( recording ) ) )
			remove_file( fs::u8path( recording + note_ending ) );
	}

	// -- starting --

	bool DemoFolder::open( const std::string& folder, print_fn_t print ) {
		m_folder = folder;
		m_print  = print;
		m_left.clear( );
		m_waiting.clear( );

		// the names first: nothing goes from a folder while it is listed.
		std::vector< std::string > others;
		std::error_code            error;
		fs::directory_iterator     entry{ fs::u8path( path( recording_folder ) ), error }, last;

		for( ; !error && entry != last; entry.increment( error ) ) {
			const std::string name = path_text( entry->path( ).filename( ) );

			// only our own.
			if( !entry->is_regular_file( error ) || !starts_with( name, recording_prefix ) )
				continue;

			if( ends_with( name, ".dem" ) )
				m_left.push_back( path( recording_folder ) + "/" + name );
			else
				others.push_back( path( recording_folder ) + "/" + name );
		}

		// half a copy, or a note whose recording is gone.
		for( const std::string& file : others ) {
			const bool note = ends_with( file, note_ending );

			if( ends_with( file, copy_ending ) || ( note && !there( file.substr( 0, file.rfind( '.' ) ) ) ) )
				remove_file( fs::u8path( file ) );
		}

		return !m_left.empty( );
	}

	// -- a recording --

	// the name, or the first one with a number that no other demo has: "_2" sorts behind the name without one.
	std::string DemoFolder::free_name( const std::string& file ) const {
		const std::string stem = file.substr( 0, file.size( ) - 4 );
		std::string       name = file;

		for( int number = 2; there( path( name ) ); ++number )
			name = stem + "_" + std::to_string( number ) + ".dem";

		return name;
	}

	bool DemoFolder::file_recording( const std::string& source, demo_t& demo, owner_t owner ) {
		// a run's folder is its own, but an earlier game's demo may meet one there.
		const std::string file = owner == owner_t::run ? demo.m_file : free_name( demo.m_file );

		if( !move_recording( source, path( file ), demo.m_file ) )
			return false;

		copy_text( demo.m_file, file );

		// an earlier game's note doesn't say the map, its header does.
		sdk::demoheader_t header{ };

		if( owner == owner_t::last_game && read_header( path( file ), header ) )
			copy_text( demo.m_map, header.mapname );

		add_row( demo, owner );

		return true;
	}

	void DemoFolder::add_row( const demo_t& demo, owner_t owner ) {
		if( owner == owner_t::run ) {
			// one that waited goes back between the others: they are in play order.
			const auto place = std::upper_bound(
			    m_run.begin( ), m_run.end( ), demo,
			    []( const demo_t& left, const demo_t& right ) { return left.m_recorded_at < right.m_recorded_at; } );
			m_run.insert( place, demo );
			return;
		}

		const std::lock_guard lock{ m_mutex };
		( owner == owner_t::index ? m_changes.m_filed : m_changes.m_found ).push_back( demo );
		m_changed = true;
	}

	void DemoFolder::keep_waiting( const std::string& source, const demo_t& demo, owner_t owner ) {
		const bool here = there( source );

		if( m_print ) {
			const std::string state = here ? " couldn't be saved yet; until then it is " : " can't be saved: there is no ";
			const std::string line  = "[p2sr] demos: " + std::string( demo.m_file ) + state + source;
			m_print( nullptr, line.c_str( ) );
		}

		// one that something else deleted leaves only its note.
		if( !here ) {
			discard( source );
			return;
		}

		m_waiting.push_back( { source, demo, owner } );

		const std::lock_guard lock{ m_mutex };
		m_changes.m_stuck = true;
		m_changed         = true;
	}

	void DemoFolder::file_waiting( ) {
		for( waiting_t& waiting : std::exchange( m_waiting, { } ) ) {
			const bool filed = file_recording( waiting.m_source, waiting.m_demo, waiting.m_owner );

			if( !filed && there( waiting.m_source ) )
				m_waiting.push_back( waiting );
		}
	}

	void DemoFolder::file_attempt( const std::string& source, demo_t demo, std::uint32_t attempt ) {
		file_waiting( );

		const bool filed = file_recording( source, demo, owner_t::index );
		if( !filed )
			keep_waiting( source, demo, owner_t::index );

		// what came of it.
		const std::lock_guard lock{ m_mutex };
		m_changes.m_attempts.push_back( { attempt, filed ? demo.m_file : "" } );
		m_changed = true;
	}

	// -- a run --

	// does an earlier run have the folder, whatever its time says?
	bool DemoFolder::run_folder_taken( const std::string& folder ) const {
		const std::string run    = attempt_of( ( folder + "/" ).c_str( ) );
		const std::string parent = folder_of( folder );

		std::error_code        error;
		fs::directory_iterator entry{ fs::u8path( path( parent ) ), error }, last;

		for( ; !error && entry != last; entry.increment( error ) ) {
			const std::string other = parent + "/" + path_text( entry->path( ).filename( ) ) + "/";

			if( attempt_of( other.c_str( ) ) == run )
				return true;
		}

		return false;
	}

	std::string DemoFolder::free_run_folder( const std::string& folder ) const {
		std::string name = folder;

		for( int number = 2; run_folder_taken( name ); ++number )
			name = folder + "_" + std::to_string( number );

		return name;
	}

	void DemoFolder::file_run_demo( const std::string& source, demo_t demo ) {
		file_waiting( );

		if( m_run_folder.empty( ) )
			m_run_folder = free_run_folder( folder_of( demo.m_file ) );

		const std::string file = m_run_folder + "/" + base_name( demo.m_file );

		copy_text( demo.m_file, file );

		if( !file_recording( source, demo, owner_t::run ) )
			keep_waiting( source, demo, owner_t::run );
	}

	std::error_code DemoFolder::move_demo( demo_t& demo, const std::string& folder ) const {
		const std::string file = folder + "/" + base_name( demo.m_file );

		if( file == demo.m_file )
			return { };

		if( there( path( file ) ) )
			return std::make_error_code( std::errc::file_exists );

		const fs::path  from       = fs::u8path( path( demo.m_file ) );
		const fs::path  to         = fs::u8path( path( file ) );
		const fs::path  new_folder = fs::u8path( path( folder ) );
		std::error_code error;
		fs::create_directories( new_folder, error );
		fs::rename( from, to, error );

		if( error )
			return error;

		// the folder it left goes with its last file.
		const std::string left = folder_of( demo.m_file );
		remove_file( fs::u8path( path( left ) ) );
		copy_text( demo.m_file, file );

		return error;
	}

	// each file for itself: one that another program has open doesn't keep the others. the last error, or none when all
	// of them are there.
	std::error_code DemoFolder::move_run( std::vector< demo_t >& run, const std::string& folder ) const {
		std::error_code failed;

		for( demo_t& demo : run ) {
			if( const std::error_code error = move_demo( demo, folder ) )
				failed = error;
		}

		return failed;
	}

	void DemoFolder::end_run( std::int32_t ticks, bool pb, float interval_per_tick ) {
		file_waiting( );

		std::vector< demo_t > run    = std::exchange( m_run, { } );
		const std::string     folder = std::exchange( m_run_folder, { } );

		for( demo_t& demo : run ) {
			demo.m_ticks = std::max( ticks, 0 );
			demo.m_pb    = pb;
		}

		// a finished run's folder gets its time.
		std::error_code error;

		if( ticks >= 0 ) {
			const std::string timed = timed_folder( folder, ticks, interval_per_tick );
			error                   = move_run( run, timed );

			for( int attempt = 1; error && attempt < move_attempts; ++attempt ) {
				std::this_thread::sleep_for( move_pause );
				error = move_run( run, timed );
			}
		}

		if( error && m_print ) {
			const std::string line = "[p2sr] demos: not all of a run's demos got into the folder with its time " +
			                         error_text( error ) + "; until the next start the others are in " + path( folder );
			m_print( nullptr, line.c_str( ) );
		}

		// one that still waits follows them on its own, and its note says so.
		for( waiting_t& waiting : m_waiting ) {
			if( waiting.m_owner != owner_t::run )
				continue;

			const std::string own = ticks < 0 ? folder : timed_folder( folder, ticks, interval_per_tick );
			copy_text( waiting.m_demo.m_file, own + "/" + base_name( waiting.m_demo.m_file ) );
			waiting.m_demo.m_ticks = std::max( ticks, 0 );
			waiting.m_demo.m_pb    = pb;
			waiting.m_owner        = owner_t::index;
			write_file( waiting.m_source + note_ending, waiting.m_demo.m_file );
		}

		m_last_run        = run;
		m_last_run_folder = folder;

		// wherever they are now, there they are in the index.
		const std::lock_guard lock{ m_mutex };
		m_changes.m_filed.insert( m_changes.m_filed.end( ), run.begin( ), run.end( ) );
		m_changed = true;
	}

	void DemoFolder::go_on( ) {
		m_run        = std::exchange( m_last_run, { } );
		m_run_folder = std::exchange( m_last_run_folder, { } );

		// the player may have deleted them in between.
		const auto gone = [ this ]( const demo_t& demo ) { return !there( path( demo.m_file ) ); };
		m_run.erase( std::remove_if( m_run.begin( ), m_run.end( ), gone ), m_run.end( ) );

		// their rows wait for the run's end again.
		const std::lock_guard lock{ m_mutex };

		for( const demo_t& demo : m_run )
			m_changes.m_gone.emplace_back( demo.m_file );

		m_changed = true;
	}

	// -- what an earlier start left --

	namespace {
		// what a file's name says of it. false for one whose name isn't the client's.
		bool read_name( const std::string& file, demo_t& demo ) {
			const bool        in_run = run_demo( file.c_str( ) );
			const std::string name   = base_name( file );

			// a run's demo has its number, and its folder the time.
			const std::string stamped = in_run ? folder_of( file ) : name.substr( 0, name.size( ) - 4 );
			const int         number  = in_run ? std::atoi( name.c_str( ) ) : 0;
			name_stamp_t      stamp{ };

			if( !read_stamp( stamped, stamp ) || ( in_run && number <= 0 ) || file.size( ) >= sizeof( demo.m_file ) )
				return false;

			// a run's demos keep their order.
			copy_text( demo.m_file, file );
			demo.m_ticks       = std::max( stamp.m_ticks, 0 );
			demo.m_recorded_at = stamp.m_started_at + number;

			return true;
		}

		// every demo's name in the folder: an attempt's is right in it, a run's in the run's own.
		std::vector< std::string > demo_files( const std::string& folder ) {
			const fs::path             root = fs::u8path( folder );
			std::vector< std::string > files;

			std::error_code                  error;
			fs::recursive_directory_iterator entry{ root, error }, last;

			for( ; !error && entry != last; entry.increment( error ) ) {
				const std::string name = path_text( entry->path( ).lexically_relative( root ) );

				// other folders have none, and one that can't be listed would end the walk.
				if( entry->is_directory( error ) ) {
					if( !run_demo( ( name + "/" ).c_str( ) ) || listing_error( entry->path( ) ) )
						entry.disable_recursion_pending( );
				}
				else if( ends_with( name, ".dem" ) )
					files.push_back( name );
			}

			return files;
		}

		// the demos the index doesn't have. a run's count wherever they are. an attempt's only when nothing in
		// the index is newer: that is what a crash leaves, and an older one may be a copy the player put there.
		std::vector< demo_t > demos_without_rows( const std::string& folder, const std::vector< demo_t >& index ) {
			std::set< std::string > known;
			std::int64_t            newest = 0;

			for( const demo_t& demo : index ) {
				known.insert( demo.m_file );
				newest = std::max( newest, demo.m_recorded_at );
			}

			std::vector< demo_t > found;

			for( const std::string& file : demo_files( folder ) ) {
				demo_t demo{ };

				if( known.count( file ) != 0 || !read_name( file, demo ) )
					continue;

				const bool after_all = !index.empty( ) && demo.m_recorded_at >= newest;

				if( !run_demo( demo.m_file ) && !after_all )
					continue;

				// only now is the file opened: a folder may hold thousands without a row, at every start.
				sdk::demoheader_t header{ };

				if( !read_header( folder + "/" + file, header ) )
					continue;

				copy_text( demo.m_map, header.mapname );
				found.push_back( demo );
			}

			// in the order they were recorded, as they would have come into the index.
			std::sort( found.begin( ), found.end( ),
			           []( const demo_t& left, const demo_t& right ) { return left.m_recorded_at < right.m_recorded_at; } );

			return found;
		}

		// the times of the finished runs among the demos.
		using run_times_t = std::map< std::string, std::int32_t >;

		void add_run_times( const std::vector< demo_t >& demos, run_times_t& times ) {
			for( const demo_t& demo : demos ) {
				if( run_demo( demo.m_file ) && !reset_demo( demo ) )
					times[ attempt_of( demo.m_file ) ] = demo.m_ticks;
			}
		}
	}

	// a finished run's demo that is still in the folder of a reset one goes to the others. false when it doesn't move.
	bool DemoFolder::follow_run( demo_t& demo ) const {
		const std::string folder = folder_of( demo.m_file );
		name_stamp_t      stamp{ };

		if( reset_demo( demo ) || !read_stamp( folder, stamp ) || stamp.m_ticks >= 0 )
			return false;

		const std::string timed = timed_folder( folder, demo.m_ticks, default_interval_per_tick );

		return !move_demo( demo, timed );
	}

	void DemoFolder::catch_up( const std::vector< demo_t >& index ) {
		changes_t             changes;
		std::vector< demo_t > found = demos_without_rows( m_folder, index );

		// a crash while a run's files moved leaves some in each folder: the time holds for all of them.
		run_times_t times;
		add_run_times( index, times );
		add_run_times( found, times );

		for( demo_t& demo : found ) {
			const auto time = times.find( attempt_of( demo.m_file ) );

			if( time != times.end( ) ) {
				demo.m_ticks = time->second;
				follow_run( demo );
			}

			// earlier versions wrote the row for the folder with the time, also when the files couldn't get there. it stays.
			if( !holds( index, demo.m_file ) )
				changes.m_found.push_back( demo );
		}

		// the ones with a row that couldn't follow their run.
		for( demo_t demo : index ) {
			const std::string before = demo.m_file;

			if( !run_demo( demo.m_file ) || !follow_run( demo ) )
				continue;

			changes.m_gone.push_back( before );
			changes.m_filed.push_back( demo );
		}

		const std::lock_guard lock{ m_mutex };
		m_changes = std::move( changes );
		m_changed = true;
	}

	// -- a recording an earlier game left --

	namespace {
		// when a recording without a note began, as far as its file tells.
		std::int64_t began_at( const std::string& source, const sdk::demoheader_t& header ) {
			std::error_code          error;
			const fs::file_time_type written = fs::last_write_time( fs::u8path( source ), error );
			const auto               age     = error ? fs::file_time_type::duration{ } : fs::file_time_type::clock::now( ) - written;

			return unix_time( ) - std::chrono::duration_cast< std::chrono::seconds >( age ).count( ) -
			       static_cast< std::int64_t >( header.playback_time );
		}
	}

	bool DemoFolder::read_left( const std::string& source, demo_t& demo ) const {
		// it couldn't be moved, and its note has its name. an empty one: it was filed as a copy.
		std::string name;

		if( read_own_file( source + note_ending, name ) == own_file_t::read )
			return inside( fs::u8path( name ) ) && ends_with( name, ".dem" ) && read_name( name, demo );

		// the game ended before the worker got to it. the engine writes the length when a recording ends: one without was
		// cut off in the middle of an attempt, or a savestate went back to before it.
		sdk::demoheader_t header{ };

		if( !read_header( source, header ) || header.playback_ticks <= 0 )
			return false;

		// its time is lost, so it is kept as a reset attempt.
		const std::int64_t began = began_at( source, header );

		return read_name( file_name( header.mapname, began, -1 ), demo );
	}

	void DemoFolder::file_left( ) {
		for( const std::string& source : std::exchange( m_left, { } ) ) {
			demo_t demo{ };

			if( !read_left( source, demo ) ) {
				discard( source );
				continue;
			}

			if( !file_recording( source, demo, owner_t::last_game ) )
				keep_waiting( source, demo, owner_t::last_game );
		}
	}

	// -- what the index has to know --

	bool DemoFolder::take( changes_t& changes ) {
		if( !m_changed )
			return false;

		const std::lock_guard lock{ m_mutex };
		changes   = std::exchange( m_changes, { } );
		m_changed = false;

		return true;
	}
}
