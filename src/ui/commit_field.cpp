#include "commit_field.h"

#include <RmlUi/Core.h>

#include <cstdlib>
#include <vector>

namespace p2sr {
	namespace {
		// whether a field was edited since its last commit lives on the
		// field itself, so a field a list rebuilds takes nothing stale along.
		constexpr const char* edited_attribute = "commit-edited";

		// one listener for every document, in the capture phase: it sees a
		// field's change before the field's own handler, and can hold it back.
		class CommitFields final : public Rml::EventListener {
		public:
			void ProcessEvent( Rml::Event& event ) override {
				Rml::Element* field = event.GetTargetElement( );
				if( !field || !field->HasAttribute( "commit" ) || event.GetParameter< bool >( "committed", false ) )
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

				if( change && !commit )
					event.StopImmediatePropagation( );
				// focus left after an edit: the handler gets the value now.
				if( !change && commit ) {
					const Rml::Dictionary parameters{ { "value", Rml::Variant( field->GetAttribute< Rml::String >( "value", "" ) ) },
					                                  { "linebreak", Rml::Variant( false ) },
					                                  { "committed", Rml::Variant( true ) } };
					field->DispatchEvent( Rml::EventId::Change, parameters );
				}
			}
		};
	}

	namespace {
		void commit_fields( Rml::Element* element, std::vector< Rml::Element* >& found ) {
			if( !element->IsVisible( ) )
				return;

			if( element->HasAttribute( "commit" ) )
				found.push_back( element );
			for( int index = 0; index < element->GetNumChildren( ); ++index )
				commit_fields( element->GetChild( index ), found );
		}
	}

	std::string probe_commit_fields( Rml::ElementDocument* document, const std::string& action ) {
		std::vector< Rml::Element* > fields;
		if( document )
			commit_fields( document, fields );

		std::string report;
		for( std::size_t index = 0; index < fields.size( ); ++index )
			report += "[p2sr] ui probe   field " + std::to_string( index ) + ": \"" + fields[ index ]->GetAttribute< Rml::String >( "value", "" ) + "\"\n";

		// "type <field> <text>" ends with Enter, "leave <field> <text>" by
		// taking the focus away; the text replaces the field's, a key at a time.
		const bool enter = action.rfind( "type ", 0 ) == 0;
		if( !enter && action.rfind( "leave ", 0 ) != 0 )
			return report;

		const std::size_t start = enter ? 5 : 6;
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
		else
			target->Blur( );
		report += std::string( "[p2sr] ui probe   " ) + ( enter ? "pressed Enter" : "left the field" ) + "; the next probe shows the value\n";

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
