#include "ui_sounds.h"

#include "ui_backend.h"

#include <RmlUi/Core.h>

#include <cstring>

namespace p2sr {

	namespace {
		// the stock menus' own sounds where they have one (the main menu's
		// focus, accept, back and invalid), the rest from the game's other
		// UI sounds; the wiki's Settings page lists them.
		constexpr const char* sound_files[ ui_sound_count ]{
		    "ui/menu_invalid.wav",               // error
		    "ui/beepclear.wav",                  // success
		    "ui/menu_back.wav",                  // back
		    "ui/ui_menu_flip_single_01.wav",     // toggle_on
		    "ui/ui_menu_flip_single_02.wav",     // toggle_off
		    "ui/menu_accept.wav",                // click
		    "ui/move.wav",                       // step
		    "ui/ui_coop_hud_activate_01.wav",    // open
		    "ui/ui_coop_hud_deactivate_01.wav",  // close
		    "ui/menu_focus.wav",                 // hover
		};

		constexpr const char* sound_names[ ui_sound_count ]{ "error", "success", "back", "toggle_on", "toggle_off", "click", "step", "open", "close", "hover" };

		// the click actions that leave or cancel.
		constexpr const char* back_actions[]{ "back", "close", "cancel", "cancel_reset", "cancel_download", "leave" };

		// the ones that step a value: a number's - and +, the playback bar's
		// speed and seek, a choice turned through.
		constexpr const char* step_actions[]{ "speed", "seek", "rotate" };

		// whether the action's name (up to its '(') is name.
		bool named( const char* action, std::size_t length, const char* name ) noexcept {
			return std::strlen( name ) == length && std::strncmp( action, name, length ) == 0;
		}

		// the element itself or the nearest one around it with a click action.
		// A screen's body hearing every click (the pause menu's) is no
		// control: it sounds as nothing.
		Rml::Element* clickable( Rml::Element* element ) {
			for( ; element && element != element->GetOwnerDocument( ); element = element->GetParentNode( ) ) {
				if( element->HasAttribute( "data-event-click" ) )
					return element;
			}

			return nullptr;
		}

		// the switch a clickable element is, or the first it holds (a
		// setting row, the HUD editor's labelled switch); null for none.
		Rml::Element* toggle_of( Rml::Element* element ) {
			if( element->IsClassSet( "toggle" ) )
				return element;

			Rml::ElementList toggles;
			element->GetElementsByClassName( toggles, "toggle" );

			return toggles.empty( ) ? nullptr : toggles.front( );
		}

		// the seconds from one of UiSounds' times to at; a very long time when it never was.
		double seconds_since( const std::atomic< std::uint32_t >& last, std::uint32_t at ) noexcept {
			const std::uint32_t then = last.load( std::memory_order_relaxed );
			return then == 0 || then > at ? 1e9 : ( at - then ) / 1000.0;
		}

		// hovers and clicks anywhere in the context, heard as they bubble up to its root. a click's handlers only
		// queue their events for the game thread, so a switch still shows the state from before the click here.
		class SoundListener final : public Rml::EventListener {
		public:
			explicit SoundListener( UiSounds& sounds ) : m_sounds{ sounds } {
			}

			void ProcessEvent( Rml::Event& event ) override {
				if( !m_sounds.enabled( ) )
					return;

				Rml::Element* element = clickable( event.GetTargetElement( ) );
				if( event.GetId( ) == Rml::EventId::Mousemove )
					hover( element );
				else if( element )
					click( element );
			}

			void OnDetach( Rml::Element* ) override {
				m_hovered = nullptr;
			}

		private:
			// only reaching a new clickable element sounds, not moving within it or across its children.
			void hover( Rml::Element* element ) {
				if( element == m_hovered )
					return;

				m_hovered = element;

				if( element )
					m_sounds.request( ui_sound_t::hover, ui_clock( ) );
			}

