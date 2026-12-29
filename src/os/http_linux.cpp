#include "http.h"

#include "library_functions_linux.h"

#include <dlfcn.h>
#include <strings.h>

#include <cstdint>
#include <cstring>
#include <mutex>
#include <string>

namespace p2sr::os {
	namespace {
		// libcurl's ABI, declared here instead of including its headers: the
		// library is loaded at runtime from the Steam Runtime or the system, so
		// nothing is linked or vendored. the values are part of its stable ABI.
		using curl_handle_t = void;
		using curl_list_t   = void;
		using curl_code_t   = int;

		constexpr long curl_global_default{ 3 };
		constexpr int  curlopt_writedata{ 10001 };
		constexpr int  curlopt_url{ 10002 };
		constexpr int  curlopt_low_speed_limit{ 19 };
		constexpr int  curlopt_low_speed_time{ 20 };
		constexpr int  curlopt_useragent{ 10018 };
		constexpr int  curlopt_httpheader{ 10023 };
		constexpr int  curlopt_headerdata{ 10029 };
		constexpr int  curlopt_noprogress{ 43 };
		constexpr int  curlopt_post{ 47 };
		constexpr int  curlopt_postfieldsize{ 60 };
		constexpr int  curlopt_postfields{ 10015 };
		constexpr int  curlopt_followlocation{ 52 };
		constexpr int  curlopt_maxredirs{ 68 };
		constexpr int  curlopt_nosignal{ 99 };
		constexpr int  curlopt_accept_encoding{ 10102 };
		constexpr int  curlopt_connecttimeout_ms{ 156 };
		constexpr int  curlopt_progressdata{ 10057 };
		constexpr int  curlopt_writefunction{ 20011 };
		constexpr int  curlopt_headerfunction{ 20079 };
		// The Steam Runtime's libcurl 7.22 predates XFERINFOFUNCTION. Its progress callback also works on newer versions.
		constexpr int curlopt_progressfunction{ 20056 };
		constexpr int curlinfo_response_code{ 0x200000 + 2 };
		constexpr int curle_ok{ 0 };
		constexpr int curle_operation_timedout{ 28 };
		constexpr int curle_aborted_by_callback{ 42 };

		using write_fn_t    = std::size_t ( * )( char* data, std::size_t size, std::size_t count, void* context );
		using progress_fn_t = int ( * )( void* context, double download_total, double downloaded,
		                                 double upload_total, double uploaded );

		struct curl_api_t {
			curl_code_t ( *m_global_init )( long flags );
			curl_handle_t* ( *m_easy_init )( );
			curl_code_t ( *m_easy_setopt )( curl_handle_t* handle, int option, ... );
			curl_code_t ( *m_easy_perform )( curl_handle_t* handle );
			curl_code_t ( *m_easy_getinfo )( curl_handle_t* handle, int info, ... );
			void ( *m_easy_cleanup )( curl_handle_t* handle );
			const char* ( *m_easy_strerror )( curl_code_t code );
			curl_list_t* ( *m_slist_append )( curl_list_t* list, const char* text );
			void ( *m_slist_free_all )( curl_list_t* list );
		};

		// the Steam Runtime ships libcurl.so.4 for 32-bit games; distributions
		// may only have the GnuTLS build. either works.
		constexpr const char* library_names[]{ "libcurl.so.4", "libcurl-gnutls.so.4", "libcurl.so" };

		std::once_flag g_load_once;
		curl_api_t     g_curl{ };
		bool           g_loaded{ };

		// OpenSSL's locks (lock_openssl). like the library, they stay until the process exits.
		std::mutex* g_openssl_locks{ };

		using openssl_lock_fn_t = void ( * )( int mode, int lock, const char* file, int line );

		void on_openssl_lock( int mode, int lock, const char*, int ) {
			constexpr int take{ 1 };

			if( mode & take )
				g_openssl_locks[ lock ].lock( );
			else
				g_openssl_locks[ lock ].unlock( );
		}

