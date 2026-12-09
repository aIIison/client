#include "http.h"

#include "text_windows.h"

#include <Windows.h>
#include <winhttp.h>

#include <cstdlib>
#include <string>
#include <vector>

#pragma comment( lib, "winhttp.lib" )

namespace p2sr::os {
	namespace {
		// one read from the connection; also the most the sink gets at once.
		constexpr DWORD read_size{ 64 * 1024 };

		// a WinHTTP handle that closes itself.
		class Handle {
		public:
			~Handle( ) {
				if( m_handle )
					WinHttpCloseHandle( m_handle );
			}

			explicit Handle( HINTERNET handle ) noexcept
			    : m_handle{ handle } {
			}

			Handle( const Handle& )            = delete;
			Handle& operator=( const Handle& ) = delete;

			HINTERNET get( ) const noexcept {
				return m_handle;
			}

			explicit operator bool( ) const noexcept {
				return m_handle != nullptr;
			}

		private:
			HINTERNET m_handle;
		};

		// a response header as text; empty when the server didn't send it.
		std::wstring query_header( HINTERNET request, DWORD header ) {
			DWORD size{ };
			WinHttpQueryHeaders( request, header, WINHTTP_HEADER_NAME_BY_INDEX, WINHTTP_NO_OUTPUT_BUFFER, &size, WINHTTP_NO_HEADER_INDEX );
			if( GetLastError( ) != ERROR_INSUFFICIENT_BUFFER || size == 0 )
				return { };

			std::wstring value( size / sizeof( wchar_t ) + 1, L'\0' );
			if( !WinHttpQueryHeaders( request, header, WINHTTP_HEADER_NAME_BY_INDEX, value.data( ), &size, WINHTTP_NO_HEADER_INDEX ) )
				return { };

			value.resize( size / sizeof( wchar_t ) );

			return value;
		}

		// the status for the last WinHTTP failure.
		http_response_t failure( http_response_t response, const char* step ) {
			const DWORD error = GetLastError( );
			response.m_status = error == ERROR_WINHTTP_TIMEOUT ? http_status_t::timeout : http_status_t::network_error;
			response.m_error  = std::string{ step } + " failed (winhttp " + std::to_string( error ) + ")";

			return response;
		}

		bool cancelled( const http_request_t& request ) noexcept {
			return request.m_cancel && request.m_cancel->load( std::memory_order_relaxed );
		}
	}

	bool http_available( ) noexcept {
		return true;
	}

