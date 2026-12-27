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
		// the shown elements with the attribute that have a size, in document order.
		void clickable_elements( Rml::Element* element, std::vector< Rml::Element* >& found,
		                         const char* attribute = "data-event-click" ) {
			if( !element->IsVisible( ) )
				return;

			if( element->HasAttribute( attribute ) && element->GetBox( ).GetSize( Rml::BoxArea::Border ).x > 0.0f )
				found.push_back( element );

			for( int index = 0; index < element->GetNumChildren( ); ++index )
				clickable_elements( element->GetChild( index ), found, attribute );
		}

		// an element's centre on screen. Project maps a point of the screen into the element's layout. a tilted column is
		// seen in perspective, so the way back is searched: each step takes the map as flat around the last point.
		Rml::Vector2f screen_centre( Rml::Element* element ) {
			constexpr int steps{ 4 };

			const Rml::Vector2f centre = element->GetAbsoluteOffset( Rml::BoxArea::Border ) +
			                             element->GetBox( ).GetSize( Rml::BoxArea::Border ) * 0.5f;
			Rml::Vector2f point = centre;

			for( int step = 0; step < steps; ++step ) {
				// where the point, and a step right and down from it, land in the layout.
				Rml::Vector2f here  = point;
				Rml::Vector2f right = point + Rml::Vector2f{ 1.0f, 0.0f };
				Rml::Vector2f down  = point + Rml::Vector2f{ 0.0f, 1.0f };
				if( !element->Project( here ) || !element->Project( right ) || !element->Project( down ) )
					return centre;

				// how many of those steps reach the layout's centre?
				const Rml::Vector2f step_x      = right - here;
				const Rml::Vector2f step_y      = down - here;
				const Rml::Vector2f away        = centre - here;
				const float         determinant = step_x.x * step_y.y - step_y.x * step_x.y;
				if( determinant == 0.0f )
					return centre;

				point += { ( away.x * step_y.y - step_y.x * away.y ) / determinant,
				           ( step_x.x * away.y - away.x * step_x.y ) / determinant };
			}

			return point;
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

		wanted_t wanted_element( const std::string& action ) {
			// spaces don't count: "step(row.id,1)" is "step(row.id, 1)".
			wanted_t wanted{ };
			wanted.m_attribute = "data-event-click";
			wanted.m_action    = without_spaces( action );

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

			// "<start>*": any action that starts so.
			wanted.m_prefix = !wanted.m_action.empty( ) && wanted.m_action.back( ) == '*';
			if( wanted.m_prefix )
				wanted.m_action.pop_back( );

			return wanted;
		}

		bool matches( const Rml::Element* element, const wanted_t& wanted ) {
			const std::string found = without_spaces( element->GetAttribute< Rml::String >( wanted.m_attribute, "" ) );
			const bool        same  = wanted.m_prefix ? found.rfind( wanted.m_action, 0 ) == 0 : found == wanted.m_action;
			if( !same )
				return false;

			if( wanted.m_text.empty( ) )
				return true;

			const std::string content = lowercase( without_spaces( element->GetInnerRML( ) ) );

			return content.find( wanted.m_text ) != std::string::npos;
		}

		// what a probe does after its look: the element with m_action, clicked, or with m_notches the mouse
		// wheel turned over it.
		struct probe_action_t {
			std::string m_action;
			float       m_notches;
		};

		// "wheel <action> <notches>" turns the wheel, so a list scrolls; anything else is an action to click.
		probe_action_t probe_action( const std::string& click ) {
			if( click.rfind( "wheel ", 0 ) != 0 )
				return { click, 0.0f };

			const std::size_t last = click.find_last_of( ' ' );

			return { click.substr( 6, last > 6 ? last - 6 : 0 ),
			         static_cast< float >( std::atof( click.c_str( ) + last + 1 ) ) };
		}
	}

	bool UiBackend::clickable_centre( const std::string& screen, const std::string& action, std::size_t nth, float& x,
	                                  float& y ) {
		const screen_t* open = find_screen( screen );
		if( !m_context || !open )
			return false;

		if( !open->m_open || !open->m_document )
			return false;

		// where everything is now, and the elements it could be.
		m_context->Update( );

		const wanted_t               wanted = wanted_element( action );
		std::vector< Rml::Element* > clickable;
		clickable_elements( open->m_document, clickable, wanted.m_attribute );

		for( Rml::Element* element : clickable ) {
			if( !matches( element, wanted ) )
				continue;

			// not this one yet?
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

		if( document == m_toast_document )
			return "toasts";

		return document ? document->GetSourceURL( ) : "nothing";
	}

	// the document and the element under a point, for a report.
	std::string UiBackend::hit_name( Rml::Element* hit ) const {
		if( !hit )
			return document_name( nullptr ) + " ";

		return document_name( hit->GetOwnerDocument( ) ) + " " + hit->GetAddress( );
	}

	// a test run's look at what clicks reach. render thread, test runs only.
	void UiBackend::probe( const std::string& id, const std::string& click ) {
		const std::string input   = wants_input( ) ? "to the UI" : "to the game";
		const std::string screens = std::to_string( m_open_screens.load( std::memory_order_relaxed ) );
		const std::string backdrop =
		    m_render->backdrop_ready( ) ? "blurred in " + std::to_string( backdrop_us( ) ) + " us" : "none";
		std::string report = "[p2sr] ui probe " + id + ": input " + input + ", " + screens +
		                     " screens open, backdrop " + backdrop + "\n";

		m_context->Update( );

		// the documents shown, top first.
		for( int index = m_context->GetNumDocuments( ) - 1; index >= 0; --index ) {
			const Rml::ElementDocument* document = m_context->GetDocument( index );
			if( document->IsVisible( ) )
				report += "[p2sr] ui probe   shown: " + document_name( document ) + "\n";
		}

		// what the screen's clicks reach.
		const screen_t* screen = find_screen( id );
		if( !screen || !screen->m_open || !screen->m_document )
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

		const probe_action_t wanted = probe_action( click );
		std::size_t          reached{ };
		Rml::Vector2f        target{ -1.0f, -1.0f };
		bool                 target_reached{ };

		for( Rml::Element* element : clickable ) {
			// what is at its centre?
			const Rml::Vector2f centre = screen_centre( element );
			Rml::Element*       hit    = m_context->GetElementAtPoint( centre );
			const bool          inside = within( hit, element );
			reached += inside ? 1 : 0;

			const Rml::String action = element->GetAttribute< Rml::String >( "data-event-click", "" );
			const std::string result = inside ? "reached" : "blocked by " + hit_name( hit );
			report += "[p2sr] ui probe   " + action + ": " + result + "\n";

			// is it the one to act on? the first copy of the action the mouse reaches (a list's rows sit in
			// page order, not on screen), else the first.
			const bool asked  = !wanted.m_action.empty( ) && action == wanted.m_action;
			const bool better = !target_reached && ( target.x < 0.0f || inside );
			if( asked && better ) {
				target         = centre;
				target_reached = inside;
			}
		}

		report += "[p2sr] ui probe   " + std::to_string( reached ) + " of " + std::to_string( clickable.size( ) ) +
		          " clickable elements reached\n";
		report += probe_text_fields( screen.m_document, click );

		if( target.x < 0.0f )
			return;

		// act on the element where the mouse would.
		const int x = static_cast< int >( target.x );
		const int y = static_cast< int >( target.y );

		if( wanted.m_notches != 0.0f ) {
			report += "[p2sr] ui probe   turned the wheel over " + wanted.m_action + "\n";
			m_context->ProcessMouseMove( x, y, 0 );
			m_context->ProcessMouseWheel( wanted.m_notches, 0 );
		}
		else {
			report += "[p2sr] ui probe   clicked " + click + "\n";
			m_context->ProcessMouseMove( x, y, 0 );
			m_context->ProcessMouseButtonDown( 0, 0 );
			m_context->ProcessMouseButtonUp( 0, 0 );
		}
	}
}
