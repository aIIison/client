#pragma once

// the bridge's own thread: it owns every socket, connects to LiveSplit (or
// waits for LiveSplit One), reconnects quietly and turns the run's events
// into commands. The game thread only queues small fixed records and stores
// the live time; it never waits on the network, a lock or the thread.

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define LIVESPLIT_MAX_HOST 64

// what the settings say; the game thread queues a copy when they change.
typedef struct livesplit_config_t {
	int32_t m_enabled;
	int32_t m_one;   // serve LiveSplit One instead of connecting to LiveSplit
	int32_t m_port;  // LiveSplit's port, or the one LiveSplit One connects to
	char    m_host[ LIVESPLIT_MAX_HOST ];
} livesplit_config_t;

// the connection, as the game thread shows it.
#define LIVESPLIT_STATE_OFF       0  // switched off in the settings
#define LIVESPLIT_STATE_WAITING   1  // not connected; retrying quietly
#define LIVESPLIT_STATE_CONNECTED 2

// a line for the log; called from the bridge's thread.
typedef void ( *livesplit_log_fn_t )( void* context, const char* text );

// starts the thread with this configuration; 0 when it couldn't.
int  livesplit_bridge_start( const livesplit_config_t* config, livesplit_log_fn_t log, void* context );
void livesplit_bridge_stop( void );

// game thread: queue a record. 0 when the queue is full (the bridge is
// stuck), and the record is dropped.
int livesplit_bridge_configure( const livesplit_config_t* config );
int livesplit_bridge_run_start( float interval_per_tick );
int livesplit_bridge_split( int32_t ticks );
int livesplit_bridge_reset( void );

// the run's end at ticks; with final_split the bridge also splits, which ends
// LiveSplit's run (a fullgame run's last split already came as a split).
int livesplit_bridge_finish( int32_t ticks, float interval_per_tick, int final_split );

// game thread, every frame of a run: the live time, sent a few times a second.
void livesplit_bridge_set_time( int32_t ticks );

// a LIVESPLIT_STATE_* value; any thread.
int32_t livesplit_bridge_state( void );

#ifdef __cplusplus
}
#endif
