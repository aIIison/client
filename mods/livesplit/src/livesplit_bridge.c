#include "livesplit_bridge.h"

#include "livesplit_os.h"
#include "livesplit_protocol.h"

#include <stdio.h>
#include <string.h>

// the bridge's thread wakes this often to drain the queue and read sockets;
// times don't depend on it, since every command carries the client's ticks.
#define STEP_MS            10
#define RETRY_MS           2000  // between quiet connect (or listen) attempts
#define GAME_TIME_MS       100   // between live game time updates
#define CONNECT_TIMEOUT_MS 500
#define SEND_TIMEOUT_MS    500
#define HANDSHAKE_MS       3000  // for LiveSplit One's upgrade request
#define QUEUE_SIZE         64    // records; a power of two

// what the game thread queues.
#define RECORD_CONFIG 0
#define RECORD_START  1
#define RECORD_SPLIT  2
#define RECORD_RESET  3
#define RECORD_FINISH 4

typedef struct record_t {
	int32_t            m_type;
	int32_t            m_ticks;
	float              m_interval;
	int32_t            m_final_split;
	livesplit_config_t m_config;  // RECORD_CONFIG only
} record_t;

// one producer (the game thread) and one consumer (the bridge's thread), so
// the two indices are all the synchronisation the queue needs.
static record_t         g_queue[ QUEUE_SIZE ];
static volatile int32_t g_head;  // written by the game thread
static volatile int32_t g_tail;  // written by the bridge's thread
static volatile int32_t g_stop;
static volatile int32_t g_state;
static volatile int32_t g_live_ticks;

static livesplit_log_fn_t g_log;
static void*              g_log_context;
static int                g_started;

// everything below is the bridge's thread's own.
typedef struct worker_t {
	livesplit_config_t m_config;
	livesplit_socket_t m_listener;  // LiveSplit One: where it connects to us
	livesplit_socket_t m_socket;    // the connection
	int                m_upgraded;  // LiveSplit One: the WebSocket handshake is done
	char               m_request[ 2048 ];
	size_t             m_request_length;
	uint8_t            m_frames[ 1024 ];  // LiveSplit One's answers, read and dropped
	size_t             m_frames_length;
	int32_t            m_retry_ms;
	int32_t            m_handshake_ms;
	int32_t            m_game_time_ms;
	int                m_listen_reported;  // said once that listening failed

	// the run as LiveSplit should see it.
	int     m_running;
	float   m_interval;
	int32_t m_sent_ticks;
} worker_t;

static worker_t g_worker;

static void say( const char* text ) {
	if( g_log )
		g_log( g_log_context, text );
}

static int push( const record_t* record ) {
	const uint32_t head = (uint32_t)g_head;

	// is the queue full?
	if( head - (uint32_t)livesplit_os_load( &g_tail ) >= QUEUE_SIZE )
		return 0;

	// write the record before publishing the new head.
	g_queue[ head % QUEUE_SIZE ] = *record;
	livesplit_os_store( &g_head, (int32_t)( head + 1u ) );
	return 1;
}

static int pop( record_t* record ) {
	const uint32_t tail = (uint32_t)g_tail;

	// is the queue empty?
	if( tail == (uint32_t)livesplit_os_load( &g_head ) )
		return 0;

	*record = g_queue[ tail % QUEUE_SIZE ];
	livesplit_os_store( &g_tail, (int32_t)( tail + 1u ) );
	return 1;
}

static int connected( const worker_t* worker ) {
	return worker->m_socket != LIVESPLIT_NO_SOCKET && ( !worker->m_config.m_one || worker->m_upgraded );
}

// drops the connection; LiveSplit is retried (or LiveSplit One awaited) quietly.
static void disconnect( worker_t* worker, const char* reason ) {
	livesplit_os_close( worker->m_socket );
	worker->m_socket         = LIVESPLIT_NO_SOCKET;
	worker->m_upgraded       = 0;
	worker->m_request_length = 0;
	worker->m_frames_length  = 0;
	worker->m_retry_ms       = RETRY_MS;
	livesplit_os_store( &g_state, worker->m_config.m_enabled ? LIVESPLIT_STATE_WAITING : LIVESPLIT_STATE_OFF );
	if( reason )
		say( reason );
}

