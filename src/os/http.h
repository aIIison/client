#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <string>

namespace p2sr::os {
	// how a request ended.
	enum class http_status_t : std::uint8_t {
		ok,             // 2xx; the body was delivered to the sink
		not_modified,   // 304 after a conditional request; no body
		http_error,     // the server answered with another status code
		network_error,  // no connection, DNS, TLS or a broken transfer
		timeout,        // connecting or the transfer stalled for longer than the timeout
		cancelled,      // the cancel flag was set or a callback asked to stop
		unavailable,    // no HTTP stack on this machine (Linux without libcurl)
	};

	// receives the body in chunks as it arrives; return false to stop the
	// transfer (the request then ends as cancelled).
	using http_sink_fn_t = bool ( * )( void* context, const void* data, std::size_t size );

	// called while the body arrives. total is 0 when the server didn't say;
	// return false to cancel.
	using http_progress_fn_t = bool ( * )( void* context, std::uint64_t received, std::uint64_t total );

	// one GET request. strings are borrowed for the call.
	struct http_request_t {
		const char*             m_url;                // http:// or https://
		const char*             m_user_agent;         // sent as User-Agent
		const char*             m_if_none_match;      // an ETag from an earlier response; null for none
		const char*             m_if_modified_since;  // a Last-Modified value from an earlier response; null for none
		std::uint32_t           m_timeout_ms;         // connecting, and the longest stall while receiving
		http_sink_fn_t          m_sink;               // required
		void*                   m_sink_context;
		http_progress_fn_t      m_progress;  // optional
		void*                   m_progress_context;
		const std::atomic_bool* m_cancel;  // optional; set it from any thread to stop the request
	};

	struct http_response_t {
		http_status_t m_status{ http_status_t::network_error };
		std::int32_t  m_code{ };        // the HTTP status code; 0 when none arrived
		std::uint64_t m_received{ };    // body bytes delivered to the sink, after decompression
		std::string   m_etag;           // empty when the server sent none
		std::string   m_last_modified;  // empty when the server sent none
		std::string   m_error;          // a short reason when the status isn't ok or not_modified
	};

	// whether this machine can make requests: WinHTTP is always there on
	// Windows; on Linux it is libcurl, loaded at first use from the Steam
	// Runtime or the system. never loads anything twice.
	bool http_available( ) noexcept;

	// perform one GET and wait for it: a blocking call meant for a worker thread, never the game thread. accepts
	// gzip and deflate and decodes them before the sink sees the body, follows redirects, and verifies TLS with the
	// system's certificates. any thread may call it; requests on different threads run independently.
	http_response_t http_get( const http_request_t& request );

	// one POST: the request a GET takes, plus a body sent as it is.
	struct http_post_t {
		http_request_t m_request;       // its conditional headers aren't sent
		const char*    m_content_type;  // sent as Content-Type, e.g. "application/x-www-form-urlencoded"
		const void*    m_body;          // borrowed for the call; may be null when m_body_size is 0
		std::size_t    m_body_size;
	};

	// perform one POST and wait for it, as http_get does. the answer's body reaches the sink only for a 2xx. a redirect
	// is an http_error with its code, never followed: the body may hold a secret that only this address may get.
	http_response_t http_post( const http_post_t& post );

	// the name of a status, for logs and p2sr_status.
	inline const char* http_status_name( http_status_t status ) noexcept {
		switch( status ) {
		case http_status_t::ok:
			return "ok";
		case http_status_t::not_modified:
			return "not modified";
		case http_status_t::http_error:
			return "http error";
		case http_status_t::network_error:
			return "network error";
		case http_status_t::timeout:
			return "timeout";
		case http_status_t::cancelled:
			return "cancelled";
		case http_status_t::unavailable:
			return "unavailable";
		default:
			return "unknown";
		}
	}
}
