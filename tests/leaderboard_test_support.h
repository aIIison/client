#pragma once

#include "test_support.h"

#include <algorithm>
#include <cwchar>
#include <locale>
#include <string>

// what the tests of the leaderboard and of the boards share.
namespace p2sr::tests {
	// one of the boards' recorded answers.
	inline std::string fixture( const char* name ) {
		return read_text( fixture_path( ( std::string{ "fixtures/leaderboard/" } + name ).c_str( ) ) );
	}

	// when a full disk turns a file down: as soon as bytes are written, or not before it is closed.
	enum class disk_full_t {
		on_write,
		on_close,
	};

	// every file stream sends its bytes through one of these. this one finds the disk full.
	class FullDiskCodec : public std::codecvt< char, char, std::mbstate_t > {
	public:
		explicit FullDiskCodec( disk_full_t noticed ) : m_noticed{ noticed } {
		}

	protected:
		// else a stream wouldn't use it.
		bool do_always_noconv( ) const noexcept override {
			return false;
		}

		result do_out( std::mbstate_t&, const char* from, const char* from_end, const char*& from_next, char* to,
		               char*, char*& to_next ) const override {
			from_next = from;
			to_next   = to;

			// none of them fits. a stream fails to write them on Windows, and to close its file on Linux, where an error
			// would be an exception.
			if( m_noticed == disk_full_t::on_write )
				return partial;

			// the bytes as they are.
			from_next = from_end;
			to_next   = std::copy( from, from_end, to );

			return ok;
		}

		// what a stream still has to write when it is closed.
		result do_unshift( std::mbstate_t&, char* to, char*, char*& to_next ) const override {
			to_next = to;
			return error;
		}

	private:
		disk_full_t m_noticed;
	};

	// while it lives, the disk is full for every file stream that is made, on any thread.
	class FullDisk {
	public:
		~FullDisk( ) {
			std::locale::global( m_before );
		}

		// the locale deletes its codec.
		explicit FullDisk( disk_full_t noticed )
		    : m_before{ std::locale::global( { std::locale{ }, new FullDiskCodec{ noticed } } ) } {
		}

		FullDisk( const FullDisk& )            = delete;
		FullDisk& operator=( const FullDisk& ) = delete;

	private:
		std::locale m_before;
	};
}