static void close_all( worker_t* worker ) {
	disconnect( worker, NULL );
	livesplit_os_close( worker->m_listener );
	worker->m_listener = LIVESPLIT_NO_SOCKET;
	worker->m_retry_ms = 0;
}

static int send_bytes( worker_t* worker, const void* data, size_t size ) {
	if( size == 0 || !livesplit_os_send( worker->m_socket, data, size, SEND_TIMEOUT_MS ) ) {
		disconnect( worker, worker->m_config.m_one ? "lost LiveSplit One; waiting for it to connect again"
		                                           : "lost the connection to LiveSplit; reconnecting quietly" );
		return 0;
	}
	return 1;
}

static int send_command( worker_t* worker, livesplit_command_t command, int32_t ticks ) {
	char    message[ 128 ];
	uint8_t frame[ 160 ];
	size_t  length;

	// nothing to send into.
	if( !connected( worker ) )
		return 0;

	// TCP takes the text as it is, LiveSplit One in a WebSocket frame.
	length = livesplit_message( worker->m_config.m_one ? LIVESPLIT_ONE : LIVESPLIT_SERVER, command, ticks,
	                            worker->m_interval, message, sizeof( message ) );
	if( !worker->m_config.m_one )
		return send_bytes( worker, message, length );

	return send_bytes( worker, frame,
	                   livesplit_ws_frame( LIVESPLIT_WS_TEXT, message, length, frame, sizeof( frame ) ) );
}

// a fresh run in LiveSplit at the given time: reset whatever it showed, start,
// and let the client's ticks drive game time, so loads and pauses never count.
static void begin_run( worker_t* worker, int32_t ticks ) {
	worker->m_sent_ticks   = ticks;
	worker->m_game_time_ms = GAME_TIME_MS;

	// each command only once the one before it went out.
	const int started = send_command( worker, LIVESPLIT_RESET, 0 ) && send_command( worker, LIVESPLIT_START, 0 );

	if( started && send_command( worker, LIVESPLIT_INIT_GAME_TIME, 0 ) &&
	    send_command( worker, LIVESPLIT_PAUSE_GAME_TIME, 0 ) )
		send_command( worker, LIVESPLIT_SET_GAME_TIME, ticks );
}

static void on_connected( worker_t* worker ) {
	char line[ 160 ];

	livesplit_os_store( &g_state, LIVESPLIT_STATE_CONNECTED );

	// say who is connected, and where.
	if( worker->m_config.m_one )
		snprintf( line, sizeof( line ), "LiveSplit One connected on port %d", (int)worker->m_config.m_port );
	else
		snprintf( line, sizeof( line ), "connected to LiveSplit at %s:%d", worker->m_config.m_host,
		          (int)worker->m_config.m_port );
	say( line );

	// joined mid-run: start it there; the splits already done aren't replayed.
	if( worker->m_running )
		begin_run( worker, livesplit_os_load( &g_live_ticks ) );
}

static void handle( worker_t* worker, const record_t* record ) {
	// what the game thread queued, one record.
	switch( record->m_type ) {
	case RECORD_CONFIG:
		// the same settings again change nothing; new ones reconnect.
		if( memcmp( &worker->m_config, &record->m_config, sizeof( livesplit_config_t ) ) == 0 )
			return;

		close_all( worker );
		worker->m_config          = record->m_config;
		worker->m_listen_reported = 0;
		livesplit_os_store( &g_state, worker->m_config.m_enabled ? LIVESPLIT_STATE_WAITING : LIVESPLIT_STATE_OFF );
		return;
	case RECORD_START:
		// a new run, at zero.
		worker->m_running  = 1;
		worker->m_interval = record->m_interval;
		begin_run( worker, 0 );
		return;
	case RECORD_SPLIT:
		if( !worker->m_running )
			return;

		// the exact time first, so the split lands on it.
		worker->m_sent_ticks = record->m_ticks;
		if( send_command( worker, LIVESPLIT_SET_GAME_TIME, record->m_ticks ) )
			send_command( worker, LIVESPLIT_SPLIT, 0 );
		return;
	case RECORD_RESET:
		// only a run LiveSplit was told of needs the reset.
		if( worker->m_running )
			send_command( worker, LIVESPLIT_RESET, 0 );
		worker->m_running = 0;
		return;
	case RECORD_FINISH:
		if( !worker->m_running )
			return;

		// the run is over: the exact time, then the last split.
		worker->m_running    = 0;
		worker->m_interval   = record->m_interval;
		worker->m_sent_ticks = record->m_ticks;
		if( send_command( worker, LIVESPLIT_SET_GAME_TIME, record->m_ticks ) && record->m_final_split )
			send_command( worker, LIVESPLIT_SPLIT, 0 );
		return;
	default:
		return;
	}
}

