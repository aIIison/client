#include "ui_backend.h"

#include "elements/commit_field.h"
#include "text.h"
#include "ui_backend_documents.h"

#include <RmlUi/Core.h>

#include <algorithm>
#include <cstdlib>
#include <utility>

// what the game tests and ui_sandbox ask of the UiBackend: pictures, steps for
// the scripted pointer, where an element is, and what clicks reach.

namespace p2sr {
	void UiBackend::request_capture( const char* path, std::uint32_t delay_ms ) {
		if( !path || !path[ 0 ] )
			return;

		const std::lock_guard lock{ m_command_mutex };
		m_captures.push_back( { path, std::chrono::milliseconds{ delay_ms } } );
		m_capture_pending.store( true, std::memory_order_release );
	}

	void UiBackend::queue_test_pointer( std::vector< test_pointer_step_t > steps ) {
		const std::lock_guard lock{ m_command_mutex };

		for( test_pointer_step_t& step : steps )
			m_pointer_steps.push_back( std::move( step ) );

		m_pointer_pending.store( true, std::memory_order_release );
	}

	void UiBackend::request_probe( const char* screen, const char* click ) {
		if( !screen || !screen[ 0 ] )
			return;

		ui_command_t probe{ };
		probe.m_kind = ui_command_t::kind_t::probe;
		probe.m_name = screen;
		probe.m_text = click ? click : "";
		queue( std::move( probe ) );
	}

	bool UiBackend::probe_report( std::string& report ) {
		const std::lock_guard lock{ m_command_mutex };

		if( m_probe_report.empty( ) )
			return false;

		report.swap( m_probe_report );
		m_probe_report.clear( );

		return true;
	}

	namespace {
		void clickable_elements( Rml::Element* element, std::vector< Rml::Element* >& found,
		                         const char* attribute = "data-event-click" ) {
			if( !element->IsVisible( ) )
				return;

			if( element->HasAttribute( attribute ) && element->GetBox( ).GetSize( Rml::BoxArea::Border ).x > 0.0f )
				found.push_back( element );

			for( int index = 0; index < element->GetNumChildren( ); ++index )
				clickable_elements( element->GetChild( index ), found, attribute );
		}

		// an element's centre on screen: the layout's centre moved by the
		// element's transforms (a panel at translateY(-50%)). Project maps a
		// screen point into the layout, which for a 2D transform is affine,
		// so three points give the map to invert.
		Rml::Vector2f screen_centre( Rml::Element* element ) {
			const Rml::Vector2f centre = element->GetAbsoluteOffset( Rml::BoxArea::Border ) +
			                             element->GetBox( ).GetSize( Rml::BoxArea::Border ) * 0.5f;

			Rml::Vector2f origin{ 0.0f, 0.0f }, right{ 1.0f, 0.0f }, down{ 0.0f, 1.0f };
			if( !element->Project( origin ) || !element->Project( right ) || !element->Project( down ) )
				return centre;

			const Rml::Vector2f a = right - origin, b = down - origin, d = centre - origin;
			const float         determinant = a.x * b.y - b.x * a.y;
			if( determinant == 0.0f )
				return centre;

			return { ( d.x * b.y - b.x * d.y ) / determinant, ( a.x * d.y - d.x * a.y ) / determinant };
		}

		std::string without_spaces( std::string text ) {
			text.erase( std::remove( text.begin( ), text.end( ), ' ' ), text.end( ) );
			return text;
		}

		// what clickable_centre looks for.
		struct wanted_t {
			const char* m_attribute;  // the one that holds the action
			std::string m_action;
			std::string m_text;  // in the element's content, lowercase; empty for any
			bool        m_prefix;
		};

		wanted_t wanted_element( const char* action ) {
			// spaces don't count: "step(row.id,1)" is "step(row.id, 1)".
			wanted_t wanted{ "data-event-click", without_spaces( action ), { }, false };

			// "change:<action>": a text field by its change action instead.
			if( wanted.m_action.rfind( "change:", 0 ) == 0 ) {
				wanted.m_attribute = "data-event-change";
				wanted.m_action.erase( 0, 7 );
			}

			// "<action>~<text>": only elements whose content has that text (spaces
			// and case don't count), for list rows that share their action.
			const std::size_t tilde = wanted.m_action.find( '~' );
			if( tilde != std::string::npos ) {
				wanted.m_text = lowercase( wanted.m_action.substr( tilde + 1 ) );
				wanted.m_action.erase( tilde );
			}

			wanted.m_prefix = !wanted.m_action.empty( ) && wanted.m_action.back( ) == '*';
			if( wanted.m_prefix )
				wanted.m_action.pop_back( );

			return wanted;
		}

		bool matches( const Rml::Element* element, const wanted_t& wanted ) {
			const std::string found = without_spaces( element->GetAttribute< Rml::String >( wanted.m_attribute, "" ) );
			if( wanted.m_prefix ? found.rfind( wanted.m_action, 0 ) != 0 : found != wanted.m_action )
				return false;

			return wanted.m_text.empty( ) ||
			       lowercase( without_spaces( element->GetInnerRML( ) ) ).find( wanted.m_text ) != std::string::npos;
		}
	}

