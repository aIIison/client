#include "store_database.h"

#include "files.h"
#include "store.h"
#include "store_schema.h"

#include <cstdio>
#include <filesystem>
#include <iterator>
#include <mutex>
#include <system_error>

// opening the store's database: its schema with every migration, and putting a corrupt file aside.

namespace p2sr {
	using store_database::corrupt_code;
	using store_database::exec;
	using store_database::open_database;
	using store_database::open_result_t;
	using store_database::Statement;

	namespace {
		// forward migrations: entry n takes a store from version n to n + 1.
		// a released migration never changes; a schema change appends one.
		constexpr const char* migrations[]{
		    // 1: the run history. attempts keep their splits; pbs points at the
		    // attempt that holds the PB splits; golds are best segments by name.
		    "create table sessions ( id integer primary key, started_at integer not null );"
		    "create table attempts ( id integer primary key, session_id integer references sessions( id ), map text "
		    "not null, category text not null,"
		    " result integer not null, ticks integer not null, started_at integer not null, coop integer not null, "
		    "practice integer not null, demo text not null );"
		    "create index attempts_by_chamber on attempts( map, category, id );"
		    "create index attempts_by_session on attempts( session_id );"
		    "create table attempt_splits ( attempt_id integer not null references attempts( id ) on delete cascade, "
		    "position integer not null,"
		    " name text not null, ticks integer not null, primary key ( attempt_id, position ) ) without rowid;"
		    "create table pbs ( map text not null, category text not null, attempt_id integer not null references "
		    "attempts( id ), ticks integer not null,"
		    " set_at integer not null, primary key ( map, category ) ) without rowid;"
		    "create table pb_history ( id integer primary key, map text not null, category text not null, ticks "
		    "integer not null,"
		    " previous_ticks integer not null, set_at integer not null, session_id integer references sessions( id ) );"
		    "create table golds ( map text not null, category text not null, name text not null, position integer not "
		    "null, ticks integer not null,"
		    " primary key ( map, category, name ) ) without rowid;",
		    // 2: the demo index, the leaderboard cache and each mod's values.
		    "create table demos ( file text primary key, map text not null, ticks integer not null, recorded_at "
		    "integer not null, pb integer not null );"
		    "create index demos_by_map on demos( map, recorded_at );"
		    "create table board_cache ( key text primary key, body blob not null, fetched_at integer not null );"
		    "create table mod_values ( mod_id text not null, key text not null, value text not null, primary key ( "
		    "mod_id, key ) ) without rowid;",
		    // 3: the player's own data imported from the boards. source says where a PB history row or a gold came
		    // from: 0 a run played here, 1 the boards. board_pbs holds the imported board PB per chamber, which has no
		    // attempt behind it.
		    "alter table pb_history add column source integer not null default 0;"
		    "alter table golds add column source integer not null default 0;"
		    "create table board_pbs ( map text not null, category text not null, ticks integer not null, set_at "
		    "integer not null,"
		    " primary key ( map, category ) ) without rowid;",
		    // 4: run histories imported from another timer, apart from the player's own rows. split_imports holds a
		    // chamber's PB and attempt counts per source; split_import_rows its PB splits (kind 0), golds (1) and PB
		    // history (2, without a name).
		    "create table split_imports ( source text not null, map text not null, category text not null, pb_ticks "
		    "integer not null,"
		    " attempts integer not null, finished integer not null, primary key ( source, map, category ) ) without "
		    "rowid;"
		    "create table split_import_rows ( source text not null, map text not null, category text not null, kind "
		    "integer not null,"
		    " position integer not null, name text not null, ticks integer not null, previous_ticks integer not null, "
		    "set_at integer not null,"
		    " primary key ( source, map, category, kind, position ) ) without rowid;",
		    // 5: attempts imported from another timer: source names the
		    // timer on an attempt and on the sessions made for its attempts;
		    // '' for the player's own.
		    "alter table attempts add column source text not null default '';"
		    "alter table sessions add column source text not null default '';"
		    "create index attempts_by_source on attempts( source, category ) where source <> '';",
		    // 6: remember a board time even while a local run beats it.
		    ( "alter table golds add column board_ticks integer;"
		      "update golds set board_ticks = ticks where source = 1;" ),
		};
		static_assert( std::size( migrations ) == store_schema_version, "one migration per schema version" );

		// where the last corrupt database went (last_store_recovery).
		std::mutex  g_recovery_mutex;
		std::string g_recovery;

