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

			explicit Handle( HINTERNET handle ) noexcept : m_handle{ handle } {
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
			WinHttpQueryHeaders( request, header, WINHTTP_HEADER_NAME_BY_INDEX, WINHTTP_NO_OUTPUT_BUFFER, &size,
			                     WINHTTP_NO_HEADER_INDEX );

			if( GetLastError( ) != ERROR_INSUFFICIENT_BUFFER || size == 0 )
				return { };

			std::wstring value( size / sizeof( wchar_t ) + 1, L'\0' );

			if( !WinHttpQueryHeaders( request, header, WINHTTP_HEADER_NAME_BY_INDEX, value.data( ), &size,
			                          WINHTTP_NO_HEADER_INDEX ) )
				return { };

			value.resize( size / sizeof( wchar_t ) );

			return value;
		}

		bool cancelled( const http_request_t& request ) noexcept {
			return request.m_cancel && request.m_cancel->load( std::memory_order_relaxed );
		}

		// the status for a step WinHTTP failed.
		http_response_t failure( const http_request_t& request, http_response_t response, const char* step,
		                         DWORD error ) {
			if( cancelled( request ) ) {
				response.m_status = http_status_t::cancelled;
				response.m_error  = "cancelled";

				return response;
			}

			response.m_status = error == ERROR_WINHTTP_TIMEOUT ? http_status_t::timeout : http_status_t::network_error;
			response.m_error  = std::string{ step } + " failed (winhttp " + std::to_string( error ) + ")";

			return response;
		}

		// an asynchronous WinHTTP request that its own thread waits for step by step, so a cancel ends the wait at
		// once. a synchronous one can't be ended: WinHTTP doesn't allow closing it from another thread.
		class PendingRequest {
		public:
			// WinHTTP may use this object and its buffer until the last callback, handle closing.
			~PendingRequest( ) {
				if( m_handle )
					WinHttpCloseHandle( m_handle );

				if( m_watched )
					WaitForSingleObject( m_closed, INFINITE );

				if( m_answered )
					CloseHandle( m_answered );

				if( m_closed )
					CloseHandle( m_closed );
			}

			PendingRequest( const http_request_t& request, HINTERNET handle )
			    : m_request{ request }, m_handle{ handle } {
				if( !m_handle || !m_answered || !m_closed )
					return;

				// every callback gets this object, the last one included.
				DWORD_PTR context = reinterpret_cast< DWORD_PTR >( this );
				if( !WinHttpSetOption( m_handle, WINHTTP_OPTION_CONTEXT_VALUE, &context, sizeof( context ) ) )
					return;

				const DWORD events = WINHTTP_CALLBACK_FLAG_ALL_COMPLETIONS | WINHTTP_CALLBACK_FLAG_HANDLES;
				m_watched          = WinHttpSetStatusCallback( m_handle, &on_status, events, 0 ) !=
				            WINHTTP_INVALID_STATUS_CALLBACK;
			}

			PendingRequest( const PendingRequest& )            = delete;
			PendingRequest& operator=( const PendingRequest& ) = delete;

			explicit operator bool( ) const noexcept {
				return m_watched;
			}

			HINTERNET get( ) const noexcept {
				return m_handle;
			}

			// why the last step failed; not to be asked after a cancel, when the step may still be running.
			DWORD error( ) const noexcept {
				return m_error;
			}

			// sends the request, with a POST's body, and waits for the answer's headers. headers and post have to outlive this
			// object.
			bool send( const std::wstring& headers, const http_post_t* post ) {
				const wchar_t* text   = headers.empty( ) ? WINHTTP_NO_ADDITIONAL_HEADERS : headers.c_str( );
				const DWORD    length = headers.empty( ) ? 0 : static_cast< DWORD >( -1 );

				const bool  has_body = post && post->m_body_size > 0;
				void* const body     = has_body ? const_cast< void* >( post->m_body ) : WINHTTP_NO_REQUEST_DATA;
				const auto  size     = has_body ? static_cast< DWORD >( post->m_body_size ) : 0;

				return finish( WinHttpSendRequest( m_handle, text, length, body, size, size,
				                                   reinterpret_cast< DWORD_PTR >( this ) ) ) &&
				       finish( WinHttpReceiveResponse( m_handle, nullptr ) );
			}

			// waits for the next piece of the body, in data( ); a size of 0 is its end.
			bool read( DWORD& size ) {
				if( !finish( WinHttpReadData( m_handle, m_buffer.data( ), read_size, nullptr ) ) )
					return false;

				size = m_read;
				return true;
			}

			const char* data( ) const noexcept {
				return m_buffer.data( );
			}

		private:
			// how often a wait looks at the cancel flag.
			static constexpr DWORD look_ms{ 50 };

			// waits for the step that was just started; false when it failed or the request was cancelled.
			bool finish( BOOL started ) {
				if( !started ) {
					m_error = GetLastError( );
					return false;
				}

				while( WaitForSingleObject( m_answered, look_ms ) == WAIT_TIMEOUT ) {
					if( cancelled( m_request ) )
						return false;
				}

				return m_error == ERROR_SUCCESS;
			}

			// on a thread of WinHTTP's, or inside the call that started the step. setting the event comes last: the
			// object may be gone right after.
			static void CALLBACK on_status( HINTERNET, DWORD_PTR context, DWORD status, void* information,
			                                DWORD length ) {
				auto* request = reinterpret_cast< PendingRequest* >( context );

				switch( status ) {
				case WINHTTP_CALLBACK_STATUS_REQUEST_ERROR:
					request->m_error = static_cast< const WINHTTP_ASYNC_RESULT* >( information )->dwError;
					SetEvent( request->m_answered );
					break;

				case WINHTTP_CALLBACK_STATUS_READ_COMPLETE:
					request->m_read = length;
					SetEvent( request->m_answered );
					break;

				case WINHTTP_CALLBACK_STATUS_SENDREQUEST_COMPLETE:
				case WINHTTP_CALLBACK_STATUS_HEADERS_AVAILABLE:
					SetEvent( request->m_answered );
					break;

				case WINHTTP_CALLBACK_STATUS_HANDLE_CLOSING:
					SetEvent( request->m_closed );
					break;

				default:
					break;
				}
			}

			const http_request_t& m_request;
			HINTERNET             m_handle;
			HANDLE                m_answered{ CreateEventW( nullptr, FALSE, FALSE, nullptr ) };  // the step has ended
			HANDLE                m_closed{ CreateEventW( nullptr, TRUE, FALSE, nullptr ) };
			bool                  m_watched{ };  // the callbacks come, handle closing too

			// a step's result, from the callback.
			DWORD               m_error{ ERROR_SUCCESS };
			DWORD               m_read{ };
			std::vector< char > m_buffer = std::vector< char >( read_size );
		};

		struct url_t {
			std::wstring  m_host;
			std::wstring  m_path;  // the query included
			INTERNET_PORT m_port;
			bool          m_secure;
		};

		// false for anything but an http or https address.
		bool parse_url( const std::wstring& url, url_t& out ) {
			URL_COMPONENTS parts{ };
			parts.dwStructSize      = sizeof( parts );
			parts.dwHostNameLength  = static_cast< DWORD >( -1 );
			parts.dwUrlPathLength   = static_cast< DWORD >( -1 );
			parts.dwExtraInfoLength = static_cast< DWORD >( -1 );

			if( url.empty( ) || !WinHttpCrackUrl( url.c_str( ), 0, 0, &parts ) ||
			    ( parts.nScheme != INTERNET_SCHEME_HTTPS && parts.nScheme != INTERNET_SCHEME_HTTP ) )
				return false;

			out.m_host.assign( parts.lpszHostName, parts.dwHostNameLength );
			out.m_path.assign( parts.lpszUrlPath, parts.dwUrlPathLength );
			out.m_path.append( parts.lpszExtraInfo, parts.dwExtraInfoLength );

			if( out.m_path.empty( ) )
				out.m_path = L"/";

			out.m_port   = parts.nPort;
			out.m_secure = parts.nScheme == INTERNET_SCHEME_HTTPS;

			return true;
		}

		std::wstring request_headers( const http_request_t& request, const http_post_t* post ) {
			std::wstring headers;

			if( request.m_if_none_match && request.m_if_none_match[ 0 ] )
				headers += L"If-None-Match: " + to_wide( request.m_if_none_match ) + L"\r\n";

			if( request.m_if_modified_since && request.m_if_modified_since[ 0 ] )
				headers += L"If-Modified-Since: " + to_wide( request.m_if_modified_since ) + L"\r\n";

			if( post && post->m_content_type && post->m_content_type[ 0 ] )
				headers += L"Content-Type: " + to_wide( post->m_content_type ) + L"\r\n";

			return headers;
		}

		// how many bytes the sink will get, from the server; 0 when that isn't known, as for a compressed body, which
		// comes with its compressed size.
		std::uint64_t announced_size( HINTERNET request ) {
			const std::wstring length = query_header( request, WINHTTP_QUERY_CONTENT_LENGTH );
			const std::wstring coding = query_header( request, WINHTTP_QUERY_CONTENT_ENCODING );

			return length.empty( ) || !coding.empty( ) ? 0 : std::wcstoull( length.c_str( ), nullptr, 10 );
		}

		// hands the body to the request's sink, piece by piece.
		http_response_t receive_body( const http_request_t& request, PendingRequest& pending,
		                              http_response_t response ) {
			const std::uint64_t total = announced_size( pending.get( ) );

			for( ;; ) {
				if( cancelled( request ) ) {
					response.m_status = http_status_t::cancelled;
					return response;
				}

				DWORD read{ };
				if( !pending.read( read ) )
					return failure( request, response, "read", pending.error( ) );

				if( read == 0 )
					break;

				response.m_received += read;

				if( !request.m_sink( request.m_sink_context, pending.data( ), read ) ) {
					response.m_status = http_status_t::cancelled;
					return response;
				}

				if( request.m_progress &&
				    !request.m_progress( request.m_progress_context, response.m_received, total ) ) {
					response.m_status = http_status_t::cancelled;
					return response;
				}
			}

			// WinHTTP takes a connection that closes too early for the end of the body. only when it unpacks or joins the
			// body itself does it notice.
			if( response.m_received < total ) {
				response.m_status = http_status_t::network_error;
				response.m_error  = "ended after " + std::to_string( response.m_received ) + " of " +
				                   std::to_string( total ) + " bytes";

				return response;
			}

			response.m_status = http_status_t::ok;

			return response;
		}

		// the answer's code and the headers the caller keeps.
		void read_head( HINTERNET handle, http_response_t& response ) {
			DWORD code{ };
			DWORD size{ sizeof( code ) };
			WinHttpQueryHeaders( handle, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
			                     WINHTTP_HEADER_NAME_BY_INDEX, &code, &size, WINHTTP_NO_HEADER_INDEX );

			response.m_code          = static_cast< std::int32_t >( code );
			response.m_etag          = to_utf8( query_header( handle, WINHTTP_QUERY_ETAG ) );
			response.m_last_modified = to_utf8( query_header( handle, WINHTTP_QUERY_LAST_MODIFIED ) );
		}
	}

	bool http_available( ) noexcept {
		return true;
	}

	namespace {
		// one request: a POST when post isn't null, with the same request in it.
		http_response_t perform( const http_request_t& request, const http_post_t* post ) {
			http_response_t response{ };

			if( !request.m_url || !request.m_sink ) {
				response.m_error = "no url or sink";
				return response;
			}

			url_t url{ };
			if( !parse_url( to_wide( request.m_url ), url ) ) {
				response.m_error = "bad url";
				return response;
			}

			const std::wstring agent = to_wide( request.m_user_agent ? request.m_user_agent : "" );

			const Handle session{ WinHttpOpen( agent.empty( ) ? nullptr : agent.c_str( ), WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
			                                   WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, WINHTTP_FLAG_ASYNC ) };
			if( !session )
				return failure( request, response, "open", GetLastError( ) );

			// resolve, connect, send and each receive get the same limit; a
			// receive that waits longer than it is a stalled transfer.
			const int timeout = request.m_timeout_ms ? static_cast< int >( request.m_timeout_ms ) : 15000;
			WinHttpSetTimeouts( session.get( ), timeout, timeout, timeout, timeout );

			// WinHTTP sends Accept-Encoding and decodes the body itself on
			// Windows 8.1 and later; older systems just get it uncompressed.
			DWORD decompression{ WINHTTP_DECOMPRESSION_FLAG_ALL };
			WinHttpSetOption( session.get( ), WINHTTP_OPTION_DECOMPRESSION, &decompression, sizeof( decompression ) );

			// connect and send the request.
			const Handle connection{ WinHttpConnect( session.get( ), url.m_host.c_str( ), url.m_port, 0 ) };
			if( !connection )
				return failure( request, response, "connect", GetLastError( ) );

			const DWORD flags = url.m_secure ? WINHTTP_FLAG_SECURE : 0;

			const std::wstring headers = request_headers( request, post );

			PendingRequest pending{ request,
			                        WinHttpOpenRequest( connection.get( ), post ? L"POST" : L"GET", url.m_path.c_str( ), nullptr,
			                                            WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, flags ) };
			if( !pending )
				return failure( request, response, "request", GetLastError( ) );

			// a POST's body goes to this address only.
			DWORD redirects{ WINHTTP_DISABLE_REDIRECTS };
			if( post && !WinHttpSetOption( pending.get( ), WINHTTP_OPTION_DISABLE_FEATURE, &redirects, sizeof( redirects ) ) )
				return failure( request, response, "redirects", GetLastError( ) );

			if( !pending.send( headers, post ) )
				return failure( request, response, "send", pending.error( ) );

			// only a successful answer's body reaches the sink.
			read_head( pending.get( ), response );

			if( response.m_code == 304 ) {
				response.m_status = http_status_t::not_modified;
				return response;
			}

			if( response.m_code < 200 || response.m_code >= 300 ) {
				response.m_status = http_status_t::http_error;
				response.m_error  = "http " + std::to_string( response.m_code );

				return response;
			}

			return receive_body( request, pending, response );
		}
	}

	http_response_t http_get( const http_request_t& request ) {
		return perform( request, nullptr );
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

		return perform( request, &post );
	}
}
