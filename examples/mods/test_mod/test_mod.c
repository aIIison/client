// test_mod: the minimal native mod the loader's tests load on both OSes. It calls every function in p2sr_api_t once
// during init and reacts to a few events, leaving what it saw in its key/value store and the log, where the tests read
// it back. Plain C99, like any mod could be.

#include "p2sr_mod.h"

#include <stdio.h>
#include <string.h>

static const p2sr_api_t* g_api;
static p2sr_mod_t*       g_mod;
static p2sr_value_t      g_frames;
static p2sr_value_t      g_map;
static p2sr_setting_t    g_jumps;
static int32_t           g_frame_count;
static int32_t           g_setting_changes;
static int32_t           g_commands;

static void store_number( const char* key, int32_t value ) {
	char text[ 16 ];
	snprintf( text, sizeof( text ), "%d", (int)value );
	g_api->store_set( g_mod, key, text );
}

static void P2SR_CALL on_event( void* context, p2sr_event_t event, const void* payload ) {
	char text[ 160 ];
	(void)context;

	// note down what each event carried.
	if( event == P2SR_EVENT_LEVEL_START ) {
		const p2sr_level_start_event_t* start = (const p2sr_level_start_event_t*)payload;
		g_api->set_value_text( g_mod, g_map, start->m_map );
		g_api->store_set( g_mod, "last_map", start->m_map );
	}
	else if( event == P2SR_EVENT_FRAME ) {
		const p2sr_frame_event_t* frame = (const p2sr_frame_event_t*)payload;
		++g_frame_count;
		g_api->set_value_integer( g_mod, g_frames, g_frame_count );
		store_number( "frames", g_frame_count );
		store_number( "frame_tick", frame->m_state->m_tick );
	}
	else if( event == P2SR_EVENT_CM_TIMER_STOP ) {
		const p2sr_cm_timer_stop_event_t* stop = (const p2sr_cm_timer_stop_event_t*)payload;
		store_number( "stop_ticks", stop->m_ticks );
		store_number( "stop_finished", stop->m_finished );
	}
	else if( event == P2SR_EVENT_MODE_CHANGED ) {
		const p2sr_mode_changed_event_t* changed = (const p2sr_mode_changed_event_t*)payload;
		store_number( "mode", changed->m_mode );
	}
	else if( event == P2SR_EVENT_TIMER_START ) {
		const p2sr_timer_start_event_t* start = (const p2sr_timer_start_event_t*)payload;
		snprintf( text, sizeof( text ), "%d %s %s %d", (int)start->m_timer, start->m_map, start->m_category,
		          (int)start->m_tick );
		g_api->store_set( g_mod, "timer_start", text );
	}
	else if( event == P2SR_EVENT_TIMER_SPLIT ) {
		const p2sr_timer_split_event_t* split = (const p2sr_timer_split_event_t*)payload;
		snprintf( text, sizeof( text ), "%d %s %d %d %d %d", (int)split->m_timer, split->m_name, (int)split->m_index,
		          (int)split->m_ticks, (int)split->m_segment, (int)split->m_trigger );
		g_api->store_set( g_mod, "timer_split", text );
	}
	else if( event == P2SR_EVENT_TIMER_RESET ) {
		const p2sr_timer_reset_event_t* reset = (const p2sr_timer_reset_event_t*)payload;
		snprintf( text, sizeof( text ), "%d %d", (int)reset->m_timer, (int)reset->m_ticks );
		g_api->store_set( g_mod, "timer_reset", text );
	}
	else if( event == P2SR_EVENT_ENTITY_INPUT ) {
		const p2sr_entity_input_event_t* input = (const p2sr_entity_input_event_t*)payload;
		snprintf( text, sizeof( text ), "%s %s %d", input->m_target_name, input->m_input_name, (int)input->m_tick );
		g_api->store_set( g_mod, "last_input", text );
	}
	else if( event == P2SR_EVENT_TIMER_FINISH ) {
		const p2sr_timer_finish_event_t* finish = (const p2sr_timer_finish_event_t*)payload;
		snprintf( text, sizeof( text ), "%d %d %.3f %d", (int)finish->m_timer, (int)finish->m_ticks, finish->m_seconds,
		          (int)g_api->timer_ticks( g_mod, P2SR_TIMER_CHALLENGE_MODE ) );
		g_api->store_set( g_mod, "timer_finish", text );
	}
}

