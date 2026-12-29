#include "ui_backend.h"

#include "callback.h"
#include "elements/commit_field.h"
#include "elements/find_field.h"
#include "os.h"
#include "screen_input.h"
#include "ui_backend_documents.h"

#include <RmlUi/Core.h>

// the UiBackend's input: which of the window's events the UI takes, on the
// window's thread, and handing them to the key capture, the shortcuts and
// RmlUi, on the presenting one.

namespace p2sr {
	// screen_input.h spells RmlUi's key identifiers without its headers.
	static_assert( ui_key::space == Rml::Input::KI_SPACE && ui_key::digit_0 == Rml::Input::KI_0 &&
	               ui_key::digit_9 == Rml::Input::KI_9 && ui_key::a == Rml::Input::KI_A &&
	               ui_key::v == Rml::Input::KI_V && ui_key::x == Rml::Input::KI_X && ui_key::z == Rml::Input::KI_Z &&
	               ui_key::numpad_0 == Rml::Input::KI_NUMPAD0 && ui_key::numpad_9 == Rml::Input::KI_NUMPAD9 &&
	               ui_key::numpad_enter == Rml::Input::KI_NUMPADENTER && ui_key::tab == Rml::Input::KI_TAB &&
	               ui_key::enter == Rml::Input::KI_RETURN && ui_key::escape == Rml::Input::KI_ESCAPE &&
	               ui_key::page_up == Rml::Input::KI_PRIOR && ui_key::page_down == Rml::Input::KI_NEXT &&
	               ui_key::end == Rml::Input::KI_END && ui_key::home == Rml::Input::KI_HOME &&
	               ui_key::up == Rml::Input::KI_UP && ui_key::down == Rml::Input::KI_DOWN &&
	               ui_key::left == Rml::Input::KI_LEFT && ui_key::right == Rml::Input::KI_RIGHT );

	namespace {
		// the keys that type a sign, the number pad's, the right-hand modifiers and the locks.
		int rml_sign_key( os::key_t key ) noexcept {
			using os::key_t;

			switch( key ) {
			case key_t::minus:
				return Rml::Input::KI_OEM_MINUS;
			case key_t::equals:
				return Rml::Input::KI_OEM_PLUS;
			case key_t::left_bracket:
				return Rml::Input::KI_OEM_4;
			case key_t::right_bracket:
				return Rml::Input::KI_OEM_6;
			case key_t::backslash:
				return Rml::Input::KI_OEM_5;
			case key_t::semicolon:
				return Rml::Input::KI_OEM_1;
			case key_t::apostrophe:
				return Rml::Input::KI_OEM_7;
			case key_t::comma:
				return Rml::Input::KI_OEM_COMMA;
			case key_t::period:
				return Rml::Input::KI_OEM_PERIOD;
			case key_t::slash:
				return Rml::Input::KI_OEM_2;
			case key_t::numpad_decimal:
				return Rml::Input::KI_DECIMAL;
			case key_t::numpad_enter:
				return Rml::Input::KI_NUMPADENTER;
			case key_t::numpad_add:
				return Rml::Input::KI_ADD;
			case key_t::numpad_subtract:
				return Rml::Input::KI_SUBTRACT;
			case key_t::numpad_multiply:
				return Rml::Input::KI_MULTIPLY;
			case key_t::numpad_divide:
				return Rml::Input::KI_DIVIDE;
			case key_t::right_shift:
				return Rml::Input::KI_RSHIFT;
			case key_t::right_control:
				return Rml::Input::KI_RCONTROL;
			case key_t::right_alt:
				return Rml::Input::KI_RMENU;
			case key_t::left_windows:
				return Rml::Input::KI_LWIN;
			case key_t::right_windows:
				return Rml::Input::KI_RWIN;
			case key_t::menu:
				return Rml::Input::KI_APPS;
			case key_t::caps_lock:
				return Rml::Input::KI_CAPITAL;
			case key_t::num_lock:
				return Rml::Input::KI_NUMLOCK;
			case key_t::scroll_lock:
				return Rml::Input::KI_SCROLL;
			case key_t::pause:
				return Rml::Input::KI_PAUSE;
			default:
				return Rml::Input::KI_UNKNOWN;
			}
		}