			// its sound depends on what it does, and for a switch on how it stands.
			void click( Rml::Element* element ) {
				// it can't act now: the click only says why.
				if( element->IsClassSet( "greyed" ) ) {
					m_sounds.request( ui_sound_t::error, ui_clock( ) );
					return;
				}

				const Rml::String   action = element->GetAttribute< Rml::String >( "data-event-click", "" );
				const Rml::Element* toggle = toggle_of( element );
				const bool          on     = toggle && toggle->IsClassSet( "on" );
				m_sounds.request( click_sound( action.c_str( ), toggle != nullptr, on ), ui_clock( ) );
			}

			UiSounds&     m_sounds;
			Rml::Element* m_hovered{ };
		};
	}

	const char* ui_sound_file( ui_sound_t sound ) noexcept {
		const auto index = static_cast< std::size_t >( sound );
		return index < ui_sound_count ? sound_files[ index ] : "";
	}

	const char* ui_sound_name( ui_sound_t sound ) noexcept {
		const auto index = static_cast< std::size_t >( sound );
		return index < ui_sound_count ? sound_names[ index ] : "";
	}

	ui_sound_t click_sound( const char* action, bool toggle, bool on ) noexcept {
		if( toggle )
			return on ? ui_sound_t::toggle_off : ui_sound_t::toggle_on;

		if( !action )
			return ui_sound_t::click;

		// the action's name, up to its '('.
		const char*       open   = std::strchr( action, '(' );
		const std::size_t length = open ? static_cast< std::size_t >( open - action ) : std::strlen( action );

		for( const char* name : back_actions ) {
			if( named( action, length, name ) )
				return ui_sound_t::back;
		}

		// a tool's own close, the console's action('close').
		if( open && std::strstr( open, "'close'" ) )
			return ui_sound_t::back;

		// step, option_step, map_step.
		if( length >= 4 && std::strncmp( action + length - 4, "step", 4 ) == 0 )
			return ui_sound_t::step;

		for( const char* name : step_actions ) {
			if( named( action, length, name ) )
				return ui_sound_t::step;
		}

		return ui_sound_t::click;
	}

	bool first_sound( std::uint32_t pending, ui_sound_t& sound ) noexcept {
		for( std::size_t index = 0; index < ui_sound_count; ++index ) {
			if( pending & ( 1u << index ) ) {
				sound = static_cast< ui_sound_t >( index );
				return true;
			}
		}

		return false;
	}

	UiSounds::UiSounds( )  = default;
	UiSounds::~UiSounds( ) = default;

	void UiSounds::request( ui_sound_t sound, double now ) noexcept {
		if( !enabled( ) )
			return;

		const std::uint32_t at = milliseconds( now );

		switch( sound ) {
		case ui_sound_t::hover:
			// sweeping down a list doesn't rattle.
			if( seconds_since( m_last_hover, at ) < hover_interval )
				return;

			m_last_hover.store( at, std::memory_order_relaxed );
			break;
		case ui_sound_t::open:
		case ui_sound_t::close:
			// only for a player who just pressed something that made no sound of its own.
			if( seconds_since( m_last_press, at ) > screen_input_window ||
			    seconds_since( m_last_action, at ) < screen_after_action )
				return;

			break;
		default:
			m_last_action.store( at, std::memory_order_relaxed );
			break;
		}

		m_pending.fetch_or( 1u << static_cast< std::uint32_t >( sound ), std::memory_order_release );
	}

	void UiSounds::play_pending( ) {
		if( m_pending.load( std::memory_order_relaxed ) == 0 )
			return;

		// what was asked for is gone from here on, played or not.
		ui_sound_t sound{ };
		if( !first_sound( m_pending.exchange( 0, std::memory_order_acquire ), sound ) )
			return;

		const play_fn_t player = m_player.load( std::memory_order_acquire );
		if( !player || !enabled( ) || volume( ) <= 0.0f )
			return;

		player( m_context.load( std::memory_order_relaxed ), sound, ui_sound_file( sound ), volume( ) );
	}

	void UiSounds::listen( Rml::Context* context ) {
		if( !context )
			return;

		m_listener = std::make_unique< SoundListener >( *this );
		context->AddEventListener( "mousemove", m_listener.get( ) );
		context->AddEventListener( "click", m_listener.get( ) );
	}
}
