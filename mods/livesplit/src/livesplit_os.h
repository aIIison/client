#pragma once

// what the LiveSplit bridge needs from the OS: TCP sockets, one thread, a
// sleep and two atomics. livesplit_os_windows.c and livesplit_os_linux.c
// implement it; the build picks one, so no other file needs the platform.
// Every socket call here is non-blocking or bounded, and is only ever made
// on the bridge's own thread (the tests make their own).

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// a socket; LIVESPLIT_NO_SOCKET when there is none.
typedef intptr_t livesplit_socket_t;
#define LIVESPLIT_NO_SOCKET ( (livesplit_socket_t)( -1 ) )

// once per process before any socket call, and once after the last; 0 when
// sockets can't be used.
int  livesplit_os_startup( void );
void livesplit_os_cleanup( void );

// connect to host:port within timeout_ms; LIVESPLIT_NO_SOCKET on failure.
livesplit_socket_t livesplit_os_connect( const char* host, int32_t port, int32_t timeout_ms );

// listen on host:port (port 0 picks a free one); LIVESPLIT_NO_SOCKET on failure.
livesplit_socket_t livesplit_os_listen( const char* host, int32_t port );

// the port a listening socket is bound to; 0 when unknown.
int32_t livesplit_os_bound_port( livesplit_socket_t listener );

// a waiting connection, or LIVESPLIT_NO_SOCKET when none is waiting; never waits.
livesplit_socket_t livesplit_os_accept( livesplit_socket_t listener );

// send all of data; 0 when the connection is gone. Waits at most timeout_ms
// for room in the socket's buffer.
int livesplit_os_send( livesplit_socket_t socket, const void* data, size_t size, int32_t timeout_ms );

// bytes that already arrived: the count, 0 when nothing is waiting, -1 when
// the connection is closed or broken. Never waits.
int32_t livesplit_os_receive( livesplit_socket_t socket, void* buffer, size_t size );

void livesplit_os_close( livesplit_socket_t socket );

// the bridge's thread. 0 when it couldn't start.
typedef void ( *livesplit_thread_fn_t )( void* context );
int  livesplit_os_thread_start( livesplit_thread_fn_t function, void* context );
void livesplit_os_thread_join( void );

void livesplit_os_sleep( int32_t milliseconds );

// sequentially consistent loads and stores shared by the game thread and the bridge's.
int32_t livesplit_os_load( volatile int32_t* value );
void    livesplit_os_store( volatile int32_t* value, int32_t to );

// whether this OS talks to LiveSplit One by default: LiveSplit itself is a
// Windows program, so Linux defaults to LiveSplit One.
int livesplit_os_default_one( void );

#ifdef __cplusplus
}
#endif