		// a number pad digit arrives as one only while Num Lock is on: without the bit a text field would move its
		// cursor instead.
		bool numpad_digit( os::key_t key ) noexcept {
			return ( key >= os::key_t::numpad_0 && key <= os::key_t::numpad_9 ) || key == os::key_t::numpad_decimal;
		}

		// is a text typed here? in a text field, or anywhere on a screen that takes all typing: the console, the chat.
		bool takes_typing( const Rml::Element* focus ) {
			if( text_field( focus ) )
				return true;

			const Rml::Element* document = focus ? focus->GetOwnerDocument( ) : nullptr;
			return document && document->HasAttribute( "data-event-textinput" );
		}

		// the one key that a screen wants again and again while it is held: <body held-key="f">, by key_named's names.
		bool screen_holds( const Rml::Element* focus, os::key_t key ) {
			const Rml::Element* document = focus ? focus->GetOwnerDocument( ) : nullptr;
			return document && key_named( document->GetAttribute< Rml::String >( "held-key", "" ) ) == key;
		}
	}

	int rml_key( os::key_t key ) noexcept {
		using os::key_t;
		const int value = static_cast< int >( key );

		// letters, digits and f1 to f12 follow each other in both.
		if( key >= key_t::a && key <= key_t::z )
			return Rml::Input::KI_A + ( value - static_cast< int >( key_t::a ) );

		if( key >= key_t::digit_0 && key <= key_t::digit_9 )
			return Rml::Input::KI_0 + ( value - static_cast< int >( key_t::digit_0 ) );

		if( key >= key_t::f1 && key <= key_t::f12 )
			return Rml::Input::KI_F1 + ( value - static_cast< int >( key_t::f1 ) );

		if( key >= key_t::numpad_0 && key <= key_t::numpad_9 )
			return Rml::Input::KI_NUMPAD0 + ( value - static_cast< int >( key_t::numpad_0 ) );

		// the others have a name of their own.
		switch( key ) {
		case key_t::up:
			return Rml::Input::KI_UP;
		case key_t::down:
			return Rml::Input::KI_DOWN;
		case key_t::left:
			return Rml::Input::KI_LEFT;
		case key_t::right:
			return Rml::Input::KI_RIGHT;
		case key_t::home:
			return Rml::Input::KI_HOME;
		case key_t::end:
			return Rml::Input::KI_END;
		case key_t::page_up:
			return Rml::Input::KI_PRIOR;
		case key_t::page_down:
			return Rml::Input::KI_NEXT;
		case key_t::insert:
			return Rml::Input::KI_INSERT;
		case key_t::delete_key:
			return Rml::Input::KI_DELETE;
		case key_t::backspace:
			return Rml::Input::KI_BACK;
		case key_t::tab:
			return Rml::Input::KI_TAB;
		case key_t::enter:
			return Rml::Input::KI_RETURN;
		case key_t::escape:
			return Rml::Input::KI_ESCAPE;
		case key_t::space:
			return Rml::Input::KI_SPACE;
		case key_t::shift:
			return Rml::Input::KI_LSHIFT;
		case key_t::control:
			return Rml::Input::KI_LCONTROL;
		case key_t::alt:
			return Rml::Input::KI_LMENU;
		case key_t::grave:
			return Rml::Input::KI_OEM_3;
		default:
			return rml_sign_key( key );
		}
	}

