#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

// what the client's HTTP requests share: how long they wait, and collecting the answer.
namespace p2sr {
	// connecting, and the longest stall of a transfer.
	inline constexpr std::uint32_t http_timeout_ms{ 15000 };

	// collects a response body in memory, refusing anything over a limit. pass http_body_sink as
	// os::http_request_t::m_sink with the body as its context. m_too_big says that the limit stopped the transfer: the
	// response is then cancelled, though nobody cancelled it, so look at this first.
	struct http_body_t {
		explicit http_body_t( std::size_t limit ) noexcept : m_limit( limit ) {
		}

		std::string m_text;
		std::size_t m_limit;
		bool        m_too_big{ };
	};

	inline bool http_body_sink( void* context, const void* data, std::size_t size ) {
		auto* body = static_cast< http_body_t* >( context );
		if( body->m_text.size( ) + size > body->m_limit ) {
			body->m_too_big = true;
			return false;
		}

		body->m_text.append( static_cast< const char* >( data ), size );

		return true;
	}
}
