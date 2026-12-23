#define _GNU_SOURCE

#include "livesplit_os.h"

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <pthread.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

#include <stdio.h>
#include <string.h>

static pthread_t g_thread;
static int       g_thread_started;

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

static int set_non_blocking( int socket ) {
	const int flags = fcntl( socket, F_GETFL, 0 );
	return flags != -1 && fcntl( socket, F_SETFL, flags | O_NONBLOCK ) == 0;
}

// waits until the socket can be written or read; 0 on timeout or error.
static int wait_for( int socket, int write, int32_t timeout_ms ) {
	struct pollfd poller;

	poller.fd      = socket;
	poller.events  = write ? POLLOUT : POLLIN;
	poller.revents = 0;
	if( poll( &poller, 1, timeout_ms ) <= 0 )
		return 0;

	return ( poller.revents & ( POLLERR | POLLNVAL ) ) == 0;
}

int livesplit_os_startup( void ) {
	return 1;
}

void livesplit_os_cleanup( void ) {
}

// 1 once connected; a connect under way is waited for, up to timeout_ms.
static int connect_within( int connection, const struct sockaddr_in* address, int32_t timeout_ms ) {
	int       error      = 0;
	socklen_t error_size = sizeof( error );

	if( connect( connection, (const struct sockaddr*)address, sizeof( *address ) ) == 0 )
		return 1;

	if( errno != EINPROGRESS || !wait_for( connection, 1, timeout_ms ) )
		return 0;

	// writable: the socket's own error says how it ended.
	return getsockopt( connection, SOL_SOCKET, SO_ERROR, &error, &error_size ) == 0 && error == 0;
}

livesplit_socket_t livesplit_os_connect( const char* host, int32_t port, int32_t timeout_ms ) {
	struct sockaddr_in address;
	int                connection;
	int                no_delay = 1;

	if( !resolve( host, port, 0, &address ) )
		return LIVESPLIT_NO_SOCKET;
	connection = socket( AF_INET, SOCK_STREAM | SOCK_CLOEXEC, IPPROTO_TCP );
	if( connection < 0 )
		return LIVESPLIT_NO_SOCKET;

	// non-blocking, so a host that doesn't answer costs timeout_ms at most.
	if( !set_non_blocking( connection ) || !connect_within( connection, &address, timeout_ms ) ) {
		close( connection );
		return LIVESPLIT_NO_SOCKET;
	}

	// each command is one small write; send it now.
	setsockopt( connection, IPPROTO_TCP, TCP_NODELAY, &no_delay, sizeof( no_delay ) );
	return (livesplit_socket_t)connection;
}

livesplit_socket_t livesplit_os_listen( const char* host, int32_t port ) {
	struct sockaddr_in address;
	int                listener;
	int                reuse = 1;

	// the address to listen on.
	if( !resolve( host, port, 1, &address ) )
		return LIVESPLIT_NO_SOCKET;
	listener = socket( AF_INET, SOCK_STREAM | SOCK_CLOEXEC, IPPROTO_TCP );
	if( listener < 0 )
		return LIVESPLIT_NO_SOCKET;

	// a restarted game can listen again at once instead of waiting out TIME_WAIT.
	setsockopt( listener, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof( reuse ) );
	const int listening = bind( listener, (const struct sockaddr*)&address, sizeof( address ) ) == 0 &&
	                      listen( listener, 4 ) == 0;

	if( !listening || !set_non_blocking( listener ) ) {
		close( listener );
		return LIVESPLIT_NO_SOCKET;
	}
	return (livesplit_socket_t)listener;
}

int32_t livesplit_os_bound_port( livesplit_socket_t listener ) {
	struct sockaddr_in address;
	socklen_t          size = sizeof( address );

	if( getsockname( (int)listener, (struct sockaddr*)&address, &size ) != 0 )
		return 0;
	return ntohs( address.sin_port );
}

livesplit_socket_t livesplit_os_accept( livesplit_socket_t listener ) {
	int       no_delay   = 1;
	const int connection = accept4( (int)listener, NULL, NULL, SOCK_NONBLOCK | SOCK_CLOEXEC );

	if( connection < 0 )
		return LIVESPLIT_NO_SOCKET;
	setsockopt( connection, IPPROTO_TCP, TCP_NODELAY, &no_delay, sizeof( no_delay ) );
	return (livesplit_socket_t)connection;
}

int livesplit_os_send( livesplit_socket_t socket, const void* data, size_t size, int32_t timeout_ms ) {
	const char* bytes = (const char*)data;

	// until every byte is out, waiting when the socket is full.
	while( size > 0 ) {
		// MSG_NOSIGNAL: a closed peer is an error here, never a SIGPIPE that ends the game.
		const ssize_t sent = send( (int)socket, bytes, size, MSG_NOSIGNAL );
		if( sent > 0 ) {
			// some went out: on with the rest.
			bytes += sent;
			size -= (size_t)sent;
		}
		else if( sent < 0 && ( errno == EAGAIN || errno == EWOULDBLOCK ) ) {
			if( !wait_for( (int)socket, 1, timeout_ms ) )
				return 0;
		}
		else if( sent < 0 && errno == EINTR ) {
			continue;
		}
		else {
			return 0;
		}
	}
	return 1;
}

int32_t livesplit_os_receive( livesplit_socket_t socket, void* buffer, size_t size ) {
	const ssize_t received = recv( (int)socket, buffer, size, MSG_DONTWAIT );

	// 0 means nothing yet, -1 that the connection is gone.
	if( received > 0 )
		return (int32_t)received;
	const int later = errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR;

	if( received < 0 && later )
		return 0;
	return -1;
}

void livesplit_os_close( livesplit_socket_t socket ) {
	if( socket != LIVESPLIT_NO_SOCKET )
		close( (int)socket );
}

typedef struct thread_start_t {
	livesplit_thread_fn_t m_function;
	void*                 m_context;
} thread_start_t;

static thread_start_t g_start;

static void* run_thread( void* context ) {
	(void)context;
	g_start.m_function( g_start.m_context );
	return NULL;
}

int livesplit_os_thread_start( livesplit_thread_fn_t function, void* context ) {
	g_start.m_function = function;
	g_start.m_context  = context;
	g_thread_started   = pthread_create( &g_thread, NULL, run_thread, NULL ) == 0;
	return g_thread_started;
}

void livesplit_os_thread_join( void ) {
	if( !g_thread_started )
		return;
	pthread_join( g_thread, NULL );
	g_thread_started = 0;
}

void livesplit_os_sleep( int32_t milliseconds ) {
	struct timespec wait;
	wait.tv_sec  = milliseconds / 1000;
	wait.tv_nsec = (long)( milliseconds % 1000 ) * 1000000L;

	// a signal cuts the sleep short: sleep the rest.
	while( nanosleep( &wait, &wait ) != 0 && errno == EINTR ) {
	}
}

int32_t livesplit_os_load( volatile int32_t* value ) {
	return __atomic_load_n( value, __ATOMIC_SEQ_CST );
}

void livesplit_os_store( volatile int32_t* value, int32_t to ) {
	__atomic_store_n( value, to, __ATOMIC_SEQ_CST );
}

int livesplit_os_default_one( void ) {
	return 1;
}