	bool UiBackend::clickable_centre( const char* screen, const char* action, std::size_t nth, float& x, float& y ) {
		const auto open = std::find_if( m_screens.begin( ), m_screens.end( ),
		                                [ & ]( const screen_t& entry ) { return entry.m_id == screen; } );
		if( !m_context || !action || open == m_screens.end( ) || !open->m_open || !open->m_document )
			return false;

		m_context->Update( );
		const wanted_t               wanted = wanted_element( action );
		std::vector< Rml::Element* > clickable;
		clickable_elements( open->m_document, clickable, wanted.m_attribute );

		for( Rml::Element* element : clickable ) {
			if( !matches( element, wanted ) )
				continue;

			if( nth > 0 ) {
				--nth;
				continue;
			}

			const Rml::Vector2f centre = screen_centre( element );
			x                          = centre.x;
			y                          = centre.y;

			return true;
		}

		return false;
	}

	std::string UiBackend::document_name( const Rml::ElementDocument* document ) const {
		for( const screen_t& screen : m_screens ) {
			if( screen.m_document == document )
				return screen.m_id + ( screen.m_open ? "" : " (closed)" );
		}

		for( const hud_t& element : m_hud ) {
			if( element.m_document == document )
				return "hud " + element.m_id + ( element.m_visible ? "" : " (hidden)" );
		}

		return document == m_toast_document ? "toasts" : document ? document->GetSourceURL( ) : "nothing";
	}

	// a test run's look at what clicks reach: the documents shown, top
	// first, then each clickable element of the screen and what the point
	// at its centre hits. render thread, test runs only.
	void UiBackend::probe( const std::string& id, const std::string& click ) {
		std::string report = "[p2sr] ui probe " + id + ": input " + ( wants_input( ) ? "to the UI" : "to the game" ) +
		                     ", " + std::to_string( m_open_screens.load( std::memory_order_relaxed ) ) +
		                     " screens open, backdrop " +
		                     ( m_render->backdrop_ready( ) ? "blurred in " + std::to_string( backdrop_us( ) ) + " us"
		                                                   : std::string( "none" ) ) +
		                     "\n";
		m_context->Update( );

		for( int index = m_context->GetNumDocuments( ) - 1; index >= 0; --index ) {
			const Rml::ElementDocument* document = m_context->GetDocument( index );
			if( document->IsVisible( ) )
				report += "[p2sr] ui probe   shown: " + document_name( document ) + "\n";
		}

		const auto screen = std::find_if( m_screens.begin( ), m_screens.end( ),
		                                  [ & ]( const screen_t& entry ) { return entry.m_id == id; } );
		if( screen == m_screens.end( ) || !screen->m_open || !screen->m_document )
			report += "[p2sr] ui probe   " + id + " isn't open\n";
		else
			probe_screen( *screen, click, report );

		const std::lock_guard lock{ m_command_mutex };
		m_probe_report += report;
	}

	// what a click at the centre of each clickable element lands on, then the
	// click or the turn of the wheel asked for.
	void UiBackend::probe_screen( const screen_t& screen, const std::string& click, std::string& report ) {
		std::vector< Rml::Element* > clickable;
		clickable_elements( screen.m_document, clickable );
		std::size_t   reached{ };
		Rml::Vector2f target{ -1.0f, -1.0f };
		bool          target_reached{ };

		// "wheel <action> <notches>" turns the mouse wheel over that
		// element instead of clicking it: a list scrolls.
		std::string action_wanted = click;
		float       notches{ };

		if( click.rfind( "wheel ", 0 ) == 0 ) {
			const std::size_t last = click.find_last_of( ' ' );
			action_wanted          = click.substr( 6, last > 6 ? last - 6 : 0 );
			notches                = static_cast< float >( std::atof( click.c_str( ) + last + 1 ) );
		}

		for( Rml::Element* element : clickable ) {
			const Rml::Vector2f centre = screen_centre( element );
			Rml::Element*       hit    = m_context->GetElementAtPoint( centre );
			const bool          inside = within( hit, element );
			reached += inside ? 1 : 0;
			const Rml::String action = element->GetAttribute< Rml::String >( "data-event-click", "" );
			report += "[p2sr] ui probe   " + action +
			          ( inside ? ": reached"
			                   : ": blocked by " + document_name( hit ? hit->GetOwnerDocument( ) : nullptr ) + " " +
			                         ( hit ? hit->GetAddress( ) : "" ) ) +
			          "\n";

			// the first copy of the action the mouse reaches (a list's
			// rows sit in page order, not on screen), else the first.
			if( !target_reached && !action_wanted.empty( ) && action == action_wanted &&
			    ( target.x < 0.0f || inside ) ) {
				target         = centre;
				target_reached = inside;
			}
		}

		report += "[p2sr] ui probe   " + std::to_string( reached ) + " of " + std::to_string( clickable.size( ) ) +
		          " clickable elements reached\n";
		report += probe_text_fields( screen.m_document, click );

		// the element with that action, clicked where the mouse would.
		if( target.x >= 0.0f && notches != 0.0f ) {
			report += "[p2sr] ui probe   turned the wheel over " + action_wanted + "\n";
			m_context->ProcessMouseMove( static_cast< int >( target.x ), static_cast< int >( target.y ), 0 );
			m_context->ProcessMouseWheel( notches, 0 );
		}
		else if( target.x >= 0.0f ) {
			report += "[p2sr] ui probe   clicked " + click + "\n";
			m_context->ProcessMouseMove( static_cast< int >( target.x ), static_cast< int >( target.y ), 0 );
			m_context->ProcessMouseButtonDown( 0, 0 );
			m_context->ProcessMouseButtonUp( 0, 0 );
		}
	}
}