// LiveSplit's server answers none of the commands the bridge sends; reading
// only tells whether it is still there.
static void poll_server( worker_t* worker ) {
	char buffer[ 256 ];

	// not connected: try again when the wait is over.
	if( worker->m_socket == LIVESPLIT_NO_SOCKET ) {
		// wait between quiet attempts.
		if( worker->m_retry_ms > 0 )
			return;

		worker->m_socket = livesplit_os_connect( worker->m_config.m_host, worker->m_config.m_port, CONNECT_TIMEOUT_MS );
		if( worker->m_socket == LIVESPLIT_NO_SOCKET )
			worker->m_retry_ms = RETRY_MS;
		else
			on_connected( worker );
		return;
	}

	// read and drop whatever is there.
	while( worker->m_socket != LIVESPLIT_NO_SOCKET ) {
		const int32_t received = livesplit_os_receive( worker->m_socket, buffer, sizeof( buffer ) );
		if( received == 0 )
			return;

		if( received < 0 )
			disconnect( worker, "LiveSplit closed the connection; reconnecting quietly" );
	}
}

// opens the port LiveSplit One connects to, saying how that went (a failure only once).
static void listen_for_one( worker_t* worker ) {
	// the line is said below.
	char line[ 160 ];

	worker->m_listener = livesplit_os_listen( worker->m_config.m_host, worker->m_config.m_port );
	worker->m_retry_ms = RETRY_MS;

	// the line for how it went.
	if( worker->m_listener != LIVESPLIT_NO_SOCKET )
		snprintf( line, sizeof( line ), "waiting for LiveSplit One at ws://%s:%d", worker->m_config.m_host,
		          (int)worker->m_config.m_port );
	else
		snprintf( line, sizeof( line ),
		          "can't listen on %s:%d for LiveSplit One (is the port in use?); retrying quietly",
		          worker->m_config.m_host, (int)worker->m_config.m_port );

	if( worker->m_listener != LIVESPLIT_NO_SOCKET || !worker->m_listen_reported )
		say( line );

	// so the next failure stays quiet.
	worker->m_listen_reported = worker->m_listener == LIVESPLIT_NO_SOCKET;
}

// a new connection replaces the old one: LiveSplit One reconnects after a reload.
static void accept_one( worker_t* worker ) {
	const livesplit_socket_t incoming = livesplit_os_accept( worker->m_listener );

	if( incoming == LIVESPLIT_NO_SOCKET )
		return;

	disconnect( worker, NULL );
	worker->m_socket       = incoming;
	worker->m_handshake_ms = HANDSHAKE_MS;
}

// a new connection: collect its upgrade request, then answer the handshake.
static void shake_hands( worker_t* worker ) {
	const int32_t received = livesplit_os_receive( worker->m_socket, worker->m_request + worker->m_request_length,
	                                               sizeof( worker->m_request ) - 1 - worker->m_request_length );
	const char*   key      = NULL;
	size_t        key_length;
	char          answer[ 256 ];

	// gone, or too slow.
	if( received < 0 || worker->m_handshake_ms <= 0 ) {
		disconnect( worker, NULL );
		return;
	}

	worker->m_request_length += (size_t)received;

	// wait for the whole head.
	if( !livesplit_ws_request_length( worker->m_request, worker->m_request_length ) ) {
		if( worker->m_request_length == sizeof( worker->m_request ) - 1 )
			disconnect( worker, NULL );

		return;
	}

	// answer with the accept value.
	key_length = livesplit_ws_request_key( worker->m_request, worker->m_request_length, &key );

	if( key_length == 0 ) {
		disconnect( worker, NULL );
		return;
	}

	if( !send_bytes( worker, answer, livesplit_ws_handshake( key, key_length, answer, sizeof( answer ) ) ) )
		return;

	worker->m_upgraded = 1;
	on_connected( worker );
}