		int read_version( sqlite3* database, std::uint32_t& version ) {
			version = 0;
			Statement select{ database, "pragma user_version" };

			while( select.next( ) )
				version = static_cast< std::uint32_t >( select.integer( 0 ) );

			return select.error( );
		}

		// runs the migrations between two versions. each is a transaction of its own, so a step that fails
		// leaves the version before it.
		int migrate( sqlite3* database, std::uint32_t from, std::uint32_t to ) {
			for( std::uint32_t version = from; version < to; ++version ) {
				char set_version[ 64 ]{ };
				std::snprintf( set_version, sizeof( set_version ), "pragma user_version = %u",
				               static_cast< unsigned >( version + 1 ) );

				int result = exec( database, "begin immediate" );
				if( result == SQLITE_OK )
					result = exec( database, migrations[ version ] );

				if( result == SQLITE_OK )
					result = exec( database, set_version );

				if( result == SQLITE_OK )
					result = exec( database, "commit" );

				if( result != SQLITE_OK ) {
					exec( database, "rollback" );
					return result;
				}
			}

			return SQLITE_OK;
		}

		open_result_t classify( int result ) noexcept {
			return corrupt_code( result ) ? open_result_t::corrupt : open_result_t::failed;
		}
	}

	namespace store_database {
		open_result_t open_database( const std::string& path, std::uint32_t version, sqlite3*& database ) {
			database = nullptr;
			sqlite3* handle{ };

			int result = sqlite3_open_v2( path.c_str( ), &handle, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, nullptr );
			if( result != SQLITE_OK ) {
				sqlite3_close_v2( handle );
				return classify( result );
			}

			sqlite3_busy_timeout( handle, busy_timeout_ms );

			// the version comes first: a newer client's file isn't touched, not even its journal mode.
			std::uint32_t current{ };
			result = read_version( handle, current );
			if( result == SQLITE_OK && current > version ) {
				sqlite3_close_v2( handle );
				return open_result_t::newer;
			}

			// WAL keeps every committed transaction across a crash and never blocks the reader connection;
			// normal sync is durable against the process dying, which is what a game crash is.
			if( result == SQLITE_OK )
				result = exec( handle, "pragma journal_mode = wal" );

			if( result == SQLITE_OK )
				result = exec( handle, "pragma synchronous = normal; pragma foreign_keys = on" );

			// bring an older file up to date.
			if( result == SQLITE_OK )
				result = migrate( handle, current, version );

			if( result != SQLITE_OK ) {
				sqlite3_close_v2( handle );
				return classify( result );
			}

			database = handle;
			return open_result_t::opened;
		}

		std::string move_database_aside( const std::string& path ) {
			namespace fs = std::filesystem;

			const std::string moved = move_aside( path );
			if( moved.empty( ) )
				return { };

			// the WAL may hold the newest transactions, so it goes with the file; the shared-memory index is
			// rebuilt from it.
			std::error_code error;
			const fs::path  wal = fs::u8path( path + "-wal" );
			if( fs::exists( wal, error ) )
				fs::rename( wal, fs::u8path( moved + "-wal" ), error );

			fs::remove( fs::u8path( path + "-shm" ), error );

			return moved;
		}

		void record_recovery( const std::string& moved_to ) {
			const std::lock_guard lock{ g_recovery_mutex };
			g_recovery = moved_to;
		}
	}

	bool migrate_store_database( const char* path, std::uint32_t version ) {
		if( !path || !path[ 0 ] || version > store_schema_version )
			return false;

		sqlite3*            database{ };
		const open_result_t result = open_database( path, version, database );
		sqlite3_close_v2( database );

		return result == open_result_t::opened;
	}

	std::uint32_t store_database_version( const char* path ) {
		if( !path || !path[ 0 ] )
			return 0;

		// read-write without create: a WAL database needs its index to be read, and a missing file must
		// stay missing.
		sqlite3* database{ };
		if( sqlite3_open_v2( path, &database, SQLITE_OPEN_READWRITE, nullptr ) != SQLITE_OK ) {
			sqlite3_close_v2( database );
			return 0;
		}

		std::uint32_t version{ };
		if( read_version( database, version ) != SQLITE_OK )
			version = 0;

		sqlite3_close_v2( database );
		return version;
	}

	bool last_store_recovery( std::string& moved_to ) {
		const std::lock_guard lock{ g_recovery_mutex };
		moved_to = g_recovery;

		return !moved_to.empty( );
	}
}
