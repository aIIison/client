#include "find_field.h"

#include "screen_input.h"

#include <RmlUi/Core.h>

namespace p2sr::find_field {
	namespace {
		// is this a find field with text in it?
		bool filled( const Rml::Element* element ) {
			return element && element->HasAttribute( attribute ) &&
			       !element->GetAttribute< Rml::String >( "value", "" ).empty( );
		}

		// the first find field that shows; a part that fades out (the theme's
		// hidden class) is gone already.
		Rml::Element* shown_field( Rml::Element* element ) {
			if( !element || !element->IsVisible( ) || element->IsClassSet( ui_capture::hidden_class ) )
				return nullptr;

			if( element->HasAttribute( attribute ) )
				return element;

			for( int index = 0; index < element->GetNumChildren( ); ++index ) {
				if( Rml::Element* found = shown_field( element->GetChild( index ) ) )
					return found;
			}

			return nullptr;
		}
	}

	action_t action_for( const os::input_event_t& event, bool filled ) noexcept {
		if( event.m_kind != os::input_kind_t::key_down )
			return action_t::none;

		if( event.m_key == os::key_t::f && ( event.m_modifiers & os::modifier_control ) )
			return action_t::focus;

		return event.m_key == os::key_t::escape && filled ? action_t::clear : action_t::none;
	}

	bool deliver( Rml::Context& context, const os::input_event_t& event ) {
		Rml::Element*  focused = context.GetFocusElement( );
		const action_t action  = action_for( event, filled( focused ) );
		if( action == action_t::none )
			return false;

		// Ctrl+F goes to the screen's find field, if it has one.
		if( action == action_t::focus ) {
			Rml::Element* field = shown_field( focused ? focused->GetOwnerDocument( ) : nullptr );
			if( !field )
				return false;

			field->Focus( true );
		}

		// both select the whole text, and Escape then deletes it.
		context.ProcessKeyDown( Rml::Input::KI_A, Rml::Input::KM_CTRL );

		if( action == action_t::clear )
			context.ProcessKeyDown( Rml::Input::KI_BACK, 0 );

		return true;
	}
}
