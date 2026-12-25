#pragma once

#include <sqlite3.h>

#include <cstdint>
#include <cstring>
#include <string>

// the SQLite layer under the store (store.cpp): a statement that finalizes
// itself, opening a database in WAL mode, migrating it forward and moving a
// corrupt one aside. nothing here knows what the store keeps.
namespace p2sr::store_database {
	// another process holding the database (a second game instance) is
	// waited for, on the worker, this long before a write gives up.
	inline constexpr int busy_timeout_ms{ 5000 };

	inline bool corrupt_code( int result ) noexcept {
		const int primary = result & 0xFF;
		return primary == SQLITE_CORRUPT || primary == SQLITE_NOTADB;
	}

	inline int exec( sqlite3* database, const char* sql ) noexcept {
		return sqlite3_exec( database, sql, nullptr, nullptr, nullptr );
	}

	// a fixed record field as a string; the field may fill its buffer without a terminator.
	template < std::size_t size >
	std::string field( const char ( &text )[ size ] ) {
		const void* end = std::memchr( text, '\0', size );
		return { text, end ? static_cast< const char* >( end ) : text + size };
	}

	// a prepared statement that finalizes itself.
	class Statement {
	public:
		~Statement( ) {
			sqlite3_finalize( m_statement );
		}

		Statement( sqlite3* database, const char* sql ) {
			m_error = database ? sqlite3_prepare_v2( database, sql, -1, &m_statement, nullptr ) : SQLITE_MISUSE;
		}

		Statement( const Statement& )            = delete;
		Statement& operator=( const Statement& ) = delete;

		// what went wrong while preparing it or reading its rows; SQLITE_OK when nothing did.
		int error( ) const noexcept {
			return m_error;
		}

		void bind( int index, std::int64_t value ) noexcept {
			sqlite3_bind_int64( m_statement, index, value );
		}

		void bind( int index, const std::string& text ) noexcept {
			sqlite3_bind_text( m_statement, index, text.data( ), static_cast< int >( text.size( ) ), SQLITE_TRANSIENT );
		}

		void bind_blob( int index, const std::string& data ) noexcept {
			sqlite3_bind_blob( m_statement, index, data.data( ), static_cast< int >( data.size( ) ), SQLITE_TRANSIENT );
		}

		void bind_null( int index ) noexcept {
			sqlite3_bind_null( m_statement, index );
		}

		// move to the next result, for a while loop. false after the last one, or when something went
		// wrong: error( ) tells which.
		bool next( ) noexcept {
			if( m_error != SQLITE_OK )
				return false;

			const int result = step( );
			if( result == SQLITE_ROW )
				return true;

			m_error = result == SQLITE_DONE ? SQLITE_OK : result;
			return false;
		}

		// SQLITE_ROW, SQLITE_DONE or an error.
		int step( ) noexcept {
			return m_statement ? sqlite3_step( m_statement ) : m_error;
		}

		// run a statement without results and make it ready to bind again.
		int run( ) noexcept {
			const int result = step( );

			if( m_statement ) {
				sqlite3_reset( m_statement );
				sqlite3_clear_bindings( m_statement );
			}

			return result == SQLITE_DONE ? SQLITE_OK : result;
		}

		std::int64_t integer( int column ) const noexcept {
			return sqlite3_column_int64( m_statement, column );
		}

		bool null( int column ) const noexcept {
			return sqlite3_column_type( m_statement, column ) == SQLITE_NULL;
		}

		std::string text( int column ) const {
			const auto* text = reinterpret_cast< const char* >( sqlite3_column_text( m_statement, column ) );
			return text ? std::string{ text, static_cast< std::size_t >( sqlite3_column_bytes( m_statement, column ) ) }
			            : std::string{ };
		}

		std::string blob( int column ) const {
			const auto* data = static_cast< const char* >( sqlite3_column_blob( m_statement, column ) );
			return data ? std::string{ data, static_cast< std::size_t >( sqlite3_column_bytes( m_statement, column ) ) }
			            : std::string{ };
		}

	private:
		sqlite3_stmt* m_statement{ };
		int           m_error{ };
	};

	enum class open_result_t : std::uint8_t {
		opened,
		corrupt,  // not a database, or damaged: moved aside and started fresh
		newer,    // written by a newer client: left alone, the store stays closed
		failed,   // anything else (no access, disk full): left alone
	};

	// open the database at path in WAL mode and migrate it to version.
	open_result_t open_database( const std::string& path, std::uint32_t version, sqlite3*& database );

	// move a corrupt database and its WAL aside, so the old history stays on disk for recovery while a fresh
	// store starts. the moved path, or empty when it couldn't be moved.
	std::string move_database_aside( const std::string& path );

	// remember where the last corrupt database went (last_store_recovery).
	void record_recovery( const std::string& moved_to );
}