	bool capture_input( const os::input_event_t& event, ui_capture_t& capture ) noexcept {
		// nothing yet.
		capture.m_key_identifier = 0;
		capture.m_button         = -1;
		capture.m_wheel          = 0;

		switch( event.m_kind ) {
		case os::input_kind_t::key_down:
			capture.m_key_identifier = rml_key( event.m_key );

			return capture.m_key_identifier != Rml::Input::KI_UNKNOWN;
		case os::input_kind_t::mouse_down:
			capture.m_button = event.m_button;

			return event.m_button >= 0 && event.m_button <= 4;
		case os::input_kind_t::mouse_wheel:
			// m_wheel is positive away from the user: up.
			if( event.m_wheel > 0.0f )
				capture.m_wheel = -1;
			else if( event.m_wheel < 0.0f )
				capture.m_wheel = 1;

			return capture.m_wheel != 0;
		default:
			return false;
		}
	}

	namespace {
		// the first shown element with the id under element: rows built by data-for repeat an id, and data-if
		// hides all but one. one fading out (the theme's .reveal.hidden) counts as hidden already. it walks
		// the tree like GetElementById does, without allocating.
		Rml::Element* shown_element( Rml::Element* element, const char* id ) {
			if( !element || !element->IsVisible( ) || element->IsClassSet( ui_capture::hidden_class ) )
				return nullptr;

			if( element->GetId( ) == id )
				return element;

			const int children = element->GetNumChildren( );
			for( int index = 0; index < children; ++index ) {
				if( Rml::Element* found = shown_element( element->GetChild( index ), id ) )
					return found;
			}

			return nullptr;
		}
	}

	bool UiBackend::deliver_shortcut( const os::input_event_t& event ) const {
		const key_listener_fn_t listener = m_shortcut_listener.load( std::memory_order_acquire );
		const bool              down     = event.m_kind == os::input_kind_t::key_down;
		const bool              up       = event.m_kind == os::input_kind_t::key_up;
		if( !listener || ( !down && !up ) )
			return false;

		void* context = m_shortcut_listener_context.load( std::memory_order_relaxed );

		return listener( context, rml_key( event.m_key ), down );
	}

	input_route_t route_input( os::input_kind_t kind, bool wanted ) noexcept {
		if( wanted )
			return input_route_t::queue;

		if( kind == os::input_kind_t::mouse_move )
			return input_route_t::park;

		// a lost focus is rare, and RmlUi forgets the hover with it.
		return kind == os::input_kind_t::focus_lost ? input_route_t::queue : input_route_t::game;
	}

	bool overtaken( const os::input_event_t& event, const os::input_event_t& next ) noexcept {
		return event.m_kind == os::input_kind_t::mouse_move && next.m_kind == os::input_kind_t::mouse_move;
	}

	bool reaches_screens( const queued_input_t& input, const Rml::Element* focus ) {
		if( !input.m_repeat )
			return true;

		const os::key_t key = input.m_event.m_key;

		switch( key ) {
		case os::key_t::enter:
		case os::key_t::numpad_enter:
		case os::key_t::escape:
			return false;
		case os::key_t::space:
		case os::key_t::delete_key:
			return takes_typing( focus );
		case os::key_t::z:
			// no screen can redo, so a held Ctrl+Z undoes one step, also in a field that leaves it to its screen.
			if( input.m_event.m_modifiers & os::modifier_control )
				return false;

			break;
		default:
			break;
		}

		const bool acts = key == os::key_t::tab || ( key >= os::key_t::a && key <= os::key_t::z );
		return !acts || takes_typing( focus ) || screen_holds( focus, key );
	}

	// the back buffer can differ from the window's client area.
	void UiBackend::to_back_buffer( std::int32_t& x, std::int32_t& y ) const noexcept {
		std::int32_t client_width{ };
		std::int32_t client_height{ };
		if( !os::window_client_size( m_window, client_width, client_height ) )
			return;

		// without a size there is nothing to scale between.
		const bool no_client = client_width <= 0 || client_height <= 0;
		const bool no_buffer = m_width <= 0 || m_height <= 0;
		if( no_client || no_buffer )
			return;

		x = static_cast< std::int32_t >( static_cast< std::int64_t >( x ) * m_width / client_width );
		y = static_cast< std::int32_t >( static_cast< std::int64_t >( y ) * m_height / client_height );
	}

