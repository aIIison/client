#include "hook.h"

#include "address.h"
#include "os.h"
#include "x86.h"

#include <cstring>
#include <mutex>

// putting the client's hooks into the game's memory and taking them out again.

namespace p2sr {
	namespace {
		enum class write_result_t {
			written,
			mismatch,           // someone else changed the bytes
			protection_failed,  // the page's protection couldn't be changed
		};

		// two threads may hook the same page: one would protect it again while the other still writes.
		std::mutex g_writing;

		// writes the replacement only while the expected bytes are still there.
		write_result_t write_bytes( void* address, const void* expected, const void* replacement, size_t size,
		                            os::protection_t protection ) {
			const std::lock_guard lock{ g_writing };

			// make the page writable.
			os::protection_t old_protection{ };
			if( !os::protect( address, size, protection, &old_protection ) )
				return write_result_t::protection_failed;

			// are the bytes still the expected ones?
			write_result_t result{ write_result_t::mismatch };

			if( std::memcmp( address, expected, size ) == 0 ) {
				std::memcpy( address, replacement, size );
				os::flush_instruction_cache( address, size );
				result = write_result_t::written;
			}

			// give the page its protection back.
			os::protection_t ignored{ };
			if( os::protect( address, size, old_protection, &ignored ) )
				return result;

			// that failed: take a completed write back while the page is still writable, so it is all or nothing.
			if( result == write_result_t::written ) {
				std::memcpy( address, expected, size );
				os::flush_instruction_cache( address, size );
				os::protect( address, size, old_protection, &ignored );
			}

			return write_result_t::protection_failed;
		}

		// one entry of a virtual method table, by the same rule.
		write_result_t write_method( void** method, void* expected, void* replacement ) {
			return write_bytes( method, &expected, &replacement, sizeof( replacement ), os::protection_t::read_write );
		}
	}

	// -- a virtual method --

	VmtHook::~VmtHook( ) {
		remove( );
	}

	bool VmtHook::install( void** method, void* replacement ) {
		if( m_installed || !method || !replacement )
			return false;

		// remember what the entry points at now: it may be another hook, and ours calls on to it.
		m_method      = method;
		m_previous    = *method;
		m_owner       = ModuleWatch{ method };
		m_replacement = replacement;
		m_installed   = write_method( m_method, m_previous, m_replacement ) == write_result_t::written;

		if( !m_installed ) {
			m_method      = nullptr;
			m_previous    = nullptr;
			m_replacement = nullptr;
		}

		return m_installed;
	}

	bool VmtHook::remove( ) {
		if( !m_installed )
			return true;

		// an unloaded image has nothing to restore; a mapped one only while the entry is still ours.
		write_result_t result{ write_result_t::written };
		if( m_owner.mapped( ) )
			result = write_method( m_method, m_replacement, m_previous );

		// still in place, so still ours to remove.
		if( result == write_result_t::protection_failed )
			return false;

		m_installed   = false;
		m_method      = nullptr;
		m_replacement = nullptr;

		// a later owner of the entry still calls the replacement, which needs to know what comes next.
		if( result == write_result_t::mismatch )
			return false;

		m_previous = nullptr;
		return true;
	}

	// -- a call --

	bool CallSitePatch::install( void* address, const std::vector< std::uint8_t >& expected, void* replacement ) {
		if( installed( ) || !address || !replacement )
			return false;

		if( expected.size( ) < x86::branch_size )
			return false;

		// the call, then nops over the rest of the instructions it replaces.
		const std::vector< std::uint8_t > call = x86::relative_call( Address{ address }, Address{ replacement },
		                                                             expected.size( ) );

		return m_patch.install( address, expected, call );
	}

	// -- any bytes --

	BytePatch::~BytePatch( ) {
		remove( );
	}

	bool BytePatch::install( void* address, const std::vector< std::uint8_t >& expected,
	                         const std::vector< std::uint8_t >& replacement ) {
		if( m_installed || !address )
			return false;

		if( expected.empty( ) || expected.size( ) != replacement.size( ) )
			return false;

		// remember what to put back.
		m_address  = static_cast< std::uint8_t* >( address );
		m_owner    = ModuleWatch{ address };
		m_original = expected;
		m_patched  = replacement;

		m_installed = write_bytes( m_address, m_original.data( ), m_patched.data( ), m_patched.size( ),
		                           os::protection_t::read_write_execute ) == write_result_t::written;
		if( !m_installed )
			m_address = nullptr;

		return m_installed;
	}

	bool BytePatch::remove( ) {
		if( !m_installed )
			return true;

		// a later owner wins: never write over bytes that changed after we installed, nor into an image that's
		// unloaded.
		write_result_t result{ write_result_t::written };
		if( m_owner.mapped( ) )
			result = write_bytes( m_address, m_patched.data( ), m_original.data( ), m_original.size( ),
			                      os::protection_t::read_write_execute );

		// still in place, so still ours to remove.
		if( result == write_result_t::protection_failed )
			return false;

		m_installed = false;
		m_address   = nullptr;

		return result == write_result_t::written;
	}
}
