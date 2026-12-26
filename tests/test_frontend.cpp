#include "client/game_console.h"
#include "demo_from_map.h"
#include "engine/engine_vgui.h"
#include "events.h"
#include "fake_command.h"
#include "fake_object.h"
#include "game_state.h"
#include "hide_cm_popup.h"
#include "inputsystem/input_stack.h"
#include "linux_build.h"
#include "map_from_challenge.h"
#include "menu_cursor.h"
#include "noclip_guard.h"
#include "os.h"
#include "startup_picture.h"
#include "steam/steam_api.h"
#include "tests.h"
#include "text.h"
#include "tier1/bitbuf.h"
#include "ui.h"
#include "ui_backend.h"
#include "vmt.h"

#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace p2sr::tests {
	namespace {

		// a stand-in for the UI: whether a screen is open, and how often the
		// cursor asked.
		struct screens_t {
			bool m_open{ };
			int  m_asked{ };
		};

		// keeps the reason a fix gives for not installing.
		void keep_reason( void* context, const char* reason ) {
			*static_cast< std::string* >( context ) = reason;
		}

		bool screen_open( void* context ) {
			// counts the asking.
			auto* screens = static_cast< screens_t* >( context );
			++screens->m_asked;

			return screens->m_open;
		}

		bool test_menu_cursor_step( ) {
			return menu_cursor_step( false, false ) == menu_cursor_step_t::keep &&
			       menu_cursor_step( true, false ) == menu_cursor_step_t::show &&
			       menu_cursor_step( true, true ) == menu_cursor_step_t::keep &&
			       menu_cursor_step( false, true ) == menu_cursor_step_t::release;
		}

		// screens opening and closing over frames: the cursor shows once when
		// the first opens, stays while one is open and goes back once.
		bool test_menu_cursor_transitions( ) {
			// whether a screen is open on each frame, and the step expected.
			constexpr bool               wanted[]{ false, true, true, true, false, false, true, false };
			constexpr menu_cursor_step_t expected[]{
			    menu_cursor_step_t::keep,
			    menu_cursor_step_t::show,
			    menu_cursor_step_t::keep,
			    menu_cursor_step_t::keep,
			    menu_cursor_step_t::release,
			    menu_cursor_step_t::keep,
			    menu_cursor_step_t::show,
			    menu_cursor_step_t::release,
			};

			// step through the frames.
			bool shown = false;

			for( std::size_t index = 0; index < sizeof( wanted ); ++index ) {
				const menu_cursor_step_t step = menu_cursor_step( wanted[ index ], shown );
				if( step != expected[ index ] )
					return false;

				if( step != menu_cursor_step_t::keep )
					shown = step == menu_cursor_step_t::show;
			}

			return !shown;
		}

		// every client screen takes mouse input while it is open (ui.h), so
		// the client asks the UI whether any screen is open: opening one is
		// enough.
		bool test_menu_cursor_screens( ) {
			// one screen, opened.
			Ui ui;

			if( !ui.add_screen( "cursor_test", "screens/test/missing.rml" ) || !ui.open( "cursor_test" ) )
				return false;

			// it counts as wanting input.
			return UiBackend::instance( ).wants_input( );
		}

		// without the game's input system it stays off, says why, and asks
		// nothing more on later frames.
		bool test_menu_cursor_fail_closed( ) {
			// no way to ask is refused.
			Events     events;
			MenuCursor cursor;
			screens_t  screens;

			if( cursor.install( events, nullptr, nullptr ) || !cursor.install( events, &screen_open, &screens ) )
				return false;

			// before any frame the cursor is the game's.
			char status[ 160 ];
			cursor.status( status, sizeof( status ) );

			if( std::strcmp( status, "the game's" ) != 0 )
				return false;

			// a frame with no screen open asks once.
			game_state_t state{ };
			events.dispatch( frame_event_t{ 0, 1.0f / 60.0f, &state } );

			if( screens.m_asked != 1 || cursor.shown( ) || cursor.problem( ) )
				return false;

			// a screen opens, and there is no input system to use.
			screens.m_open = true;
			events.dispatch( frame_event_t{ 1, 1.0f / 60.0f, &state } );

			if( screens.m_asked != 2 || cursor.shown( ) || !cursor.problem( ) )
				return false;

			// later frames don't ask again.
			events.dispatch( frame_event_t{ 2, 1.0f / 60.0f, &state } );
			cursor.status( status, sizeof( status ) );

			if( screens.m_asked != 2 || std::strncmp( status, "unavailable, ", 13 ) != 0 )
				return false;

			// removed, it hears no frames.
			cursor.remove( );
			events.dispatch( frame_event_t{ 3, 1.0f / 60.0f, &state } );
			cursor.status( status, sizeof( status ) );

			return screens.m_asked == 2 &&
			       std::strcmp( status, "unavailable, the input system's InputStackSystemVersion001 wasn't found" ) ==
			           0;
		}

		// the client module's two commands as the engine's ICvar finds them
		// (slot 13, FindCommandBase), with callbacks that count their calls.
		struct popup_cvar_t {
			void**                     m_vmt;
			static inline int          m_open_calls{ };
			static inline int          m_show_calls{ };
			static inline std::uint8_t m_not_code[ 16 ]{ };
			static void                open( const sdk::CCommand& ) {
                ++m_open_calls;
			}

			static void show( const sdk::CCommand& ) {
				++m_show_calls;
			}

			static inline sdk::ConCommand m_open_command{ "leaderboard_open", "", &open };
			static inline sdk::ConCommand m_show_command{ "+leaderboard", "", &show };

			static void* __fastcall Find( void*, __edx, const char* name ) {
				if( std::strcmp( name, "leaderboard_open" ) == 0 )
					return &m_open_command;

				if( std::strcmp( name, "+leaderboard" ) == 0 )
					return &m_show_command;

				return nullptr;
			}
		};

		// which command lines the row drops: opening ones only.
		bool test_cm_popup_lines( ) {
			return HideCmPopup::drops_open( fake_command_t{ "+leaderboard", "4" }.command( ) ) &&
			       HideCmPopup::drops_open( fake_command_t{ "+leaderboard" }.command( ) ) &&
			       HideCmPopup::drops_open( fake_command_t{ "leaderboard_open", "1" }.command( ) ) &&
			       HideCmPopup::drops_open( fake_command_t{ "LEADERBOARD_OPEN", "1", "0" }.command( ) ) &&
			       !HideCmPopup::drops_open( fake_command_t{ "leaderboard_open", "0" }.command( ) ) &&
			       !HideCmPopup::drops_open( fake_command_t{ "leaderboard_open" }.command( ) ) &&
			       !HideCmPopup::drops_open( fake_command_t{ "-leaderboard" }.command( ) ) &&
			       !HideCmPopup::drops_open( fake_command_t{ "map", "sp_a1_intro3" }.command( ) );
		}

		// the commands wrapped: opening calls dropped while the row is on,
		// closing ones and everything with the row off go through, and
		// removing puts the game's callbacks back.
		bool test_cm_popup_wrap( ) {
			// the engine's two commands.
			void* table[ 14 ]{ };
			table[ 13 ] = reinterpret_cast< void* >( &popup_cvar_t::Find );
			popup_cvar_t cvar{ table };
			auto*        engine_cvar = reinterpret_cast< sdk::ICvar* >( &cvar );
			popup_cvar_t::m_open_calls = popup_cvar_t::m_show_calls = 0;

			// wrap them.
			Events      events;
			std::string why;
			HideCmPopup popup;
			const auto  no_cvar = []( void* ) -> sdk::ICvar* { return nullptr; };
			if( !popup.install( { &events, no_cvar, &keep_reason, nullptr, &why } ) || !popup.hook( engine_cvar ) ||
			    !popup.hooked( ) || !why.empty( ) )
				return false;

			// with the row on, opening is dropped and closing goes through.
			sdk::ConCommand& open = popup_cvar_t::m_open_command;
			sdk::ConCommand& show = popup_cvar_t::m_show_command;
			open.m_fnCommandCallback( fake_command_t{ "leaderboard_open", "1", "0" }.command( ) );
			show.m_fnCommandCallback( fake_command_t{ "+leaderboard", "4" }.command( ) );
			const bool dropped = popup_cvar_t::m_open_calls == 0 && popup_cvar_t::m_show_calls == 0;
			open.m_fnCommandCallback( fake_command_t{ "leaderboard_open", "0" }.command( ) );
			show.m_fnCommandCallback( fake_command_t{ "-leaderboard" }.command( ) );
			const bool closed = popup_cvar_t::m_open_calls == 1 && popup_cvar_t::m_show_calls == 1;

			// with the row off everything goes through.
			popup.set_enabled( false );
			open.m_fnCommandCallback( fake_command_t{ "leaderboard_open", "1" }.command( ) );
			show.m_fnCommandCallback( fake_command_t{ "+leaderboard", "4" }.command( ) );
			const bool off = popup_cvar_t::m_open_calls == 2 && popup_cvar_t::m_show_calls == 2;

			// removing restores the callbacks.
			popup.remove( );
			const bool restored = open.m_fnCommandCallback == &popup_cvar_t::open &&
			                      show.m_fnCommandCallback == &popup_cvar_t::show && !popup.hooked( );

			return dropped && closed && off && restored;
		}

		// a name that isn't a command taking a CCommand with code behind it
		// (a ConVar has its VMT there) wraps nothing, and the row says why.
		bool test_cm_popup_fail_closed( ) {
			// one command whose callback points at data.
			void* table[ 14 ]{ };
			table[ 13 ] = reinterpret_cast< void* >( &popup_cvar_t::Find );
			popup_cvar_t cvar{ table };
			auto*        engine_cvar = reinterpret_cast< sdk::ICvar* >( &cvar );

			sdk::ConCommand& show    = popup_cvar_t::m_show_command;
			show.m_fnCommandCallback = reinterpret_cast< sdk::ConCommand::FnCommandCallback_t >(
			    reinterpret_cast< std::uintptr_t >( popup_cvar_t::m_not_code ) );
			Events      events;
			std::string why;
			HideCmPopup popup;

			// it wraps neither and says why.
			const auto none    = []( void* ) -> sdk::ICvar* { return nullptr; };
			const bool refused = popup.install( { &events, none, &keep_reason, nullptr, &why } ) &&
			                     !popup.hook( engine_cvar ) && !popup.hooked( ) && !why.empty( ) &&
			                     popup_cvar_t::m_open_command.m_fnCommandCallback == &popup_cvar_t::open;

			// so does a missing ICvar.
			why.clear( );
			const bool no_cvar       = !popup.hook( nullptr ) && !why.empty( );
			show.m_fnCommandCallback = &popup_cvar_t::show;
			popup.remove( );

			return refused && no_cvar;
		}

		// the cheated-run popup, with a cdecl stand-in for the client's handler that counts its calls: dropped while
		// the row is on, let through while off, restored by remove; a missing handler is reported.
		bool test_cm_popup_cheat_session( ) {
			// push ebp; mov ebp, esp; mov eax, [ebp+8]; inc dword [eax]; pop ebp; ret
			const std::uint8_t code[]{ 0x55, 0x8b, 0xec, 0x8b, 0x45, 0x08, 0xff, 0x00, 0x5d, 0xc3 };
			const std::size_t  size = os::page_size( );

			// the stand-in in executable memory.
			auto* page =
			    static_cast< std::uint8_t* >( os::allocate_pages( size, os::protection_t::read_write_execute ) );
			if( !page )
				return false;

			std::memcpy( page, code, sizeof( code ) );
			os::flush_instruction_cache( page, sizeof( code ) );

			// call it through the patch with the row on, off and removed.
			using handler_fn_t = void ( * )( int* );
			const auto handler = reinterpret_cast< handler_fn_t >( page );
			int        calls   = 0;
			bool       passed  = false;

			// what its signature finds: the code, and the first six bytes to move.
			using cheat_session_t = Free< void( sdk::bf_read* ) >;
			const function_address_t< cheat_session_t > found{ { Address{ page }, 6, {} } };

			std::string why;
			const auto  no_cvar = []( void* ) -> sdk::ICvar* { return nullptr; };
			{
				Events      events;
				HideCmPopup popup;

				if( popup.install( { &events, no_cvar, &keep_reason, &keep_reason, &why } ) &&
				    popup.hook_cheat_session( found ) && popup.cheat_session_hooked( ) && why.empty( ) ) {
					handler( &calls );
					const bool dropped = calls == 0;
					popup.set_enabled( false );
					handler( &calls );
					const bool off = calls == 1;
					popup.remove( );
					const bool restored = !popup.cheat_session_hooked( ) &&
					                      std::memcmp( page, code, sizeof( code ) ) == 0;
					handler( &calls );
					passed = dropped && off && restored && calls == 2;
				}

				// not found: told why, nothing patched.
				why.clear( );
				passed = passed && popup.install( { &events, no_cvar, &keep_reason, &keep_reason, &why } ) &&
				         !popup.hook_cheat_session( { } ) && !why.empty( ) && !popup.cheat_session_hooked( );
			}

			os::free_pages( page, size );
			return passed;
		}

		// the engine's map command as ICvar finds it, with a callback that counts.
		struct map_cvar_t {
			void**            m_vmt;
			static inline int m_calls{ };
			static void       map( const sdk::CCommand& ) {
                ++m_calls;
			}

			static inline sdk::ConCommand m_command{ "map", "", &map };

			static void* __fastcall Find( void*, __edx, const char* name ) {
				return std::strcmp( name, "map" ) == 0 ? &m_command : nullptr;
			}
		};

		// when a map has to leave challenge mode first, and the line that does it.
		bool test_map_from_challenge_lines( ) {
			// only a loaded challenge mode level has to leave first.
			game_state_t state{ };
			const bool   menu = !MapFromChallenge::needs_disconnect( state );
			copy_text( state.m_map, sizeof( state.m_map ), "sp_a1_intro3" );
			const bool level       = !MapFromChallenge::needs_disconnect( state );
			state.m_challenge_mode = true;
			const bool cm          = MapFromChallenge::needs_disconnect( state );
			state.m_loading        = true;
			const bool loading     = !MapFromChallenge::needs_disconnect( state );

			// the line keeps the arguments; a bare map, a second command or too long a line is refused.
			char       line[ 64 ];
			const bool forward = MapFromChallenge::forward_line( fake_command_t{ "map", "sp_a1_intro4" }.command( ),
			                                                     line, sizeof( line ) ) &&
			                     std::strcmp( line, "disconnect; map sp_a1_intro4" ) == 0;
			const bool two = MapFromChallenge::forward_line( fake_command_t{ "map", "sp_a1_intro4", "x" }.command( ),
			                                                 line, sizeof( line ) ) &&
			                 std::strcmp( line, "disconnect; map sp_a1_intro4 x" ) == 0;
			const bool refused =
			    !MapFromChallenge::forward_line( fake_command_t{ "map" }.command( ), line, sizeof( line ) ) &&
			    !MapFromChallenge::forward_line( fake_command_t{ "map", "a;quit" }.command( ), line, sizeof( line ) ) &&
			    !MapFromChallenge::forward_line( fake_command_t{ "map", "sp_a1_intro4" }.command( ), line, 12 );

			return menu && level && cm && loading && forward && two && refused;
		}

		// the engine the map wrap talks to: its state, and the commands it was asked to run.
		struct engine_t {
			game_state_t               m_state{ };
			std::vector< std::string > m_commands;
		};

		// keeps what the fix asked the engine to run.
		bool record_command( void* context, const char* command ) {
			static_cast< engine_t* >( context )->m_commands.emplace_back( command );
			return true;
		}

		// in challenge mode the call is re-run as disconnect; map, and that
		// forwarded map goes through; anywhere else map runs as it was.
		bool test_map_from_challenge_wrap( ) {
			// the engine's map command, on a challenge mode level.
			void* table[ 14 ]{ };
			table[ 13 ] = reinterpret_cast< void* >( &map_cvar_t::Find );
			map_cvar_t cvar{ table };
			map_cvar_t::m_calls = 0;

			engine_t engine;
			copy_text( engine.m_state.m_map, sizeof( engine.m_state.m_map ), "sp_a1_intro3" );
			engine.m_state.m_challenge_mode = true;

			// wrap it.
			Events                      events;
			MapFromChallenge            wrap;
			MapFromChallenge::sources_t sources{ };
			sources.m_events  = &events;
			sources.m_state   = &engine.m_state;
			sources.m_context = &engine;
			sources.m_cvar    = []( void* ) -> sdk::ICvar* { return nullptr; };
			sources.m_run     = &record_command;

			if( !wrap.install( sources ) || !wrap.hook( reinterpret_cast< sdk::ICvar* >( &cvar ) ) )
				return false;

			sdk::ConCommand& map = map_cvar_t::m_command;
			map.m_fnCommandCallback( fake_command_t{ "map", "sp_a1_intro4" }.command( ) );
			const bool forwarded = map_cvar_t::m_calls == 0 && engine.m_commands.size( ) == 1 &&
			                       engine.m_commands[ 0 ] == "disconnect; map sp_a1_intro4" && wrap.forwarded( ) == 1;

			// the forwarded map, while the snapshot still says challenge mode.
			map.m_fnCommandCallback( fake_command_t{ "map", "sp_a1_intro4" }.command( ) );
			const bool through = map_cvar_t::m_calls == 1 && engine.m_commands.size( ) == 1;

			// outside challenge mode it runs as it was.
			engine.m_state.m_challenge_mode = false;
			map.m_fnCommandCallback( fake_command_t{ "map", "sp_a1_intro5" }.command( ) );
			const bool plain = map_cvar_t::m_calls == 2 && engine.m_commands.size( ) == 1;
			wrap.remove( );

			return forwarded && through && plain && map.m_fnCommandCallback == &map_cvar_t::map;
		}

		// the engine's playdemo command as ICvar finds it, with a callback that counts.
		struct playdemo_cvar_t {
			void** m_vmt;

			static inline int m_calls{ };

			static void playdemo( const sdk::CCommand& ) {
				++m_calls;
			}

			static inline sdk::ConCommand m_command{ "playdemo", "", &playdemo };

			static void* __fastcall Find( void*, __edx, const char* name ) {
				return std::strcmp( name, "playdemo" ) == 0 ? &m_command : nullptr;
			}
		};

		// a demo on a map leaves the map and plays once the game is at its menu; from the menu, over another demo or
		// without a name playdemo runs as it was.
		bool test_demo_from_map( ) {
			// the engine's playdemo command, on a level.
			void* table[ 14 ]{ };
			table[ 13 ] = reinterpret_cast< void* >( &playdemo_cvar_t::Find );
			playdemo_cvar_t cvar{ table };
			playdemo_cvar_t::m_calls = 0;

			engine_t engine;
			copy_text( engine.m_state.m_map, sizeof( engine.m_state.m_map ), "sp_a1_intro3" );

			// wrap it.
			Events                 events;
			DemoFromMap            wrap;
			DemoFromMap::sources_t sources{ };
			sources.m_events  = &events;
			sources.m_state   = &engine.m_state;
			sources.m_context = &engine;
			sources.m_cvar    = []( void* ) -> sdk::ICvar* { return nullptr; };
			sources.m_run     = &record_command;

			if( !wrap.install( sources ) || !wrap.hook( reinterpret_cast< sdk::ICvar* >( &cvar ) ) )
				return false;

			// the map is left, and nothing more while it is there.
			sdk::ConCommand&    playdemo = playdemo_cvar_t::m_command;
			const frame_event_t frame{ 0, 0.0f, &engine.m_state };
			playdemo.m_fnCommandCallback( fake_command_t{ "playdemo", "my runs/a.dem" }.command( ) );
			events.dispatch( frame );
			const bool left = playdemo_cvar_t::m_calls == 0 && engine.m_commands.size( ) == 1 &&
			                  engine.m_commands[ 0 ] == "disconnect";

			// at the menu the demo plays, once.
			engine.m_state = { };
			for( int index = 0; index < 4; ++index )
				events.dispatch( frame );

			const bool plays = engine.m_commands.size( ) == 2 && engine.m_commands[ 1 ] == "playdemo \"my runs/a.dem\"";

			// from the menu it goes through, and over another demo.
			playdemo.m_fnCommandCallback( fake_command_t{ "playdemo", "a" }.command( ) );
			copy_text( engine.m_state.m_map, sizeof( engine.m_state.m_map ), "sp_a1_intro3" );
			engine.m_state.m_demo_playback = true;
			playdemo.m_fnCommandCallback( fake_command_t{ "playdemo", "b" }.command( ) );
			const bool through = playdemo_cvar_t::m_calls == 2;

			// on a map without a name, or with one that would end the line early, too.
			engine.m_state.m_demo_playback = false;
			playdemo.m_fnCommandCallback( fake_command_t{ "playdemo" }.command( ) );
			playdemo.m_fnCommandCallback( fake_command_t{ "playdemo", "a;quit" }.command( ) );
			const bool refused = playdemo_cvar_t::m_calls == 4 && engine.m_commands.size( ) == 2;

			wrap.remove( );
			return left && plays && through && refused && playdemo.m_fnCommandCallback == &playdemo_cvar_t::playdemo;
		}

		// the engine's noclip command as ICvar finds it, with a callback that counts.
		struct noclip_cvar_t {
			void**            m_vmt;
			static inline int m_calls{ };
			static void       noclip( const sdk::CCommand& ) {
                ++m_calls;
			}

			static inline sdk::ConCommand m_command{ "noclip", "", &noclip };

			static void* __fastcall Find( void*, __edx, const char* name ) {
				return std::strcmp( name, "noclip" ) == 0 ? &m_command : nullptr;
			}
		};

		// in Run mode only landing goes through; in Practice, and once the guard is gone, everything does.
		bool test_noclip_guard( ) {
			void* table[ 14 ]{ };
			table[ 13 ] = reinterpret_cast< void* >( &noclip_cvar_t::Find );
			noclip_cvar_t cvar{ table };
			noclip_cvar_t::m_calls = 0;

			bool   practice = false;
			Events events;

			NoclipGuard            guard;
			NoclipGuard::sources_t sources{ };
			sources.m_events  = &events;
			sources.m_context = &practice;
			sources.m_cvar    = []( void* ) -> sdk::ICvar* { return nullptr; };
			sources.m_allowed = []( void* context ) { return *static_cast< bool* >( context ); };

			if( !guard.install( sources ) || !guard.hook( reinterpret_cast< sdk::ICvar* >( &cvar ) ) )
				return false;

			sdk::ConCommand& noclip = noclip_cvar_t::m_command;
			noclip.m_fnCommandCallback( fake_command_t{ "noclip" }.command( ) );
			noclip.m_fnCommandCallback( fake_command_t{ "noclip", "1" }.command( ) );
			const bool refused = noclip_cvar_t::m_calls == 0;

			noclip.m_fnCommandCallback( fake_command_t{ "noclip", "0" }.command( ) );
			const bool lands = noclip_cvar_t::m_calls == 1;

			practice = true;
			noclip.m_fnCommandCallback( fake_command_t{ "noclip" }.command( ) );
			const bool flies = noclip_cvar_t::m_calls == 2;

			guard.remove( );

			return refused && lands && flies && noclip.m_fnCommandCallback == &noclip_cvar_t::noclip;
		}

		// the menu cursor's four input stack calls as the game's object gets them: each slot
		// records its context and flag, in order.
		struct input_stack_call_t {
			int   m_slot;
			void* m_context;
			bool  m_value;
		};

		struct input_stack_fake_t {
			void**                                          m_vmt;
			static inline int                               m_pushed{ };
			static inline std::vector< input_stack_call_t > m_calls;

			static void* __fastcall push( void*, __edx ) {
				m_calls.push_back( { 8, nullptr, false } );
				return &m_pushed;
			}

			static void __fastcall enable( void*, __edx, void* context, bool value ) {
				m_calls.push_back( { 10, context, value } );
			}

			static void __fastcall cursor_visible( void*, __edx, void* context, bool value ) {
				m_calls.push_back( { 11, context, value } );
			}

			static void __fastcall mouse_capture( void*, __edx, void* context, bool value ) {
				m_calls.push_back( { 13, context, value } );
			}
		};

		// the calls reach their slots in the order they are made, with the context they were given.
		bool test_input_stack_calls( ) {
			// a stack whose four slots record their calls.
			void* table[ 16 ]{ };
			table[ 8 ]  = reinterpret_cast< void* >( &input_stack_fake_t::push );
			table[ 10 ] = reinterpret_cast< void* >( &input_stack_fake_t::enable );
			table[ 11 ] = reinterpret_cast< void* >( &input_stack_fake_t::cursor_visible );
			table[ 13 ] = reinterpret_cast< void* >( &input_stack_fake_t::mouse_capture );
			input_stack_fake_t stack{ hidden_table( table ) };
			input_stack_fake_t::m_calls.clear( );

			// make each call.
			auto* input   = reinterpret_cast< sdk::IInputStackSystem* >( &stack );
			void* context = input->PushInputContext( );
			input->SetCursorVisible( context, true );
			input->SetMouseCapture( context, false );
			input->EnableInputContext( context, false );
			input->EnableInputContext( context, true );

			// they arrived in order.
			const input_stack_call_t expected[]{
			    { 8, nullptr, false },
			    { 11, context, true },
			    { 13, context, false },
			    { 10, context, false },
			    { 10, context, true },
			};

			const std::vector< input_stack_call_t >& calls = input_stack_fake_t::m_calls;

			if( context != &input_stack_fake_t::m_pushed ||
			    calls.size( ) != sizeof( expected ) / sizeof( expected[ 0 ] ) )
				return false;

			for( std::size_t index = 0; index < calls.size( ); ++index ) {
				if( calls[ index ].m_slot != expected[ index ].m_slot ||
				    calls[ index ].m_context != expected[ index ].m_context ||
				    calls[ index ].m_value != expected[ index ].m_value )
					return false;
			}

			return true;
		}

		// the panel, GameUI and console calls reach the running OS's slots with their first
		// argument. the stubs' numbers only name them here. on Linux every slot is one further.
		bool test_vgui_calls( ) {
			// a panel object answering at this OS's slots.
			constexpr std::size_t further = os::linux_build ? 1 : 0;
			fake_object_t         panels;
			panels.m_table[ 14 + further ] = reinterpret_cast< void* >( &note2< 1 > );
			panels.m_table[ 15 + further ] = reinterpret_cast< void* >( &note1< 2 > );
			panels.m_table[ 17 + further ] = reinterpret_cast< void* >( &note1< 3 > );
			panels.m_table[ 18 + further ] = reinterpret_cast< void* >( &note2< 4 > );
			panels.m_table[ 36 + further ] = reinterpret_cast< void* >( &note1< 5 > );

			char  name[]{ "CBaseModPanel" };
			void* number          = reinterpret_cast< void* >( std::uintptr_t{ 7 } );
			panels.m_results[ 2 ] = reinterpret_cast< void* >( std::uintptr_t{ 1 } );
			panels.m_results[ 3 ] = number;
			panels.m_results[ 4 ] = number;
			panels.m_results[ 5 ] = name;

			// each panel call passes the handle and returns the answer.
			auto*             panel  = reinterpret_cast< sdk::IPanel* >( &panels );
			const sdk::VPANEL handle = 7;
			panel->SetVisible( handle, true );
			bool passed = panels.called( 1, number );
			passed      = panel->IsVisible( handle ) && panels.called( 2, number ) && passed;
			passed      = panel->GetChildCount( handle ) == 7 && panels.called( 3, number ) && passed;
			passed      = panel->GetChild( handle, 2 ) == 7 && panels.called( 4, number ) && passed;
			passed      = panel->GetName( handle ) == name && panels.called( 5, number ) && passed;

			// the GameUI interface.
			fake_object_t vgui;
			vgui.m_table[ 1 + further ] = reinterpret_cast< void* >( &note1< 1 > );
			vgui.m_table[ 2 + further ] = reinterpret_cast< void* >( &note0< 2 > );
			vgui.m_results[ 1 ]         = number;
			auto* engine_vgui           = reinterpret_cast< sdk::IEngineVGui* >( &vgui );
			passed                          = engine_vgui->GetPanel( 7 ) == 7 && vgui.called( 1, number ) && passed;
			passed                          = !engine_vgui->IsGameUIVisible( ) && vgui.called( 2 ) && passed;
			passed                          = ( &engine_vgui->ShowConsole ).m_slot == &vgui.m_table[ 16 + further ] && passed;

			// the game console.
			fake_object_t stock;
			stock.m_table[ 3 + further ] = reinterpret_cast< void* >( &note0< 1 > );
			stock.m_table[ 5 + further ] = reinterpret_cast< void* >( &note0< 2 > );
			auto* console                = reinterpret_cast< sdk::IGameConsole* >( &stock );
			console->Hide( );
			passed = stock.called( 1 ) && passed;

			return !console->IsConsoleVisible( ) && stock.called( 2 ) && passed;
		}

		// what Steam called of a callback: 1 for an event, 2 for a call's result.
		class NotedCallback final : public sdk::CCallbackBase {
		public:
			void Run( void* data ) override {
				m_ran  = 1;
				m_data = data;
			}

			void Run( void* data, bool, std::uint64_t ) override {
				m_ran  = 2;
				m_data = data;
			}

			int GetCallbackSizeBytes( ) override {
				return 24;
			}

			int   m_ran{ };
			void* m_data{ };
		};

		// Steam's library calls a callback by its slots, whose order its compiler chose: the two Runs are the other way
		// round on Windows.
		bool test_steam_callback_slots( ) {
			constexpr std::size_t event_slot  = os::linux_build ? 0 : 1;
			constexpr std::size_t result_slot = os::linux_build ? 1 : 0;

			NotedCallback callback;
			int           data{ };
			call_virtual< void, void* >( &callback, event_slot, &data );
			const bool event = callback.m_ran == 1 && callback.m_data == &data;

			call_virtual< void, void*, bool, std::uint64_t >( &callback, result_slot, nullptr, false, 7 );
			const bool result = callback.m_ran == 2 && !callback.m_data;

			return event && result && call_virtual< int >( &callback, 2 ) == 24;
		}

		// the startup picture's names: the background in any of its
		// variants and the title, either slash and any case; nothing else.
		bool test_startup_picture_names( ) {
			// the two pictures, and names that are neither.
			const bool background = startup_picture_of( "materials/console/portal2_product_1_widescreen.vtf" ) ==
			                            startup_picture_t::background &&
			                        startup_picture_of( "MATERIALS\\Console\\portal2_product_2.VTF" ) ==
			                            startup_picture_t::background;
			const bool title = startup_picture_of( "materials/vgui/portal2logo.vtf" ) == startup_picture_t::title;
			const bool others =
			    startup_picture_of( "materials/console/startup_loading.vtf" ) == startup_picture_t::none &&
			    startup_picture_of( "materials/vgui/portal2logo.vtf.bak" ) == startup_picture_t::none &&
			    startup_picture_of( "materials/console/portal2_product_1/x.vtf" ) == startup_picture_t::none &&
			    startup_picture_of( "materials/console/portal2_product_.vtf" ) == startup_picture_t::none &&
			    startup_picture_of( "materials" ) == startup_picture_t::none &&
			    startup_picture_of( nullptr ) == startup_picture_t::none;

			return background && title && others;
		}

		constexpr test_t tests[]{
		    { "menu cursor step", test_menu_cursor_step },
		    { "menu cursor transitions", test_menu_cursor_transitions },
		    { "menu cursor screens", test_menu_cursor_screens },
		    { "menu cursor fail closed", test_menu_cursor_fail_closed },
		    { "input stack calls", test_input_stack_calls },
		    { "vgui calls", test_vgui_calls },
		    { "cm popup lines", test_cm_popup_lines },
		    { "cm popup wrap", test_cm_popup_wrap },
		    { "cm popup fail closed", test_cm_popup_fail_closed },
		    { "cm popup cheat session", test_cm_popup_cheat_session },
		    { "map from challenge lines", test_map_from_challenge_lines },
		    { "map from challenge wrap", test_map_from_challenge_wrap },
		    { "demo from map", test_demo_from_map },
		    { "noclip guard", test_noclip_guard },
		    { "steam callback slots", test_steam_callback_slots },
		    { "startup picture names", test_startup_picture_names },
		};
	}

	// frontend tests go here, in this file only.
	test_table_t frontend_tests( ) noexcept {
		return make_table( tests );
	}
}
