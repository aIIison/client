#include "commit_field.h"

#include <RmlUi/Core.h>

#include <cstdlib>
#include <vector>

namespace p2sr {
	namespace {
		// whether a field was edited since its last commit lives on the
		// field itself, so a field a list rebuilds takes nothing stale along.
		constexpr const char* edited_attribute = "commit-edited";

		// a commit field is one that binds the commit event.
		bool commit_field( const Rml::Element* element ) {
			return element->HasAttribute( "data-event-commit" );
		}

		// one listener for every document, in the capture phase, that sees
		// each field's changes and blurs and sends its commit when one ends
		// an edit. RmlUi's change events can't be held back (they aren't
		// interruptible), so commit fields bind commit instead of change.
		class CommitFields final : public Rml::EventListener {
		public:
			void ProcessEvent( Rml::Event& event ) override {
				Rml::Element* field = event.GetTargetElement( );
				if( !field || !commit_field( field ) )
					return;

				const bool          change = event.GetId( ) == Rml::EventId::Change;
				const field_event_t what   = !change                                            ? field_event_t::left
				                             : event.GetParameter< bool >( "linebreak", false ) ? field_event_t::enter
				                                                                                : field_event_t::typed;
				bool                edited = field->HasAttribute( edited_attribute );
				const bool          commit = commit_now( what, edited );
				if( edited )
					field->SetAttribute( edited_attribute, true );
				else
					field->RemoveAttribute( edited_attribute );

				if( commit )
					field->DispatchEvent( "commit", { { "value", Rml::Variant( field->GetAttribute< Rml::String >( "value", "" ) ) } } );
			}
		};
	}

	namespace {
		void text_fields( Rml::Element* element, std::vector< Rml::Element* >& found ) {
			if( !element->IsVisible( ) )
				return;

			if( element->GetTagName( ) == "input" && element->GetAttribute< Rml::String >( "type", "" ) == "text" )
				found.push_back( element );
			for( int index = 0; index < element->GetNumChildren( ); ++index )
				text_fields( element->GetChild( index ), found );
		}
	}

	std::string probe_text_fields( Rml::ElementDocument* document, const std::string& action ) {
		std::vector< Rml::Element* > fields;
		if( document )
			text_fields( document, fields );

		std::string report;
		for( std::size_t index = 0; index < fields.size( ); ++index )
			report += "[p2sr] ui probe   field " + std::to_string( index ) + ": \"" + fields[ index ]->GetAttribute< Rml::String >( "value", "" ) + "\"\n";

		// "type <field> <text>" ends with Enter, "leave <field> <text>" by
		// taking the focus away, "keys <field> <text>" not at all; the text
		// replaces the field's, a key at a time.
		const std::string verb  = action.substr( 0, action.find( ' ' ) );
		const bool        enter = verb == "type";
		if( !enter && verb != "leave" && verb != "keys" )
			return report;

		const std::size_t start = verb.size( ) + 1;
		const std::size_t space = action.find( ' ', start );
		const std::size_t field = static_cast< std::size_t >( std::strtoul( action.c_str( ) + start, nullptr, 10 ) );
		if( field >= fields.size( ) )
			return report + "[p2sr] ui probe   no field " + std::to_string( field ) + "\n";

		Rml::Element*     target  = fields[ field ];
		Rml::Context*     context = document->GetContext( );
		const Rml::String text    = space == std::string::npos ? "" : action.substr( space + 1 );
		target->Focus( );
		context->ProcessKeyDown( Rml::Input::KI_A, Rml::Input::KM_CTRL );
		context->ProcessKeyDown( Rml::Input::KI_BACK, 0 );
		report += "[p2sr] ui probe   typing into field " + std::to_string( field ) + ":";
		for( const char character : text ) {
			context->ProcessTextInput( static_cast< Rml::Character >( character ) );
			report += " \"" + target->GetAttribute< Rml::String >( "value", "" ) + "\"";
		}
		report += "\n";
		if( enter )
			context->ProcessKeyDown( Rml::Input::KI_RETURN, 0 );
		else if( verb == "leave" )
			target->Blur( );
		report += "[p2sr] ui probe   " + std::string( enter ? "pressed Enter" : verb == "leave" ? "left the field"
		                                                                                        : "still in the field" ) +
		          "; the next probe shows the value\n";

		return report;
	}

	void watch_commit_fields( Rml::ElementDocument* document ) {
		static CommitFields listener;
		if( !document )
			return;

		document->AddEventListener( Rml::EventId::Change, &listener, true );
		document->AddEventListener( Rml::EventId::Blur, &listener, true );
	}
}
