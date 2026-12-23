#pragma once

#include <cstdint>
#include <string>

// the store's file, its schema version and the ages of what it caches; for the store, tests and tools.
namespace p2sr {

	// the store's database file, inside the user data folder.
	inline constexpr const char* store_file_name{ "history.db" };

	// the schema version a store is migrated to when it opens. every version
	// has one forward migration in store_database.cpp; a file from a newer client is
	// never touched.
	inline constexpr std::uint32_t store_schema_version{ 5 };

	// Portal 2 simulates 60 ticks per second; play time is counted in ticks.
	inline constexpr std::int64_t store_ticks_per_second{ 60 };

	// the leaderboard client treats a cached response younger than this as
	// fresh and refetches older ones when it is online.
	inline constexpr std::int64_t board_cache_ttl{ 5 * 60 };

	// responses older than this are dropped when the store opens, so the
	// offline cache doesn't grow forever.
	inline constexpr std::int64_t board_cache_max_age{ 30 * 24 * 60 * 60 };

	// whether a response fetched at fetched_at is still fresh at now; a
	// timestamp from the future (clock change) is never fresh.
	inline bool board_cache_fresh( std::int64_t fetched_at, std::int64_t now, std::int64_t ttl ) noexcept {
		return fetched_at > 0 && fetched_at <= now && now - fetched_at < ttl;
	}

	// create or migrate the database at path (UTF-8) to version, at most
	// store_schema_version. Store::open does this itself; tests and tools
	// use it to build a store at an older version.
	bool migrate_store_database( const char* path, std::uint32_t version );

	// the schema version of the database at path; 0 for a missing, empty or
	// unreadable file.
	std::uint32_t store_database_version( const char* path );

	// where the last Store::open in this process moved a corrupt database
	// before starting a fresh one; false when no open had to. it is for
	// p2sr_status, so the user learns their old history was kept aside.
	bool last_store_recovery( std::string& moved_to );

}
