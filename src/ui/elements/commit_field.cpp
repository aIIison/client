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

		// so does whether Left and Right step its number.
		constexpr const char* sideways_attribute = "steps-sideways";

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
				const int pressed = event.GetParameter< int >( "key_identifier", 0 );
				if( field_key( pressed, false, false ).m_key == field_key_t::typing )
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

				// a click on a number's row starts typing in its field, or steps it with Left and Right.
				if( event.GetId( ) == Rml::EventId::Click ) {
					if( Rml::Element* clicked = clicked_field( field ) ) {
						focus_text( clicked );
						clicked->SetAttribute( sideways_attribute, true );
					}
					else if( field && commit_field( field ) )
						field->RemoveAttribute( sideways_attribute );

					return;
				}

				if( event.GetId( ) == Rml::EventId::Mouseover ) {
					let_go( field );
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
			// the mouse is on another row than the one it clicked: a field nobody typed in there leaves the keys to the
			// screen again.
			static void let_go( Rml::Element* under ) {
				Rml::Element* const field = under ? under->GetContext( )->GetFocusElement( ) : nullptr;
				if( !field || !field->HasAttribute( sideways_attribute ) )
					return;

				const Rml::Element* const row = number_row( under );
				if( row && row != number_row( field ) )
					field->Blur( );
			}

			// the field's listener for its own keys, added once however often it gets the focus.
			static void keep_keys( Rml::Element& field ) {
				static FieldKeys keys;
				field.RemoveEventListener( Rml::EventId::Keydown, &keys );
				field.AddEventListener( Rml::EventId::Keydown, &keys );
			}

			static void edited( Rml::Element& field, field_event_t what ) {
				bool       unsaved = field.HasAttribute( edited_attribute );
				const bool commit  = commit_now( what, unsaved );
				field.RemoveAttribute( sideways_attribute );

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
				const field_action_t action  = field_key( pressed, field.HasAttribute( "data-event-step" ),
				                                          field.HasAttribute( sideways_attribute ) );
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

	Rml::Element* number_row( Rml::Element* element ) {
		while( element && !element->HasAttribute( "number-row" ) )
			element = element->GetParentNode( );

		return element;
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
		document->AddEventListener( Rml::EventId::Mouseover, &listener, true );
	}

	field_action_t field_key( std::int32_t key, bool steps, bool sideways ) noexcept {
		switch( key ) {
		case ui_key::left:
		case ui_key::right:
			return { steps && sideways ? field_key_t::stepped : field_key_t::typing, key == ui_key::left ? -1 : 1, false };
		case ui_key::escape:
			return { field_key_t::cancel, 0, false };
		case ui_key::up:
		case ui_key::page_up:
			return { steps ? field_key_t::stepped : field_key_t::typing, 1, key == ui_key::page_up };
		case ui_key::down:
		case ui_key::page_down:
			return { steps ? field_key_t::stepped : field_key_t::typing, -1, key == ui_key::page_down };
		default:
			return { key >= ui_key::f1 ? field_key_t::passed : field_key_t::typing, 0, false };
		}
	}

	bool screen_undo( std::int32_t key, bool control, bool edited ) noexcept {
		return key == ui_key::z && control && !edited;
	}

	// -- Tab, and Enter where it ends the typing --

	bool text_field( const Rml::Element* element ) {
		return element && element->GetTagName( ) == "input";
	}

	namespace {
		// where RmlUi's Tab goes from an element: a text field, or what a mod's page gives the focus to (tab-index:
		// auto). null for none.
		Rml::Element* next_stop( Rml::Element* from, bool back ) {
			return from->GetOwnerDocument( )->FindNextTabElement( from, !back );
		}

		// on to the next one, or out of the only one. an open popover keeps the keys to its own fields.
		void leave_field( Rml::Element* field, bool back ) {
			const Rml::String   popover = Rml::String{ "#" } + ui_capture::element_id;
			Rml::Element* const inside  = field->Closest( popover );
			Rml::Element* const first   = next_stop( field, back );
			Rml::Element*       next    = first;

			// once round the page at most.
			while( next && next->Closest( popover ) != inside ) {
				next = next_stop( next, back );

				if( next == first )
					next = nullptr;
			}

			if( !next || next == field ) {
				field->Blur( );
				return;
			}

			if( text_field( next ) )
				focus_text( next );
			else
				next->Focus( true );

			next->ScrollIntoView( { Rml::ScrollAlignment::Nearest, Rml::ScrollAlignment::Nearest,
			                        Rml::ScrollBehavior::Smooth, Rml::ScrollParentage::Closest } );
		}

		// one listener for every document. a field's Tab is taken before anyone else sees it (capture phase). anywhere
		// else the screen has had it (bubble phase), and only what RmlUi does is still to come.
		class FieldKeyRules final : public Rml::EventListener {
		public:
			void ProcessEvent( Rml::Event& event ) override {
				Rml::Element* const target = event.GetTargetElement( );

				if( event.GetId( ) == Rml::EventId::Change )
					changed( target, event );
				else if( event.GetParameter< int >( "key_identifier", 0 ) == ui_key::tab )
					tab( target, event );
			}

		private:
			// RmlUi's field keeps Enter to itself: only its change event tells of it.
			static void changed( Rml::Element* target, const Rml::Event& event ) {
				if( event.GetParameter< bool >( "linebreak", false ) && target->HasAttribute( "leave-on-enter" ) )
					target->Blur( );
			}

			static void tab( Rml::Element* target, Rml::Event& event ) {
				const bool seen = event.GetPhase( ) != Rml::EventPhase::Capture;
				const bool back = event.GetParameter< bool >( "shift_key", false );

				if( text_field( target ) ) {
					event.StopPropagation( );
					leave_field( target, back );
				}
				else if( seen && starts_typing( target, back ) )
					event.StopPropagation( );
			}

			// would RmlUi's Tab start typing in a field, from something that isn't a stop itself?
			static bool starts_typing( Rml::Element* from, bool back ) {
				return from->GetComputedValues( ).tab_index( ) != Rml::Style::TabIndex::Auto &&
				       text_field( next_stop( from, back ) );
			}
		};
	}

	void watch_field_keys( Rml::ElementDocument* document ) {
		static FieldKeyRules listener;

		if( !document )
			return;

		document->AddEventListener( Rml::EventId::Keydown, &listener, true );
		document->AddEventListener( Rml::EventId::Keydown, &listener );
		document->AddEventListener( Rml::EventId::Change, &listener );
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
