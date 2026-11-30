// compiles the public mod API as strict C (C99 with GCC and Clang, the C
// standard MSVC offers otherwise), with every warning an error, so the
// header can't pick up C++-only or compiler-specific constructs. The
// matching C++17 checks are in tests/test_mods.cpp.

#include "../../sdk/p2sr_mod.h"

#include <string.h>

// a compile-time assert that works in C99: the array size is negative, and
// the build fails, when the condition is false.
#define P2SR_C_CHECK( name, condition ) typedef char p2sr_c_check_##name[ ( condition ) ? 1 : -1 ]

// every growable struct starts with its size.
P2SR_C_CHECK( api_size_first, offsetof( p2sr_api_t, m_size ) == 0 );
P2SR_C_CHECK( mod_size_first, offsetof( p2sr_mod_t, m_size ) == 0 );
P2SR_C_CHECK( state_size_first, offsetof( p2sr_game_state_t, m_size ) == 0 );
P2SR_C_CHECK( frame_size_first, offsetof( p2sr_frame_event_t, m_size ) == 0 );
P2SR_C_CHECK( setting_size_first, offsetof( p2sr_setting_info_t, m_size ) == 0 );

// the fixed-size types keep their size on every compiler.
P2SR_C_CHECK( bool_size, sizeof( p2sr_bool_t ) == 4 );
P2SR_C_CHECK( event_size, sizeof( p2sr_event_t ) == 4 );
P2SR_C_CHECK( vector_size, sizeof( p2sr_vector_t ) == 12 );
P2SR_C_CHECK( player_size, sizeof( p2sr_player_state_t ) == 52 );

// the frame event's 64-bit counter sits at the same offset whether the
// compiler aligns it to 4 (GCC on i386) or 8 (MSVC).
P2SR_C_CHECK( frame_counter_offset, offsetof( p2sr_frame_event_t, m_frame ) == 8 );

// the setting's doubles sit at the same offsets whether the compiler aligns
// them to 4 (GCC on i386) or 8 (MSVC), and the struct ends on 8 bytes.
P2SR_C_CHECK( setting_default_offset, offsetof( p2sr_setting_info_t, m_default ) == 24 );
P2SR_C_CHECK( setting_size, sizeof( p2sr_setting_info_t ) == 56 );

// 1.1's timer events: every one starts with its size, and the finish event's
// double sits at 16 whether the compiler aligns it to 4 or 8.
P2SR_C_CHECK( timer_start_size_first, offsetof( p2sr_timer_start_event_t, m_size ) == 0 );
P2SR_C_CHECK( timer_split_size_first, offsetof( p2sr_timer_split_event_t, m_size ) == 0 );
P2SR_C_CHECK( timer_reset_size_first, offsetof( p2sr_timer_reset_event_t, m_size ) == 0 );
P2SR_C_CHECK( timer_finish_size_first, offsetof( p2sr_timer_finish_event_t, m_size ) == 0 );
P2SR_C_CHECK( timer_start_size, sizeof( p2sr_timer_start_event_t ) == 20 );
P2SR_C_CHECK( timer_split_size, sizeof( p2sr_timer_split_event_t ) == 28 );
P2SR_C_CHECK( timer_reset_size, sizeof( p2sr_timer_reset_event_t ) == 12 );
P2SR_C_CHECK( timer_finish_seconds_offset, offsetof( p2sr_timer_finish_event_t, m_seconds ) == 16 );
P2SR_C_CHECK( timer_finish_size, sizeof( p2sr_timer_finish_event_t ) == 24 );
P2SR_C_CHECK( timer_size, sizeof( p2sr_timer_t ) == 4 );

// the version macros are usable in C constant expressions.
P2SR_C_CHECK( version_major, P2SR_API_MAJOR( P2SR_API_VERSION ) == P2SR_API_VERSION_MAJOR );
P2SR_C_CHECK( version_minor, P2SR_API_MINOR( P2SR_API_VERSION ) == P2SR_API_VERSION_MINOR );
P2SR_C_CHECK( version_compatible, P2SR_API_COMPATIBLE( P2SR_API_VERSION, P2SR_API_VERSION ) );

// uses the runtime macros and the callback types the way a mod does.
int p2sr_mod_api_c_check( const p2sr_api_t* api, p2sr_mod_t* mod );

int p2sr_mod_api_c_check( const p2sr_api_t* api, p2sr_mod_t* mod ) {
	p2sr_setting_info_t setting;
	p2sr_mod_init_fn_t  init = 0;

	// memset rather than = { 0 }, which some compilers flag as missing initializers.
	memset( &setting, 0, sizeof( setting ) );
	setting.m_size = sizeof( setting );
	(void)init;
	if( !P2SR_API_COMPATIBLE( api->m_version, P2SR_API_VERSION ) || !P2SR_HAS_FIELD( p2sr_api_t, api, store_get ) )
		return 0;

	mod->m_api_version = P2SR_API_VERSION;
	return api->add_setting( mod, &setting ) != P2SR_INVALID_SETTING;
}