// each demo file starts with the mod's own message (1.2).
static void P2SR_CALL on_demo_data( void* context ) {
	(void)context;
	g_api->write_demo_data( g_mod, "test_mod start", 14 );
}

static void P2SR_CALL on_command( void* context, int32_t count, const char* const* arguments ) {
	(void)context;

	++g_commands;
	store_number( "commands", g_commands );

	// and one more while a demo records, at the command's tick.
	if( g_api->demo_recording( g_mod ) )
		g_api->write_demo_data( g_mod, "test_mod count", 14 );

	if( count > 1 )
		g_api->store_set( g_mod, "command_argument", arguments[ 1 ] );
}

static void P2SR_CALL on_setting( void* context, uint32_t setting ) {
	(void)context;
	(void)setting;
	++g_setting_changes;
	store_number( "setting_changes", g_setting_changes );
}

static void P2SR_CALL on_ui_event( void* context, int32_t count, const char* const* arguments ) {
	(void)context;
	(void)count;
	(void)arguments;
}

static void P2SR_CALL shutdown( p2sr_mod_t* mod ) {
	g_api->store_set( mod, "shutdown", "1" );
}

// each check returns how many of its calls answered wrong.

// the events, and calls that have to be refused.
static int32_t check_events( const p2sr_api_t* api, p2sr_mod_t* mod ) {
	int32_t failures = 0;

	failures += !api->add_listener( mod, P2SR_EVENT_LEVEL_START, on_event, NULL );
	failures += !api->add_listener( mod, P2SR_EVENT_FRAME, on_event, NULL );
	failures += !api->add_listener( mod, P2SR_EVENT_CM_TIMER_STOP, on_event, NULL );
	failures += !api->add_listener( mod, P2SR_EVENT_MODE_CHANGED, on_event, NULL );
	failures += !api->add_listener( mod, P2SR_EVENT_TIMER_START, on_event, NULL );
	failures += !api->add_listener( mod, P2SR_EVENT_TIMER_SPLIT, on_event, NULL );
	failures += !api->add_listener( mod, P2SR_EVENT_TIMER_RESET, on_event, NULL );
	failures += !api->add_listener( mod, P2SR_EVENT_TIMER_FINISH, on_event, NULL );
	failures += !api->add_listener( mod, P2SR_EVENT_ENTITY_INPUT, on_event, NULL );

	// calls that have to be refused, then one removed listener.
	failures += api->timer_ticks( mod, P2SR_TIMER_FULLGAME ) != 0;           // no timer in the tests
	failures += api->timer_ticks( mod, 7 ) != 0;                             // no such timer
	failures += api->add_listener( mod, P2SR_EVENT_FRAME, on_event, NULL );  // a pair only once
	failures += api->add_listener( mod, 99, on_event, NULL );                // no such event
	failures += !api->add_listener( mod, P2SR_EVENT_RESTART, on_event, NULL );
	api->remove_listener( mod, P2SR_EVENT_RESTART, on_event, NULL );
	(void)api->event_available( mod, P2SR_EVENT_FRAME );
	failures += api->game_state( mod ) == NULL || api->game_state( mod )->m_size != sizeof( p2sr_game_state_t );
	store_number( "run_mode", api->run_mode( mod ) );

	return failures;
}

// a command and a variable.
static int32_t check_console( const p2sr_api_t* api, p2sr_mod_t* mod ) {
	p2sr_command_info_t command;
	p2sr_cvar_info_t    cvar_info;
	p2sr_cvar_t         cvar;
	int32_t             failures = 0;

	memset( &command, 0, sizeof( command ) );
	command.m_size     = sizeof( command );
	command.m_name     = "count";
	command.m_help     = "Counts how often it ran.";
	command.m_callback = on_command;
	failures += !api->add_command( mod, &command );

	// a name with a space is refused.
	command.m_name = "Bad Name";
	failures += api->add_command( mod, &command );

	memset( &cvar_info, 0, sizeof( cvar_info ) );
	cvar_info.m_size    = sizeof( cvar_info );
	cvar_info.m_name    = "speed";
	cvar_info.m_help    = "A test variable.";
	cvar_info.m_default = "1.5";
	cvar                = api->add_cvar( mod, &cvar_info );
	failures += cvar == 0;
	failures += api->cvar_decimal( mod, cvar ) != 1.5f;
	failures += !api->set_cvar_text( mod, cvar, "7" );
	failures += api->cvar_integer( mod, cvar ) != 7;
	failures += strcmp( api->cvar_text( mod, cvar ), "7" ) != 0;

	return failures;
}