	bool UiBackend::push_input( const os::input_event_t& event ) noexcept {
		if( m_covered.load( std::memory_order_relaxed ) )
			return true;

		// a screen opening or closing right after a press sounds.
		if( event.m_kind == os::input_kind_t::key_down || event.m_kind == os::input_kind_t::mouse_down )
			m_sounds.note_press( ui_clock( ) );

		const bool wanted = wants_input( );
		const bool repeat = m_stale_keys.repeats( event );

		// a key held since before the open screens showed acts on none of them. it was the UI's to swallow
		// anyway, so the game loses nothing.
		if( m_stale_keys.drop( event ) && wanted )
			return true;

		// with a screen open the shortcut waits for the frame, after any key capture.
		if( !wanted && deliver_shortcut( event ) )
			return true;

		switch( route_input( event.m_kind, wanted ) ) {
		case input_route_t::game:
			return false;
		case input_route_t::park:
			m_parked_pointer.park( event.m_x, event.m_y );

			return false;
		case input_route_t::queue:
			break;
		}

		// the pointer left: a screen that opens later doesn't hover where it was.
		if( event.m_kind == os::input_kind_t::focus_lost )
			m_parked_pointer.clear( );

		// to the next frame: this thread only puts events in, the frame only takes them out.
		if( queued_input_t* queued = m_input.reserve( ) ) {
			*queued = { event, repeat };

			const bool has_place = event.m_kind == os::input_kind_t::mouse_move ||
			                       event.m_kind == os::input_kind_t::mouse_down ||
			                       event.m_kind == os::input_kind_t::mouse_up;
			if( has_place )
				to_back_buffer( queued->m_event.m_x, queued->m_event.m_y );

			m_input.publish( );
		}

		return wanted;
	}

	void UiBackend::apply_input( ) {
		// a screen just took input: the pointer is where it last moved before.
		std::int32_t x{ };
		std::int32_t y{ };
		if( wants_input( ) && m_parked_pointer.take( x, y ) ) {
			to_back_buffer( x, y );
			m_context->ProcessMouseMove( x, y, 0 );
		}

		// the window's events, in order.
		while( const queued_input_t* next = m_input.front( ) ) {
			const queued_input_t input = *next;
			m_input.pop( );

			const queued_input_t* following = m_input.front( );
			if( following && overtaken( input.m_event, following->m_event ) )
				continue;

			if( reaches_screens( input, m_context->GetFocusElement( ) ) )
				deliver_input( input.m_event );
		}

		// p2sr_test_pointer's steps, through the same path.
		if( m_pointer_pending.load( std::memory_order_acquire ) )
			take_test_steps( );

		if( !m_test_pointer.idle( ) )
			run_test_pointer( );
	}

	void UiBackend::take_test_steps( ) {
		const std::unique_lock lock{ m_command_mutex, std::try_to_lock };
		if( !lock.owns_lock( ) )
			return;

		for( test_pointer_step_t& step : m_pointer_steps )
			m_test_pointer.add( std::move( step ) );

		m_pointer_steps.clear( );
		m_pointer_pending.store( false, std::memory_order_release );
	}

	void UiBackend::run_test_pointer( ) {
		m_pointer_events.clear( );
		m_test_pointer.advance( ui_clock( ), m_pointer_events, member_callback< &UiBackend::clickable_centre >, this );

		const std::size_t count = m_pointer_events.size( );

		for( std::size_t index = 0; index < count; ++index ) {
			const bool last = index + 1 == count;
			if( last || !overtaken( m_pointer_events[ index ], m_pointer_events[ index + 1 ] ) )
				deliver_input( m_pointer_events[ index ] );
		}
	}

	Rml::Element* UiBackend::key_capture( ) const {
		for( const screen_t& screen : m_screens ) {
			if( !screen.m_open || !screen.m_document )
				continue;

			if( Rml::Element* element = shown_element( screen.m_document, ui_capture::element_id ) )
				return element;
		}

		return nullptr;
	}

	bool passes_capture( const ui_capture_t& capture, const Rml::Element& element ) {
		return capture.m_button == ui_mouse::right && element.HasAttribute( ui_capture::right_press_through );
	}