// pings are answered, a close ends the connection, its answers to our commands
// are dropped. 0 once the connection is gone.
static int handle_frame( worker_t* worker, int32_t opcode, const uint8_t* payload, size_t payload_length,
                         size_t capacity ) {
	uint8_t answer[ 160 ];

	// a close is answered with a close.
	if( opcode == LIVESPLIT_WS_CLOSE ) {
		// a failed answer already dropped the connection and said so.
		if( send_bytes( worker, answer, livesplit_ws_frame( LIVESPLIT_WS_CLOSE, NULL, 0, answer, sizeof( answer ) ) ) )
			disconnect( worker, "LiveSplit One disconnected; waiting for it to connect again" );

		return 0;
	}

	// anything else is dropped.
	if( opcode != LIVESPLIT_WS_PING || payload_length > capacity )
		return 1;

	return send_bytes( worker, answer,
	                   livesplit_ws_frame( LIVESPLIT_WS_PONG, payload, payload_length, answer, sizeof( answer ) ) );
}

// every whole frame in the buffer; 0 once the connection is gone.
static int handle_frames( worker_t* worker ) {
	// as many as have arrived whole.
	for( ;; ) {
		int32_t      opcode = 0;
		uint8_t      payload[ 125 ];
		size_t       payload_length = 0;
		const size_t used = livesplit_ws_read_frame( worker->m_frames, worker->m_frames_length, &opcode, payload,
		                                             sizeof( payload ), &payload_length );

		if( used == (size_t)-1 ) {
			disconnect( worker, "LiveSplit One sent something that isn't WebSocket; waiting for it to connect again" );
			return 0;
		}

		// the rest hasn't arrived yet.
		if( used == 0 )
			return 1;

		// the frame leaves the buffer before it is acted on.
		memmove( worker->m_frames, worker->m_frames + used, worker->m_frames_length - used );
		worker->m_frames_length -= used;

		if( !handle_frame( worker, opcode, payload, payload_length, sizeof( payload ) ) )
			return 0;
	}
}

// read until nothing more has come.
static void read_frames( worker_t* worker ) {
	for( ;; ) {
		const int32_t received = livesplit_os_receive( worker->m_socket, worker->m_frames + worker->m_frames_length,
		                                               sizeof( worker->m_frames ) - worker->m_frames_length );

		if( received < 0 ) {
			disconnect( worker, "LiveSplit One disconnected; waiting for it to connect again" );
			return;
		}

		worker->m_frames_length += (size_t)received;

		// act on what came in.
		if( !handle_frames( worker ) )
			return;

		// a frame larger than the buffer is nothing LiveSplit One sends.
		if( worker->m_frames_length == sizeof( worker->m_frames ) ) {
			disconnect( worker, "LiveSplit One sent a message too large to read; waiting for it to connect again" );
			return;
		}

		// nothing more for now.
		if( received == 0 )
			return;
	}
}

// listen, accept, shake hands, then read its frames.
static void poll_one( worker_t* worker ) {
	if( worker->m_listener == LIVESPLIT_NO_SOCKET ) {
		if( worker->m_retry_ms > 0 )
			return;

		listen_for_one( worker );

		if( worker->m_listener == LIVESPLIT_NO_SOCKET )
			return;
	}

	// then whatever connects.
	accept_one( worker );

	if( worker->m_socket == LIVESPLIT_NO_SOCKET )
		return;

	// the handshake first, then frames.
	if( !worker->m_upgraded )
		shake_hands( worker );
	else
		read_frames( worker );
}