		// OpenSSL before 1.1, as in the Steam Runtime, leaves its locks to the program. without them, requests on two
		// threads crashed the game in its random numbers (docs/re/loader.md, "Requests at the same time"). newer ones
		// lock by themselves and don't have these functions.
		void lock_openssl( void* curl ) {
			int ( *lock_count )( ){ };
			openssl_lock_fn_t ( *current_callback )( ){ };
			void ( *set_callback )( openssl_lock_fn_t callback ){ };

			const bool resolved = find_function( curl, "CRYPTO_num_locks", lock_count ) &&
			                      find_function( curl, "CRYPTO_get_locking_callback", current_callback ) &&
			                      find_function( curl, "CRYPTO_set_locking_callback", set_callback );
			if( !resolved || current_callback( ) )
				return;

			g_openssl_locks = new std::mutex[ static_cast< std::size_t >( lock_count( ) ) ];
			set_callback( &on_openssl_lock );
		}

		// load libcurl and initialize it once per process; curl_global_init
		// isn't thread-safe, so it runs under the once flag. the library stays
		// loaded until the process exits.
		void load( ) {
			void* library{ };

			for( const char* name : library_names ) {
				library = dlopen( name, RTLD_NOW | RTLD_LOCAL );
				if( library )
					break;
			}

			if( !library )
				return;

			// all of it or nothing.
			curl_api_t api{ };

			const bool resolved = find_function( library, "curl_global_init", api.m_global_init ) &&
			                      find_function( library, "curl_easy_init", api.m_easy_init ) &&
			                      find_function( library, "curl_easy_setopt", api.m_easy_setopt ) &&
			                      find_function( library, "curl_easy_perform", api.m_easy_perform ) &&
			                      find_function( library, "curl_easy_getinfo", api.m_easy_getinfo ) &&
			                      find_function( library, "curl_easy_cleanup", api.m_easy_cleanup ) &&
			                      find_function( library, "curl_easy_strerror", api.m_easy_strerror ) &&
			                      find_function( library, "curl_slist_append", api.m_slist_append ) &&
			                      find_function( library, "curl_slist_free_all", api.m_slist_free_all );
			if( !resolved || api.m_global_init( curl_global_default ) != curle_ok ) {
				dlclose( library );
				return;
			}

			lock_openssl( library );

			g_curl   = api;
			g_loaded = true;
		}

		bool loaded( ) {
			std::call_once( g_load_once, load );

			return g_loaded;
		}

		// what one transfer needs inside libcurl's callbacks.
		struct transfer_t {
			const http_request_t* m_request;
			http_response_t*      m_response;
			curl_handle_t*        m_handle;
			bool                  m_stopped;  // the sink or the progress callback asked to stop
		};

		bool cancelled( const http_request_t& request ) noexcept {
			return request.m_cancel && request.m_cancel->load( std::memory_order_relaxed );
		}

		std::size_t on_body( char* data, std::size_t size, std::size_t count, void* context ) {
			auto*             transfer = static_cast< transfer_t* >( context );
			const std::size_t bytes    = size * count;

			// only a successful answer's body reaches the sink, as on Windows; an
			// error page is read and dropped.
			long code{ };
			g_curl.m_easy_getinfo( transfer->m_handle, curlinfo_response_code, &code );

			if( code < 200 || code >= 300 )
				return bytes;

			if( cancelled( *transfer->m_request ) ) {
				transfer->m_stopped = true;
				return 0;
			}

			// counted before the sink sees it, as on Windows.
			transfer->m_response->m_received += bytes;

			if( !transfer->m_request->m_sink( transfer->m_request->m_sink_context, data, bytes ) ) {
				transfer->m_stopped = true;
				return 0;
			}

			return bytes;
		}