	bool UiBackend::deliver_capture( const os::input_event_t& event ) {
		// is it a press, and does an open screen capture those?
		ui_capture_t capture{ };
		if( !capture_input( event, capture ) )
			return false;

		Rml::Element* element = key_capture( );
		if( !element )
			return false;

		// a click on the capture's own buttons acts on them.
		if( capture.m_button >= 0 && within( m_context->GetHoverElement( ), element ) )
			return false;

		// a text field in the capture (the colour picker's) takes its own keys while it has the focus, and a
		// press outside ends its edit before the capture hears of it.
		Rml::Element* focus = m_context->GetFocusElement( );
		const bool    typed = text_field( focus ) && within( focus, element );
		if( typed && capture.m_key_identifier != 0 )
			return false;

		if( typed && capture.m_button >= 0 )
			focus->Blur( );

		// a menu that can move lets the right button through to what is under the mouse.
		if( passes_capture( capture, *element ) )
			press_button( event.m_button, static_cast< int >( event.m_modifiers ) );

		// the capture gets it instead of RmlUi.
		Rml::Dictionary parameters;
		parameters[ "key_identifier" ] = capture.m_key_identifier;
		parameters[ "button" ]         = capture.m_button;
		parameters[ "wheel" ]          = capture.m_wheel;
		element->DispatchEvent( ui_capture::event, parameters );

		return true;
	}

	void UiBackend::deliver_input( const os::input_event_t& event ) {
		// a key capture takes presses before RmlUi can act on them, and
		// the shortcuts and a screen's find field before the screens.
		if( deliver_capture( event ) || deliver_shortcut( event ) || find_field::deliver( *m_context, event ) )
			return;

		// the screens.
		const int  num_lock  = numpad_digit( event.m_key ) ? Rml::Input::KM_NUMLOCK : 0;
		const int  modifiers = static_cast< int >( event.m_modifiers ) | num_lock;
		const auto key       = static_cast< Rml::Input::KeyIdentifier >( rml_key( event.m_key ) );

		switch( event.m_kind ) {
		case os::input_kind_t::mouse_move:
			m_context->ProcessMouseMove( event.m_x, event.m_y, modifiers );
			break;
		case os::input_kind_t::mouse_down:
			press_button( event.m_button, modifiers );
			break;
		case os::input_kind_t::mouse_up:
			m_context->ProcessMouseButtonUp( event.m_button, modifiers );
			break;
		case os::input_kind_t::mouse_wheel:
			m_context->ProcessMouseWheel( Rml::Vector2f{ 0.0f, -event.m_wheel }, modifiers );
			break;
		case os::input_kind_t::key_down:
			m_context->ProcessKeyDown( key, modifiers );
			break;
		case os::input_kind_t::key_up:
			m_context->ProcessKeyUp( key, modifiers );
			break;
		case os::input_kind_t::text:
			m_context->ProcessTextInput( static_cast< Rml::Character >( event.m_character ) );
			break;
		case os::input_kind_t::focus_lost:
			m_context->ProcessMouseLeave( );
			break;
		}
	}

	void UiBackend::press_button( std::int32_t button, int modifiers ) {
		screen_t* top = top_screen( );
		m_context->ProcessMouseButtonDown( button, modifiers );

		if( !top )
			return;

		const Rml::Element*         focus    = m_context->GetFocusElement( );
		const Rml::ElementDocument* document = focus ? focus->GetOwnerDocument( ) : nullptr;

		// a click on nothing (beside a screen that doesn't fill the window) takes the focus off every document.
		const bool lost = !document;

		// a press on the screen under a drawer (pass-under) moves it there: its element still acts, and the
		// drawer stays in front until its owner closes it.
		const bool under_drawer = document != top->m_document && top->m_document->HasAttribute( "pass-under" );

		// the top screen keeps the focus, so its keys (Escape) still work.
		if( lost || under_drawer )
			top->m_document->Focus( );
	}
}