	namespace {
		// one request of either verb; body and content_type are null for a GET.
		http_response_t perform( const http_request_t& request, const wchar_t* verb, const char* content_type, const void* body, std::size_t body_size ) {
			http_response_t response{ };
			if( !request.m_url || !request.m_sink ) {
				response.m_error = "no url or sink";
				return response;
			}

			const std::wstring url = to_wide( request.m_url );
			URL_COMPONENTS     parts{ };
			parts.dwStructSize      = sizeof( parts );
			parts.dwHostNameLength  = static_cast< DWORD >( -1 );
			parts.dwUrlPathLength   = static_cast< DWORD >( -1 );
			parts.dwExtraInfoLength = static_cast< DWORD >( -1 );
			if( url.empty( ) || !WinHttpCrackUrl( url.c_str( ), 0, 0, &parts ) || ( parts.nScheme != INTERNET_SCHEME_HTTPS && parts.nScheme != INTERNET_SCHEME_HTTP ) ) {
				response.m_error = "bad url";
				return response;
			}

			const std::wstring host{ parts.lpszHostName, parts.dwHostNameLength };
			std::wstring       path{ parts.lpszUrlPath, parts.dwUrlPathLength };
			path.append( parts.lpszExtraInfo, parts.dwExtraInfoLength );
			if( path.empty( ) )
				path = L"/";

			const std::wstring agent = to_wide( request.m_user_agent ? request.m_user_agent : "" );
			const Handle       session{ WinHttpOpen( agent.empty( ) ? nullptr : agent.c_str( ), WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0 ) };
			if( !session )
				return failure( response, "open" );

			// resolve, connect, send and each receive get the same limit; a
			// receive that waits longer than it is a stalled transfer.
			const int timeout = request.m_timeout_ms ? static_cast< int >( request.m_timeout_ms ) : 15000;
			WinHttpSetTimeouts( session.get( ), timeout, timeout, timeout, timeout );

			// WinHTTP sends Accept-Encoding and decodes the body itself on
			// Windows 8.1 and later; older systems just get it uncompressed.
			DWORD decompression{ WINHTTP_DECOMPRESSION_FLAG_ALL };
			WinHttpSetOption( session.get( ), WINHTTP_OPTION_DECOMPRESSION, &decompression, sizeof( decompression ) );

			const Handle connection{ WinHttpConnect( session.get( ), host.c_str( ), parts.nPort, 0 ) };
			if( !connection )
				return failure( response, "connect" );

			const DWORD  flags = parts.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0;
			const Handle handle{ WinHttpOpenRequest( connection.get( ), verb, path.c_str( ), nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, flags ) };
			if( !handle )
				return failure( response, "request" );

			std::wstring headers;
			if( request.m_if_none_match && request.m_if_none_match[ 0 ] )
				headers += L"If-None-Match: " + to_wide( request.m_if_none_match ) + L"\r\n";
			if( request.m_if_modified_since && request.m_if_modified_since[ 0 ] )
				headers += L"If-Modified-Since: " + to_wide( request.m_if_modified_since ) + L"\r\n";
			if( content_type && content_type[ 0 ] )
				headers += L"Content-Type: " + to_wide( content_type ) + L"\r\n";

			// a POST's body goes with the request in one piece.
			const LPVOID data   = body_size ? const_cast< void* >( body ) : WINHTTP_NO_REQUEST_DATA;
			const auto   length = static_cast< DWORD >( body_size );
			const BOOL   sent   = WinHttpSendRequest( handle.get( ), headers.empty( ) ? WINHTTP_NO_ADDITIONAL_HEADERS : headers.c_str( ), headers.empty( ) ? 0 : static_cast< DWORD >( -1 ), data, length, length, 0 );
			if( !sent || !WinHttpReceiveResponse( handle.get( ), nullptr ) )
				return failure( response, "send" );

			DWORD code{ };
			DWORD size{ sizeof( code ) };
			WinHttpQueryHeaders( handle.get( ), WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &code, &size, WINHTTP_NO_HEADER_INDEX );
			response.m_code          = static_cast< std::int32_t >( code );
			response.m_etag          = to_utf8( query_header( handle.get( ), WINHTTP_QUERY_ETAG ) );
			response.m_last_modified = to_utf8( query_header( handle.get( ), WINHTTP_QUERY_LAST_MODIFIED ) );

			if( code == 304 ) {
				response.m_status = http_status_t::not_modified;
				return response;
			}

			if( code < 200 || code >= 300 ) {
				response.m_status = http_status_t::http_error;
				response.m_error  = "http " + std::to_string( code );
				return response;
			}

			// the declared size is only a hint for progress; a compressed body
			// declares its compressed size.
			const std::wstring  length_text = query_header( handle.get( ), WINHTTP_QUERY_CONTENT_LENGTH );
			const std::uint64_t total       = length_text.empty( ) ? 0 : std::wcstoull( length_text.c_str( ), nullptr, 10 );

			std::vector< char > buffer( read_size );
			for( ;; ) {
				if( cancelled( request ) ) {
					response.m_status = http_status_t::cancelled;
					return response;
				}

				DWORD read{ };
				if( !WinHttpReadData( handle.get( ), buffer.data( ), read_size, &read ) )
					return failure( response, "read" );
				if( read == 0 )
					break;

				response.m_received += read;
				if( !request.m_sink( request.m_sink_context, buffer.data( ), read ) ) {
					response.m_status = http_status_t::cancelled;
					return response;
				}
				if( request.m_progress && !request.m_progress( request.m_progress_context, response.m_received, total ) ) {
					response.m_status = http_status_t::cancelled;
					return response;
				}
			}

			response.m_status = http_status_t::ok;

			return response;
		}
	}

	http_response_t http_get( const http_request_t& request ) {
		return perform( request, L"GET", nullptr, nullptr, 0 );
	}

	http_response_t http_post( const http_post_t& post ) {
		if( post.m_body_size && !post.m_body ) {
			http_response_t response{ };
			response.m_error = "no body";
			return response;
		}

		// the conditional headers belong to a GET.
		http_request_t request      = post.m_request;
		request.m_if_none_match     = nullptr;
		request.m_if_modified_since = nullptr;
		return perform( request, L"POST", post.m_content_type, post.m_body, post.m_body_size );
	}
}