		// a header line's value when it is the named header, case-insensitive.
		bool header_value( const char* line, std::size_t length, const char* name, std::string& value ) {
			const std::size_t name_length = std::strlen( name );
			if( length <= name_length || line[ name_length ] != ':' || strncasecmp( line, name, name_length ) != 0 )
				return false;

			// the value without the spaces around it and the line's end.
			std::size_t begin = name_length + 1;
			std::size_t end   = length;
			while( begin < end && ( line[ begin ] == ' ' || line[ begin ] == '\t' ) )
				++begin;

			while( end > begin && ( line[ end - 1 ] == '\r' || line[ end - 1 ] == '\n' || line[ end - 1 ] == ' ' ) )
				--end;

			value.assign( line + begin, end - begin );

			return true;
		}

		std::size_t on_header( char* data, std::size_t size, std::size_t count, void* context ) {
			auto*             transfer = static_cast< transfer_t* >( context );
			const std::size_t length   = size * count;

			// every response in a redirect chain starts with a status line;
			// only the last response's headers count.
			if( length >= 5 && std::strncmp( data, "HTTP/", 5 ) == 0 ) {
				transfer->m_response->m_etag.clear( );
				transfer->m_response->m_last_modified.clear( );
			}

			header_value( data, length, "ETag", transfer->m_response->m_etag );
			header_value( data, length, "Last-Modified", transfer->m_response->m_last_modified );

			return length;
		}

		int on_progress( void* context, double download_total, double downloaded, double, double ) {
			auto*                 transfer = static_cast< transfer_t* >( context );
			const http_request_t& request  = *transfer->m_request;

			if( cancelled( request ) ) {
				transfer->m_stopped = true;
				return 1;
			}

			if( request.m_progress && downloaded > 0 &&
			    !request.m_progress( request.m_progress_context, static_cast< std::uint64_t >( downloaded ),
			                         static_cast< std::uint64_t >( download_total ) ) ) {
				transfer->m_stopped = true;
				return 1;
			}

			return 0;
		}

		// the headers that make the request conditional, and a POST's; null for none.
		curl_list_t* request_headers( const http_request_t& request, const http_post_t* post ) {
			curl_list_t* headers{ };

			if( request.m_if_none_match && request.m_if_none_match[ 0 ] ) {
				const std::string line = std::string{ "If-None-Match: " } + request.m_if_none_match;
				headers                = g_curl.m_slist_append( headers, line.c_str( ) );
			}

			if( request.m_if_modified_since && request.m_if_modified_since[ 0 ] ) {
				const std::string line = std::string{ "If-Modified-Since: " } + request.m_if_modified_since;
				headers                = g_curl.m_slist_append( headers, line.c_str( ) );
			}

			if( !post )
				return headers;

			if( post->m_content_type && post->m_content_type[ 0 ] ) {
				const std::string line = std::string{ "Content-Type: " } + post->m_content_type;
				headers                = g_curl.m_slist_append( headers, line.c_str( ) );
			}

			// libcurl first asks whether the server takes a larger body, and waits. without this header it sends it at once,
			// as WinHTTP does.
			return g_curl.m_slist_append( headers, "Expect:" );
		}

