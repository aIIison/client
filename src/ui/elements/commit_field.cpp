#include "commit_field.h"

#include "screen_input.h"
#include "text.h"

#include <RmlUi/Core.h>
#include <RmlUi/Core/ElementInstancer.h>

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

		// keys typed into a field are its own: a screen's shortcuts (the HUD
		// editor's Delete, its arrows) don't see them. on the field itself, after
		// its own handling.
		class FieldKeys final : public Rml::EventListener {
		public:
			void ProcessEvent( Rml::Event& event ) override {
				if( field_key( event.GetParameter< int >( "key_identifier", 0 ), false ).m_key == field_key_t::typing )
					event.StopPropagation( );
			}
		};

		// starts typing in a field, with its text selected.
		void focus_text( Rml::Element* field ) {
			field->Focus( true );
			field->GetContext( )->ProcessKeyDown( Rml::Input::KI_A, Rml::Input::KM_CTRL );
		}

		// the first commit field that shows in element.
		Rml::Element* field_in( Rml::Element* element ) {
			if( !element->IsVisible( ) )
				return nullptr;

			if( commit_field( element ) )
				return element;

			for( int index = 0; index < element->GetNumChildren( ); ++index ) {
				if( Rml::Element* found = field_in( element->GetChild( index ) ) )
					return found;
			}

			return nullptr;
		}

		// the number field of the row a click landed on; null when it was on a
		// control, or the row has none.
		Rml::Element* clicked_field( Rml::Element* element ) {
			for( ; element; element = element->GetParentNode( ) ) {
				// controls keep their own clicks.
				if( element->GetTagName( ) == "input" || element->GetTagName( ) == "number-slider" ||
				    element->HasAttribute( "data-event-click" ) || element->HasAttribute( "data-event-keycapture" ) )
					return nullptr;

				if( element->HasAttribute( "number-row" ) )
					return field_in( element );
			}

			return nullptr;
		}

		// what a change or a blur means for the field it happened in.
		field_event_t field_event( Rml::Event& event ) {
			if( event.GetId( ) != Rml::EventId::Change )
				return field_event_t::left;

			return event.GetParameter< bool >( "linebreak", false ) ? field_event_t::enter : field_event_t::typed;
		}

		// one listener for every document, in the capture phase, that sees each field's changes and blurs and sends
		// its commit when one ends an edit. RmlUi's change events can't be held back (they aren't interruptible), so
		// commit fields bind commit instead of change.
		class CommitFields final : public Rml::EventListener {
		public:
			void ProcessEvent( Rml::Event& event ) override {
				Rml::Element* field = event.GetTargetElement( );

				// a click on a number's row starts typing in its field.
				if( event.GetId( ) == Rml::EventId::Click ) {
					if( Rml::Element* clicked = clicked_field( field ) )
						focus_text( clicked );

					return;
				}

				// everything else is about commit fields only.
				if( !field || !commit_field( field ) )
					return;

				if( event.GetId( ) == Rml::EventId::Focus )
					keep_keys( *field );
				else if( event.GetId( ) == Rml::EventId::Keydown )
					key( *field, event );
				else
					edited( *field, field_event( event ) );
			}

		private:
			// the field's listener for its own keys, added once however often it gets the focus.
			static void keep_keys( Rml::Element& field ) {
				static FieldKeys keys;
				field.RemoveEventListener( Rml::EventId::Keydown, &keys );
				field.AddEventListener( Rml::EventId::Keydown, &keys );
			}

			static void edited( Rml::Element& field, field_event_t what ) {
				bool       unsaved = field.HasAttribute( edited_attribute );
				const bool commit  = commit_now( what, unsaved );

				if( unsaved )
					field.SetAttribute( edited_attribute, true );
				else
					field.RemoveAttribute( edited_attribute );

				if( commit )
					send( field, field.GetAttribute< Rml::String >( "value", "" ) );
			}

			static void send( Rml::Element& field, const Rml::String& value ) {
				const bool number = field.IsClassSet( "number" );
				field.DispatchEvent( "commit",
				                     { { "value", Rml::Variant( number ? typed_number( value ) : value ) } } );
			}

			static void key( Rml::Element& field, Rml::Event& event ) {
				const int            pressed = event.GetParameter< int >( "key_identifier", 0 );
				const field_action_t action  = field_key( pressed, field.HasAttribute( "data-event-step" ) );
				const bool           edited  = field.HasAttribute( edited_attribute );

				// RmlUi's field would keep it, so the screen gets it in the field's place.
				if( screen_undo( pressed, event.GetParameter< bool >( "ctrl_key", false ), edited ) ) {
					event.StopPropagation( );
					field.GetOwnerDocument( )->DispatchEvent( Rml::EventId::Keydown, event.GetParameters( ) );
					return;
				}

				// only leaving the field and stepping are handled here.
				if( action.m_key != field_key_t::cancel && action.m_key != field_key_t::stepped )
					return;

				// either one ends the edit.
				event.StopPropagation( );
				field.RemoveAttribute( edited_attribute );

				if( action.m_key == field_key_t::cancel ) {
					// nothing to set: the row shows its value again.
					// what was typed counts before the step does.
					if( edited )
						send( field, "" );

					field.Blur( );
					return;
				}

				if( edited )
					send( field, field.GetAttribute< Rml::String >( "value", "" ) );

				// a page key steps as Shift does.
				const bool shift = action.m_large || event.GetParameter< bool >( "shift_key", false );
				field.DispatchEvent(
				    "step", { { "direction", Rml::Variant( static_cast< int >( action.m_direction ) ) },
				              { "shift_key", Rml::Variant( shift ) },
				              { "alt_key", Rml::Variant( event.GetParameter< bool >( "alt_key", false ) ) } } );
			}
		};
	}

	void watch_commit_fields( Rml::ElementDocument* document ) {
		static CommitFields listener;

		if( !document )
			return;

		document->AddEventListener( Rml::EventId::Change, &listener, true );
		document->AddEventListener( Rml::EventId::Blur, &listener, true );
		document->AddEventListener( Rml::EventId::Focus, &listener, true );
		document->AddEventListener( Rml::EventId::Keydown, &listener, true );
		document->AddEventListener( Rml::EventId::Click, &listener, true );
	}

	field_action_t field_key( std::int32_t key, bool steps ) noexcept {
		switch( key ) {
		case ui_key::escape:
			return { field_key_t::cancel, 0, false };
		case ui_key::up:
		case ui_key::page_up:
			return { steps ? field_key_t::stepped : field_key_t::typing, 1, key == ui_key::page_up };
		case ui_key::down:
		case ui_key::page_down:
			return { steps ? field_key_t::stepped : field_key_t::typing, -1, key == ui_key::page_down };
		case ui_key::tab:
			return { field_key_t::passed, 0, false };
		default:
			return { key >= ui_key::f1 ? field_key_t::passed : field_key_t::typing, 0, false };
		}
	}

	bool screen_undo( std::int32_t key, bool control, bool edited ) noexcept {
		return key == ui_key::z && control && !edited;
	}

	// -- the UI probe --

	namespace {
		// every text field that shows in element, in order.
		void text_fields( Rml::Element* element, std::vector< Rml::Element* >& found ) {
			if( !element->IsVisible( ) )
				return;

			if( element->GetTagName( ) == "input" && element->GetAttribute< Rml::String >( "type", "" ) == "text" )
				found.push_back( element );

			for( int index = 0; index < element->GetNumChildren( ); ++index )
				text_fields( element->GetChild( index ), found );
		}

		// replaces a field's text a key at a time, and reports the text after each.
		std::string type_text( Rml::Element& field, const Rml::String& text ) {
			// empty it first.
			Rml::Context* context = field.GetContext( );
			field.Focus( );
			context->ProcessKeyDown( Rml::Input::KI_A, Rml::Input::KM_CTRL );
			context->ProcessKeyDown( Rml::Input::KI_BACK, 0 );

			// then a character at a time.
			std::string report;

			for( const char character : text ) {
				context->ProcessTextInput( static_cast< Rml::Character >( character ) );
				report += " \"" + field.GetAttribute< Rml::String >( "value", "" ) + "\"";
			}

			return report;
		}
	}

	std::string probe_text_fields( Rml::ElementDocument* document, const std::string& action ) {
		std::vector< Rml::Element* > fields;

		if( document )
			text_fields( document, fields );

		// what each one holds now.
		std::string report;

		for( std::size_t index = 0; index < fields.size( ); ++index )
			report += "[p2sr] ui probe   field " + std::to_string( index ) + ": \"" +
			          fields[ index ]->GetAttribute< Rml::String >( "value", "" ) + "\"\n";

		// is there something to type?
		const std::string verb  = action.substr( 0, action.find( ' ' ) );
		const bool        enter = verb == "type";
		if( !enter && verb != "leave" && verb != "keys" )
			return report;

		// which field, and the text after its number.
		const std::size_t start = verb.size( ) + 1;
		const std::size_t space = action.find( ' ', start );

		const std::size_t field = static_cast< std::size_t >( std::strtoul( action.c_str( ) + start, nullptr, 10 ) );
		if( field >= fields.size( ) )
			return report + "[p2sr] ui probe   no field " + std::to_string( field ) + "\n";

		Rml::Element&     target = *fields[ field ];
		const Rml::String text   = space == std::string::npos ? "" : action.substr( space + 1 );
		report += "[p2sr] ui probe   typing into field " + std::to_string( field ) + ":" + type_text( target, text ) +
		          "\n";

		// then the edit ends the way the verb says.
		const char* ending = "still in the field";

		if( enter ) {
			document->GetContext( )->ProcessKeyDown( Rml::Input::KI_RETURN, 0 );
			ending = "pressed Enter";
		}
		else if( verb == "leave" ) {
			target.Blur( );
			ending = "left the field";
		}

		report += std::string( "[p2sr] ui probe   " ) + ending + "; the next probe shows the value\n";

		return report;
	}

	// -- focus-field --

	namespace {
		class FocusField final : public Rml::Element {
		public:
			explicit FocusField( const Rml::String& tag ) : Rml::Element( tag ) {
			}

		protected:
			// the field may show only from this update on, so it is looked
			// for in the next one.
			void OnAttributeChange( const Rml::ElementAttributes& changed ) override {
				Rml::Element::OnAttributeChange( changed );

				if( changed.count( "on" ) != 0 )
					m_waiting = HasAttribute( "on" );
			}

			void OnUpdate( ) override {
				Rml::Element::OnUpdate( );

				if( !m_waiting )
					return;

				m_waiting = false;

				Rml::Element* around = GetParentNode( );
				Rml::Element* field  = around ? field_in( around ) : nullptr;
				if( field )
					focus_text( field );
			}

		private:
			bool m_waiting{ };
		};
	}

	void register_focus_field_element( ) {
		// never destroyed: the UI shuts down after this file's statics are gone.
		static auto* const instancer = new Rml::ElementInstancerGeneric< FocusField >;
		Rml::Factory::RegisterElementInstancer( "focus-field", instancer );
	}

}