static void run( void* context ) {
	worker_t* worker = (worker_t*)context;
	record_t  record;

	// take what the game queued, then look after the connection.
	while( !livesplit_os_load( &g_stop ) ) {
		while( pop( &record ) )
			handle( worker, &record );

		// then the protocol's side of the connection.
		if( worker->m_config.m_enabled ) {
			if( worker->m_config.m_one )
				poll_one( worker );
			else
				poll_server( worker );
		}

		// the live time while a run goes, when it moved.
		worker->m_game_time_ms -= STEP_MS;
		if( worker->m_running && connected( worker ) && worker->m_game_time_ms <= 0 ) {
			const int32_t ticks    = livesplit_os_load( &g_live_ticks );
			worker->m_game_time_ms = GAME_TIME_MS;
			if( ticks != worker->m_sent_ticks ) {
				worker->m_sent_ticks = ticks;
				send_command( worker, LIVESPLIT_SET_GAME_TIME, ticks );
			}
		}

		// count the waits down and sleep.
		worker->m_retry_ms -= STEP_MS;
		worker->m_handshake_ms -= STEP_MS;
		livesplit_os_sleep( STEP_MS );
	}
	close_all( worker );
}

int livesplit_bridge_start( const livesplit_config_t* config, livesplit_log_fn_t log, void* context ) {
	// once, with a config, and with sockets up.
	if( g_started || !config || !livesplit_os_startup( ) )
		return 0;

	// a fresh queue and worker before the thread exists.
	g_log         = log;
	g_log_context = context;
	g_head        = 0;
	g_tail        = 0;
	g_stop        = 0;
	g_live_ticks  = 0;
	memset( &g_worker, 0, sizeof( g_worker ) );
	g_worker.m_config   = *config;
	g_worker.m_listener = LIVESPLIT_NO_SOCKET;
	g_worker.m_socket   = LIVESPLIT_NO_SOCKET;
	g_state             = config->m_enabled ? LIVESPLIT_STATE_WAITING : LIVESPLIT_STATE_OFF;

	// the worker owns the sockets from here.
	if( !livesplit_os_thread_start( run, &g_worker ) ) {
		livesplit_os_cleanup( );
		return 0;
	}
	g_started = 1;
	return 1;
}

void livesplit_bridge_stop( void ) {
	if( !g_started )
		return;

	// stop the thread, then put everything back.
	livesplit_os_store( &g_stop, 1 );
	livesplit_os_thread_join( );
	livesplit_os_cleanup( );
	g_started = 0;
	g_log     = NULL;
	g_state   = LIVESPLIT_STATE_OFF;
}

int livesplit_bridge_configure( const livesplit_config_t* config ) {
	record_t record;

	memset( &record, 0, sizeof( record ) );
	record.m_type   = RECORD_CONFIG;
	record.m_config = *config;
	return push( &record );
}

int livesplit_bridge_run_start( float interval_per_tick ) {
	record_t record;

	memset( &record, 0, sizeof( record ) );
	record.m_type     = RECORD_START;
	record.m_interval = interval_per_tick;
	livesplit_os_store( &g_live_ticks, 0 );
	return push( &record );
}

int livesplit_bridge_split( int32_t ticks ) {
	record_t record;

	memset( &record, 0, sizeof( record ) );
	record.m_type  = RECORD_SPLIT;
	record.m_ticks = ticks;
	return push( &record );
}

int livesplit_bridge_reset( void ) {
	record_t record;

	memset( &record, 0, sizeof( record ) );
	record.m_type = RECORD_RESET;
	return push( &record );
}

int livesplit_bridge_finish( int32_t ticks, float interval_per_tick, int final_split ) {
	record_t record;

	memset( &record, 0, sizeof( record ) );
	record.m_type        = RECORD_FINISH;
	record.m_ticks       = ticks;
	record.m_interval    = interval_per_tick;
	record.m_final_split = final_split;
	return push( &record );
}

void livesplit_bridge_set_time( int32_t ticks ) {
	livesplit_os_store( &g_live_ticks, ticks );
}

int32_t livesplit_bridge_state( void ) {
	return livesplit_os_load( &g_state );
}
