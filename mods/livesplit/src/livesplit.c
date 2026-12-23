// livesplit: the client's first-party LiveSplit bridge, a native mod on the public API only. it follows the timers
// and drives LiveSplit with game time from the client's ticks, so loads and pauses never count. it only reports
// times, so it is allowed in Run mode. this file runs on the game thread and only queues records
// (livesplit_bridge.c does the networking).

#include "p2sr_mod.h"

#include "livesplit_bridge.h"
#include "livesplit_os.h"

#include <stdio.h>
#include <string.h>

// LiveSplit Server's default port; LiveSplit One is pointed at the same one.
#define DEFAULT_PORT 16834

static const p2sr_api_t*  g_api;
static p2sr_mod_t*        g_mod;
static p2sr_setting_t     g_enabled_setting = P2SR_INVALID_SETTING;
static p2sr_setting_t     g_one_setting     = P2SR_INVALID_SETTING;
static p2sr_setting_t     g_host_setting    = P2SR_INVALID_SETTING;
static p2sr_setting_t     g_port_setting    = P2SR_INVALID_SETTING;
static p2sr_value_t       g_status_value;
static p2sr_value_t       g_connected_value;
static livesplit_config_t g_config;
static int32_t            g_shown_state;  // what the status shows; -1 to refresh
static int                g_running;      // a run of g_timer is going
static p2sr_timer_t       g_timer;

// the API's log may be called from any thread, so the bridge's thread uses it too.
static void log_line( void* context, const char* text ) {
	(void)context;
	g_api->log( g_mod, P2SR_LOG_INFO, text );
}

static void read_config( livesplit_config_t* config ) {
	const char* host = g_api->setting_text( g_mod, g_host_setting );

	// zeroed first: the bridge compares configs byte for byte.
	memset( config, 0, sizeof( *config ) );
	config->m_enabled = g_api->setting_toggle( g_mod, g_enabled_setting ) ? 1 : 0;
	config->m_one     = g_api->setting_toggle( g_mod, g_one_setting ) ? 1 : 0;
	config->m_port    = g_api->setting_integer( g_mod, g_port_setting );
	snprintf( config->m_host, sizeof( config->m_host ), "%s", host && host[ 0 ] ? host : "localhost" );
}

// the published value {{ livesplit.status }} (the main menu and HUD
// elements show it), {{ livesplit.connected }}, and the longer line on the
// Mods page and in p2sr_status. Only when the state changes.
static void show_state( int32_t state ) {
	// the short text shows in the menu and HUD, the line on the Mods page.
	const char* short_text;
	char        line[ 160 ];

	g_shown_state = state;

	// the two texts for the state.
	if( state == LIVESPLIT_STATE_CONNECTED ) {
		short_text = g_config.m_one ? "LiveSplit One connected" : "LiveSplit connected";
		if( g_config.m_one )
			snprintf( line, sizeof( line ), "LiveSplit One connected on port %d", (int)g_config.m_port );
		else
			snprintf( line, sizeof( line ), "connected to LiveSplit at %s:%d", g_config.m_host, (int)g_config.m_port );
	}
	else if( state == LIVESPLIT_STATE_WAITING ) {
		short_text = g_config.m_one ? "Waiting for LiveSplit One" : "LiveSplit not connected";
		if( g_config.m_one )
			snprintf( line, sizeof( line ), "waiting for LiveSplit One at ws://%s:%d", g_config.m_host,
			          (int)g_config.m_port );
		else
			snprintf( line, sizeof( line ), "LiveSplit not connected at %s:%d (start its TCP server); retrying quietly",
			          g_config.m_host, (int)g_config.m_port );
	}
	else {
		// switched off.
		short_text = "LiveSplit off";
		snprintf( line, sizeof( line ), "off in the settings" );
	}

	// publish both values and the status line.
	g_api->set_value_text( g_mod, g_status_value, short_text );
	g_api->set_value_toggle( g_mod, g_connected_value, state == LIVESPLIT_STATE_CONNECTED ? P2SR_TRUE : P2SR_FALSE );
	g_api->set_status( g_mod, line );
}

static void P2SR_CALL on_setting( void* context, uint32_t setting ) {
	(void)context;

	// is it one of ours?
	const int mode    = setting == g_enabled_setting || setting == g_one_setting;
	const int address = setting == g_host_setting || setting == g_port_setting;

	if( !mode && !address )
		return;

	// hand the new settings to the bridge and refresh the status.
	read_config( &g_config );
	if( !livesplit_bridge_configure( &g_config ) )
		g_api->log( g_mod, P2SR_LOG_WARNING, "the bridge is busy; the new settings apply at the next change" );
	g_shown_state = -1;
}

static float interval_per_tick( void ) {
	const p2sr_game_state_t* state = g_api->game_state( g_mod );
	return state && state->m_interval_per_tick > 0.0f ? state->m_interval_per_tick : 1.0f / 60.0f;
}

