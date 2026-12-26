#include "livesplit_os.h"

#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>

#include <process.h>
#include <stdio.h>
#include <string.h>

static HANDLE g_thread;

// the first IPv4 address for host:port; LiveSplit's server listens on IPv4.
static int resolve( const char* host, int32_t port, int passive, struct sockaddr_in* address ) {
	struct addrinfo  hints;
	struct addrinfo* found = NULL;
	char             service[ 16 ];

	// an IPv4 TCP address; passive is one to listen on.
	memset( &hints, 0, sizeof( hints ) );
	hints.ai_family   = AF_INET;
	hints.ai_socktype = SOCK_STREAM;
	hints.ai_flags    = passive ? AI_PASSIVE : 0;
	snprintf( service, sizeof( service ), "%d", (int)port );
	if( getaddrinfo( host && host[ 0 ] ? host : NULL, service, &hints, &found ) != 0 || !found )
		return 0;

	// the first address is enough.
	memcpy( address, found->ai_addr, sizeof( *address ) );
	freeaddrinfo( found );
	return 1;
}

static int set_non_blocking( SOCKET socket ) {
	u_long on = 1;
	return ioctlsocket( socket, FIONBIO, &on ) == 0;
}

// waits until the socket can be written or read; 0 on timeout or error.
static int wait_for( SOCKET socket, int write, int32_t timeout_ms ) {
	fd_set         set;
	fd_set         errors;
	struct timeval timeout;

	// the socket is watched for readiness and for errors.
	FD_ZERO( &set );
	FD_ZERO( &errors );
	FD_SET( socket, &set );
	FD_SET( socket, &errors );
	timeout.tv_sec  = timeout_ms / 1000;
	timeout.tv_usec = ( timeout_ms % 1000 ) * 1000;

	// the set goes in as the read or the write set.
	fd_set* readable = write ? NULL : &set;
	fd_set* writable = write ? &set : NULL;

	if( select( 0, readable, writable, &errors, &timeout ) <= 0 )
		return 0;

	return !FD_ISSET( socket, &errors );
}

int livesplit_os_startup( void ) {
	WSADATA data;
	return WSAStartup( MAKEWORD( 2, 2 ), &data ) == 0;
}

void livesplit_os_cleanup( void ) {
	WSACleanup( );
}

// 1 once connected; a connect under way is waited for, up to timeout_ms.
static int connect_within( SOCKET connection, const struct sockaddr_in* address, int32_t timeout_ms ) {
	if( connect( connection, (const struct sockaddr*)address, sizeof( *address ) ) == 0 )
		return 1;

	return WSAGetLastError( ) == WSAEWOULDBLOCK && wait_for( connection, 1, timeout_ms );
}

livesplit_socket_t livesplit_os_connect( const char* host, int32_t port, int32_t timeout_ms ) {
	struct sockaddr_in address;
	SOCKET             connection;
	BOOL               no_delay = TRUE;

	if( !resolve( host, port, 0, &address ) )
		return LIVESPLIT_NO_SOCKET;

	connection = socket( AF_INET, SOCK_STREAM, IPPROTO_TCP );
	if( connection == INVALID_SOCKET )
		return LIVESPLIT_NO_SOCKET;

	// non-blocking, so a host that doesn't answer costs timeout_ms at most.
	if( !set_non_blocking( connection ) || !connect_within( connection, &address, timeout_ms ) ) {
		closesocket( connection );
		return LIVESPLIT_NO_SOCKET;
	}

	// each command is one small write; send it now.
	setsockopt( connection, IPPROTO_TCP, TCP_NODELAY, (const char*)&no_delay, sizeof( no_delay ) );
	return (livesplit_socket_t)connection;
}