		void set_options( curl_handle_t* handle, const http_request_t& request, transfer_t& transfer,
		                  curl_list_t* headers ) {
			g_curl.m_easy_setopt( handle, curlopt_url, request.m_url );
			g_curl.m_easy_setopt( handle, curlopt_useragent, request.m_user_agent ? request.m_user_agent : "" );
			g_curl.m_easy_setopt( handle, curlopt_nosignal, 1L );
			g_curl.m_easy_setopt( handle, curlopt_followlocation, 1L );
			g_curl.m_easy_setopt( handle, curlopt_maxredirs, 5L );
			g_curl.m_easy_setopt( handle, curlopt_accept_encoding, "" );

			// a stall shorter than a second would never trip: libcurl counts the
			// low-speed window in whole seconds.
			const long timeout_ms    = request.m_timeout_ms ? static_cast< long >( request.m_timeout_ms ) : 15000L;
			const long stall_seconds = timeout_ms < 1000 ? 1L : timeout_ms / 1000;
			g_curl.m_easy_setopt( handle, curlopt_connecttimeout_ms, timeout_ms );
			g_curl.m_easy_setopt( handle, curlopt_low_speed_limit, 1L );
			g_curl.m_easy_setopt( handle, curlopt_low_speed_time, stall_seconds );

			// the callbacks all get the transfer.
			g_curl.m_easy_setopt( handle, curlopt_writefunction, static_cast< write_fn_t >( on_body ) );
			g_curl.m_easy_setopt( handle, curlopt_writedata, &transfer );
			g_curl.m_easy_setopt( handle, curlopt_headerfunction, static_cast< write_fn_t >( on_header ) );
			g_curl.m_easy_setopt( handle, curlopt_headerdata, &transfer );
			g_curl.m_easy_setopt( handle, curlopt_noprogress, 0L );
			g_curl.m_easy_setopt( handle, curlopt_progressfunction, static_cast< progress_fn_t >( on_progress ) );
			g_curl.m_easy_setopt( handle, curlopt_progressdata, &transfer );

			if( headers )
				g_curl.m_easy_setopt( handle, curlopt_httpheader, headers );
		}

		// the size as well, so libcurl never reads the body as a C string. it goes to this address only, so no redirect is
		// followed.
		void set_body( curl_handle_t* handle, const http_post_t& post ) {
			g_curl.m_easy_setopt( handle, curlopt_followlocation, 0L );
			g_curl.m_easy_setopt( handle, curlopt_post, 1L );
			g_curl.m_easy_setopt( handle, curlopt_postfieldsize, static_cast< long >( post.m_body_size ) );
			g_curl.m_easy_setopt( handle, curlopt_postfields, post.m_body_size ? post.m_body : "" );
		}

		// how the transfer ended, from libcurl's result and the server's code.
		void set_status( http_response_t& response, curl_code_t result, bool stopped ) {
			const std::int32_t code = response.m_code;

			if( stopped || result == curle_aborted_by_callback )
				response.m_status = http_status_t::cancelled;
			else if( result == curle_operation_timedout ) {
				response.m_status = http_status_t::timeout;
				response.m_error  = g_curl.m_easy_strerror( result );
			}
			else if( result != curle_ok ) {
				response.m_status = http_status_t::network_error;
				response.m_error  = g_curl.m_easy_strerror( result );
			}
			else if( code == 304 )
				response.m_status = http_status_t::not_modified;
			else if( code < 200 || code >= 300 ) {
				response.m_status = http_status_t::http_error;
				response.m_error  = "http " + std::to_string( code );
			}
			else
				response.m_status = http_status_t::ok;
		}
	}

	bool http_available( ) noexcept {
		return loaded( );
	}

	namespace {
		// one request: a POST when post isn't null, with the same request in it.
		http_response_t perform( const http_request_t& request, const http_post_t* post ) {
			http_response_t response{ };

			if( !request.m_url || !request.m_sink ) {
				response.m_error = "no url or sink";
				return response;
			}

			if( !loaded( ) ) {
				response.m_status = http_status_t::unavailable;
				response.m_error  = "libcurl not found";

				return response;
			}

			curl_handle_t* handle = g_curl.m_easy_init( );
			if( !handle ) {
				response.m_error = "curl_easy_init failed";
				return response;
			}

			transfer_t transfer{ };
			transfer.m_request  = &request;
			transfer.m_response = &response;
			transfer.m_handle   = handle;

			curl_list_t* const headers = request_headers( request, post );
			set_options( handle, request, transfer, headers );

			if( post )
				set_body( handle, *post );

			const curl_code_t result = g_curl.m_easy_perform( handle );

			long code{ };
			g_curl.m_easy_getinfo( handle, curlinfo_response_code, &code );
			response.m_code = static_cast< std::int32_t >( code );
			set_status( response, result, transfer.m_stopped );

			g_curl.m_slist_free_all( headers );
			g_curl.m_easy_cleanup( handle );

			return response;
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
