#include "store.h"

namespace p2sr {

	// the stub until task 1.4: no database, so the store never opens, every
	// write is dropped and every read is empty.
	struct Store::impl_t {
	};

	Store::~Store( ) = default;

	Store::Store( ) = default;

	bool Store::open( const char* ) {
		return false;
	}

	void Store::close( ) {
	}

	bool Store::opened( ) const noexcept {
		return false;
	}

	std::uint32_t Store::revision( ) const noexcept {
		return 0;
	}

	void Store::begin_session( std::int64_t ) {
	}

	void Store::record_attempt( const attempt_t&, const split_t*, std::size_t ) {
	}

	void Store::record_demo( const demo_t& ) {
	}

	void Store::forget_demo( const char* ) {
	}

	bool Store::chamber( const char*, const char*, chamber_stats_t& ) const {
		return false;
	}

	bool Store::session( session_stats_t& ) const {
		return false;
	}

	std::size_t Store::history( const char*, const char*, std::int32_t*, std::size_t ) const {
		return 0;
	}

	std::size_t Store::pb_splits( const char*, const char*, split_t*, std::size_t ) const {
		return 0;
	}

	std::size_t Store::gold_splits( const char*, const char*, split_t*, std::size_t ) const {
		return 0;
	}

	std::size_t Store::recent_pbs( pb_t*, std::size_t ) const {
		return 0;
	}

	std::size_t Store::demos( const char*, demo_t*, std::size_t ) const {
		return 0;
	}

	void Store::cache_response( const char*, const char*, std::size_t, std::int64_t ) {
	}

	bool Store::cached_response( const char*, std::string&, std::int64_t& ) const {
		return false;
	}

	void Store::mod_set( const char*, const char*, const char* ) {
	}

	bool Store::mod_get( const char*, const char*, std::string& ) const {
		return false;
	}

}