static void P2SR_CALL on_event( void* context, p2sr_event_t event, const void* payload ) {
	(void)context;

	switch( event ) {
	case P2SR_EVENT_FRAME: {
		// the per-frame path: two atomic stores and loads, nothing else.
		const int32_t state = livesplit_bridge_state( );
		if( g_running )
			livesplit_bridge_set_time( g_api->timer_ticks( g_mod, g_timer ) );
		if( state != g_shown_state )
			show_state( state );
		return;
	}
	case P2SR_EVENT_TIMER_START: {
		// a start of either timer takes over; the other one isn't running then.
		const p2sr_timer_start_event_t* start = (const p2sr_timer_start_event_t*)payload;
		g_running                             = 1;
		g_timer                               = start->m_timer;
		livesplit_bridge_run_start( interval_per_tick( ) );
		return;
	}
	case P2SR_EVENT_TIMER_SPLIT: {
		const p2sr_timer_split_event_t* split = (const p2sr_timer_split_event_t*)payload;
		if( g_running && split->m_timer == g_timer )
			livesplit_bridge_split( split->m_ticks );
		return;
	}
	case P2SR_EVENT_TIMER_RESET: {
		const p2sr_timer_reset_event_t* reset = (const p2sr_timer_reset_event_t*)payload;
		if( g_running && reset->m_timer == g_timer ) {
			// a reset of the other timer is ignored.
			g_running = 0;
			livesplit_bridge_reset( );
		}
		return;
	}
	case P2SR_EVENT_TIMER_FINISH: {
		// a chamber's end is LiveSplit's last split; a fullgame run's last
		// split already came as a split.
		const p2sr_timer_finish_event_t* finish = (const p2sr_timer_finish_event_t*)payload;
		if( g_running && finish->m_timer == g_timer ) {
			// and so is its finish.
			g_running = 0;
			livesplit_bridge_finish( finish->m_ticks, finish->m_interval_per_tick,
			                         finish->m_timer == P2SR_TIMER_CHALLENGE_MODE );
		}
		return;
	}
	default:
		return;
	}
}

static void P2SR_CALL on_shutdown( p2sr_mod_t* mod ) {
	(void)mod;
	livesplit_bridge_stop( );
}

static p2sr_setting_t add_setting( const char* name, const char* label, const char* description,
                                   p2sr_setting_type_t type, double value, const char* text ) {
	// LiveSplit shows nothing of this; only the client's menu.
	p2sr_setting_info_t info;

	// every setting of the mod has the port's range; only the port uses it.
	memset( &info, 0, sizeof( info ) );
	info.m_size         = sizeof( info );
	info.m_name         = name;
	info.m_label        = label;
	info.m_description  = description;
	info.m_type         = type;
	info.m_default      = value;
	info.m_minimum      = 1;
	info.m_maximum      = 65535;
	info.m_default_text = text;
	return g_api->add_setting( g_mod, &info );
}

P2SR_MOD_EXPORT p2sr_bool_t P2SR_CALL p2sr_mod_init( const p2sr_api_t* api, p2sr_mod_t* mod ) {
	static const p2sr_event_t events[] = { P2SR_EVENT_FRAME, P2SR_EVENT_TIMER_START, P2SR_EVENT_TIMER_SPLIT,
	                                       P2SR_EVENT_TIMER_RESET, P2SR_EVENT_TIMER_FINISH };
	size_t                    index;

	// 1.1 brought the timer events this mod is made of.
	if( !P2SR_API_COMPATIBLE( api->m_version, P2SR_API_VERSION ) || !P2SR_HAS_FIELD( p2sr_api_t, api, set_status ) )
		return P2SR_FALSE;

	// keep what every callback needs.
	g_api              = api;
	g_mod              = mod;
	g_running          = 0;
	g_shown_state      = -1;
	mod->m_api_version = P2SR_API_VERSION;
	mod->m_shutdown    = on_shutdown;

	// the settings and the published values.
	g_enabled_setting =
	    add_setting( "enabled", "Send times to LiveSplit",
	                 "Starts, splits and stops LiveSplit with the client's challenge mode and fullgame times.",
	                 P2SR_SETTING_TOGGLE, 1, NULL );
	g_one_setting =
	    add_setting( "one", "Use LiveSplit One",
	                 "Waits for LiveSplit One's server connection instead of connecting to LiveSplit's TCP server.",
	                 P2SR_SETTING_TOGGLE, livesplit_os_default_one( ), NULL );
	g_host_setting = add_setting( "host", "Host",
	                              "The computer LiveSplit runs on; for LiveSplit One, the address it connects to.",
	                              P2SR_SETTING_TEXT, 0, "localhost" );
	g_port_setting =
	    add_setting( "port", "Port",
	                 "LiveSplit's server port (16834 unless you changed it); LiveSplit One connects to the same port.",
	                 P2SR_SETTING_INTEGER, DEFAULT_PORT, NULL );
	g_status_value    = api->add_value( mod, "status", P2SR_VALUE_TEXT, 64 );
	g_connected_value = api->add_value( mod, "connected", P2SR_VALUE_TOGGLE, 0 );

	const int settings_added = g_enabled_setting != P2SR_INVALID_SETTING && g_one_setting != P2SR_INVALID_SETTING &&
	                           g_host_setting != P2SR_INVALID_SETTING && g_port_setting != P2SR_INVALID_SETTING;

	// without them the mod can't work.
	if( !settings_added || !g_status_value || !g_connected_value ) {
		api->log( mod, P2SR_LOG_ERROR, "couldn't add its settings and values" );
		return P2SR_FALSE;
	}

	// follow the timers and the settings.
	for( index = 0; index < sizeof( events ) / sizeof( events[ 0 ] ); ++index ) {
		// one listener for them all.
		if( !api->add_listener( mod, events[ index ], on_event, NULL ) ) {
			api->log( mod, P2SR_LOG_ERROR, "couldn't listen to the client's timers" );
			return P2SR_FALSE;
		}
	}
	api->add_setting_listener( mod, on_setting, NULL );

	// start the bridge's thread.
	read_config( &g_config );
	if( !livesplit_bridge_start( &g_config, log_line, NULL ) ) {
		// the mod can't work without the thread either.
		api->log( mod, P2SR_LOG_ERROR, "couldn't start its network thread" );
		return P2SR_FALSE;
	}
	show_state( livesplit_bridge_state( ) );
	return P2SR_TRUE;
}