livesplit_socket_t livesplit_os_listen( const char* host, int32_t port ) {
	struct sockaddr_in address;
	SOCKET             listener;
	BOOL               exclusive = TRUE;

	// the address to listen on.
	if( !resolve( host, port, 1, &address ) )
		return LIVESPLIT_NO_SOCKET;

	listener = socket( AF_INET, SOCK_STREAM, IPPROTO_TCP );
	if( listener == INVALID_SOCKET )
		return LIVESPLIT_NO_SOCKET;

	// no other program may take the port over.
	setsockopt( listener, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, (const char*)&exclusive, sizeof( exclusive ) );
	if( bind( listener, (const struct sockaddr*)&address, sizeof( address ) ) != 0 || listen( listener, 4 ) != 0 ||
	    !set_non_blocking( listener ) ) {
		closesocket( listener );
		return LIVESPLIT_NO_SOCKET;
	}
	return (livesplit_socket_t)listener;
}

int32_t livesplit_os_bound_port( livesplit_socket_t listener ) {
	struct sockaddr_in address;
	int                size = sizeof( address );

	if( getsockname( (SOCKET)listener, (struct sockaddr*)&address, &size ) != 0 )
		return 0;

	return ntohs( address.sin_port );
}

livesplit_socket_t livesplit_os_accept( livesplit_socket_t listener ) {
	BOOL         no_delay   = TRUE;
	const SOCKET connection = accept( (SOCKET)listener, NULL, NULL );

	// nobody waiting.
	if( connection == INVALID_SOCKET )
		return LIVESPLIT_NO_SOCKET;

	// as the listener, it never blocks.
	if( !set_non_blocking( connection ) ) {
		closesocket( connection );
		return LIVESPLIT_NO_SOCKET;
	}
	setsockopt( connection, IPPROTO_TCP, TCP_NODELAY, (const char*)&no_delay, sizeof( no_delay ) );
	return (livesplit_socket_t)connection;
}

int livesplit_os_send( livesplit_socket_t socket, const void* data, size_t size, int32_t timeout_ms ) {
	const char* bytes = (const char*)data;

	// until every byte is out, waiting when the socket is full.
	while( size > 0 ) {
		const int sent = send( (SOCKET)socket, bytes, (int)size, 0 );
		if( sent > 0 ) {
			// some went out: on with the rest.
			bytes += sent;
			size -= (size_t)sent;
		}
		else if( sent == SOCKET_ERROR && WSAGetLastError( ) == WSAEWOULDBLOCK ) {
			// full: wait for room.
			if( !wait_for( (SOCKET)socket, 1, timeout_ms ) )
				return 0;
		}
		else
			return 0;
	}
	return 1;
}

int32_t livesplit_os_receive( livesplit_socket_t socket, void* buffer, size_t size ) {
	const int received = recv( (SOCKET)socket, (char*)buffer, (int)size, 0 );

	// 0 means nothing yet, -1 that the connection is gone.
	if( received > 0 )
		return received;

	if( received == SOCKET_ERROR && WSAGetLastError( ) == WSAEWOULDBLOCK )
		return 0;

	return -1;
}

void livesplit_os_close( livesplit_socket_t socket ) {
	if( socket != LIVESPLIT_NO_SOCKET )
		closesocket( (SOCKET)socket );
}

typedef struct thread_start_t {
	livesplit_thread_fn_t m_function;
	void*                 m_context;
} thread_start_t;

static thread_start_t g_start;

static unsigned __stdcall run_thread( void* context ) {
	(void)context;
	g_start.m_function( g_start.m_context );
	return 0;
}

int livesplit_os_thread_start( livesplit_thread_fn_t function, void* context ) {
	g_start.m_function = function;
	g_start.m_context  = context;
	g_thread           = (HANDLE)_beginthreadex( NULL, 0, run_thread, NULL, 0, NULL );
	return g_thread != NULL;
}

void livesplit_os_thread_join( void ) {
	if( !g_thread )
		return;

	WaitForSingleObject( g_thread, INFINITE );
	CloseHandle( g_thread );
	g_thread = NULL;
}

void livesplit_os_sleep( int32_t milliseconds ) {
	Sleep( (DWORD)milliseconds );
}

int32_t livesplit_os_load( volatile int32_t* value ) {
	return (int32_t)InterlockedCompareExchange( (volatile LONG*)value, 0, 0 );
}

void livesplit_os_store( volatile int32_t* value, int32_t to ) {
	InterlockedExchange( (volatile LONG*)value, (LONG)to );
}

int livesplit_os_default_one( void ) {
	return 0;
}
