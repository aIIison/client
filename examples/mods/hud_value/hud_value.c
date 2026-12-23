// hud_value: an example native mod. It publishes one value for its HUD
// element, the fastest horizontal speed of the current attempt, and starts
// over when the level starts or restarts. MIT-licensed like the SDK, so copy
// it as the start of your own mod.

#include "p2sr_mod.h"

#include <math.h>

static const p2sr_api_t* g_api;
static p2sr_mod_t*       g_mod;
static p2sr_value_t      g_top_speed;
static int32_t           g_top;

static void show( int32_t speed ) {
	g_top = speed;

	// cheap and never allocates: the UI redraws the value once per frame.
	g_api->set_value_integer( g_mod, g_top_speed, speed );
}

// the per-frame path: a little arithmetic, and a value set only when it grew.
static void P2SR_CALL on_frame( void* context, p2sr_event_t event, const void* payload ) {
	const p2sr_frame_event_t*  frame  = (const p2sr_frame_event_t*)payload;
	const p2sr_player_state_t* player = &frame->m_state->m_player;
	const float                x      = player->m_velocity.m_x;
	const float                y      = player->m_velocity.m_y;
	const int32_t              speed  = (int32_t)( sqrtf( x * x + y * y ) + 0.5f );
	(void)context;
	(void)event;

	if( player->m_known && speed > g_top )
		show( speed );
}

static void P2SR_CALL on_attempt( void* context, p2sr_event_t event, const void* payload ) {
	(void)context;
	(void)event;
	(void)payload;
	show( 0 );
}

P2SR_MOD_EXPORT p2sr_bool_t P2SR_CALL p2sr_mod_init( const p2sr_api_t* api, p2sr_mod_t* mod ) {
	if( !P2SR_API_COMPATIBLE( api->m_version, P2SR_API_VERSION ) )
		return P2SR_FALSE;

	g_api              = api;
	g_mod              = mod;
	mod->m_api_version = P2SR_API_VERSION;

	// {{ top_speed }} in the "hud_value" data model, which top_speed.rml binds.
	g_top_speed = api->add_value( mod, "top_speed", P2SR_VALUE_INTEGER, 0 );
	if( !g_top_speed ) {
		api->log( mod, P2SR_LOG_ERROR, "the top_speed value couldn't be added" );
		return P2SR_FALSE;
	}

	// the HUD element itself is declared in mod.json, so the client adds it.
	return api->add_listener( mod, P2SR_EVENT_FRAME, on_frame, NULL ) &&
	               api->add_listener( mod, P2SR_EVENT_LEVEL_START, on_attempt, NULL ) &&
	               api->add_listener( mod, P2SR_EVENT_RESTART, on_attempt, NULL )
	           ? P2SR_TRUE
	           : P2SR_FALSE;
}