// a setting of each type, read and written.
static int32_t check_settings( const p2sr_api_t* api, p2sr_mod_t* mod ) {
	p2sr_setting_info_t setting;
	p2sr_setting_t      name_setting;
	p2sr_setting_t      enabled;
	int32_t             failures = 0;

	memset( &setting, 0, sizeof( setting ) );
	setting.m_size        = sizeof( setting );
	setting.m_name        = "jumps";
	setting.m_section     = "Counting";
	setting.m_label       = "Jumps";
	setting.m_description = "How many jumps to count.";
	setting.m_type        = P2SR_SETTING_INTEGER;
	setting.m_default     = 3;
	setting.m_minimum     = 0;
	setting.m_maximum     = 10;
	setting.m_per_profile = P2SR_TRUE;  // ignored, as there are no profiles: still one value
	g_jumps               = api->add_setting( mod, &setting );
	setting.m_per_profile = P2SR_FALSE;
	failures += g_jumps == P2SR_INVALID_SETTING;

	// a toggle and a text too; one without a description is refused.
	setting.m_name         = "enabled";
	setting.m_type         = P2SR_SETTING_TOGGLE;
	setting.m_default      = 1;
	setting.m_description  = "Turns the counter on.";
	enabled                = api->add_setting( mod, &setting );
	setting.m_name         = "name";
	setting.m_type         = P2SR_SETTING_TEXT;
	setting.m_default_text = "abc";
	setting.m_description  = "A name.";
	name_setting           = api->add_setting( mod, &setting );
	setting.m_name         = "missing_description";
	setting.m_description  = NULL;
	failures += api->add_setting( mod, &setting ) != P2SR_INVALID_SETTING;

	// read and write them.
	failures += !api->add_setting_listener( mod, on_setting, NULL );
	failures += api->setting_integer( mod, g_jumps ) != 3;
	failures += !api->set_setting_integer( mod, g_jumps, 5 );
	failures += api->set_setting_integer( mod, g_jumps, 11 );  // out of range
	failures += api->setting_toggle( mod, enabled ) != P2SR_TRUE;
	failures += !api->set_setting_toggle( mod, enabled, P2SR_FALSE );
	failures += strcmp( api->setting_text( mod, name_setting ), "abc" ) != 0;
	failures += !api->set_setting_text( mod, name_setting, "xyz" );
	failures += api->setting_decimal( mod, g_jumps ) != 0.0f;  // wrong type
	failures += api->setting_key( mod, g_jumps ) != 0;
	failures += api->set_setting_decimal( mod, g_jumps, 1.0f );
	failures += api->set_setting_key( mod, g_jumps, 1 );
	api->remove_setting_listener( mod, on_setting, NULL );
	failures += !api->add_setting_listener( mod, on_setting, NULL );

	return failures;
}

// a screen and HUD elements.
static int32_t check_screens( const p2sr_api_t* api, p2sr_mod_t* mod ) {
	p2sr_screen_info_t      screen;
	p2sr_hud_element_info_t hud;
	int32_t                 failures = 0;

	memset( &screen, 0, sizeof( screen ) );
	screen.m_size     = sizeof( screen );
	screen.m_id       = "panel";
	screen.m_document = "panel.rml";
	screen.m_title    = "Panel";
	failures += !api->add_screen( mod, &screen );
	failures += api->add_screen( mod, &screen );  // taken
	failures += !api->open_screen( mod, "panel" );
	api->close_screen( mod, "panel" );

	memset( &hud, 0, sizeof( hud ) );
	hud.m_size     = sizeof( hud );
	hud.m_id       = "counter";
	hud.m_document = "counter.rml";
	hud.m_label    = "Counter";
	hud.m_x        = 0.1f;
	hud.m_y        = 0.2f;
	failures += !api->add_hud_element( mod, &hud );
	failures += !api->set_hud_element_visible( mod, "counter", P2SR_FALSE );
	hud.m_id = "spare";
	failures += !api->add_hud_element( mod, &hud );
	api->remove_hud_element( mod, "spare" );

	return failures;
}

// one value of each type, an event and the messages.
static int32_t check_values( const p2sr_api_t* api, p2sr_mod_t* mod ) {
	p2sr_value_t flag;
	p2sr_value_t speed;
	int32_t      failures = 0;

	g_frames = api->add_value( mod, "frames", P2SR_VALUE_INTEGER, 0 );
	g_map    = api->add_value( mod, "map", P2SR_VALUE_TEXT, 8 );
	flag     = api->add_value( mod, "flag", P2SR_VALUE_TOGGLE, 0 );
	speed    = api->add_value( mod, "speed", P2SR_VALUE_DECIMAL, 0 );
	failures += !g_frames || !g_map || !flag || !speed;
	failures += api->add_value( mod, "frames", P2SR_VALUE_INTEGER, 0 ) != 0;
	failures += !api->set_value_toggle( mod, flag, P2SR_TRUE );
	failures += !api->set_value_decimal( mod, speed, 2.5f );
	failures += !api->set_value_integer( mod, g_frames, 0 );
	failures += !api->set_value_text( mod, g_map, "start" );
	failures += api->set_value_integer( mod, flag, 1 );  // wrong type
	failures += !api->add_ui_event( mod, "press", on_ui_event, NULL );

	api->toast( mod, "test_mod loaded", P2SR_TOAST_SUCCESS );
	api->set_status( mod, "first" );
	api->set_status( mod, NULL );
	api->set_status( mod, "ready" );

	return failures;
}

// the key/value store.
static int32_t check_storage( const p2sr_api_t* api, p2sr_mod_t* mod ) {
	char    text[ 64 ];
	int32_t failures = 0;

	failures += !api->store_set( mod, "hello", "world" );
	failures += api->store_get( mod, "hello", text, sizeof( text ) ) != 5 || strcmp( text, "world" ) != 0;
	failures += api->store_get( mod, "hello", text, 3 ) != 5 || strcmp( text, "wo" ) != 0;
	failures += api->store_get( mod, "nothing", text, sizeof( text ) ) != -1;
	failures += !api->store_set( mod, "removed", "x" );
	failures += !api->store_set( mod, "removed", NULL );

	return failures;
}

// demo data: a name of its own, once; nothing records yet.
static int32_t check_demo_data( const p2sr_api_t* api, p2sr_mod_t* mod ) {
	int32_t failures = 0;

	// a client without a demo data host refuses the name, so only the second claim going through is a failure.
	store_number( "demo_data_name", api->register_demo_data( mod, "TestMod", 1 ) );
	failures += api->register_demo_data( mod, "TestMod2", 1 ) != P2SR_FALSE;
	failures += api->register_demo_data( mod, "SAR", 1 ) != P2SR_FALSE;
	failures += api->demo_recording( mod ) != P2SR_FALSE;
	failures += api->write_demo_data( mod, "x", 1 ) != P2SR_FALSE;
	api->set_demo_data_callback( mod, on_demo_data, NULL );

	return failures;
}

P2SR_MOD_EXPORT p2sr_bool_t P2SR_CALL p2sr_mod_init( const p2sr_api_t* api, p2sr_mod_t* mod ) {
	int32_t failures = 0;

	if( !P2SR_API_COMPATIBLE( api->m_version, P2SR_API_VERSION ) )
		return P2SR_FALSE;

	mod->m_api_version = P2SR_API_VERSION;
	mod->m_shutdown    = shutdown;

	g_api             = api;
	g_mod             = mod;
	g_frame_count     = 0;
	g_setting_changes = 0;
	g_commands        = 0;

	api->log( mod, P2SR_LOG_INFO, "init" );

	failures += check_events( api, mod );
	failures += check_console( api, mod );
	failures += check_settings( api, mod );
	failures += check_screens( api, mod );
	failures += check_values( api, mod );
	failures += check_storage( api, mod );
	failures += check_demo_data( api, mod );

	store_number( "init_failures", failures );
	api->log( mod, P2SR_LOG_WARNING, failures ? "some calls failed" : "every call answered as expected" );

	return P2SR_TRUE;
}
