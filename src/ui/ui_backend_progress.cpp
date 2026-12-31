#include "toast_stack.h"
#include "ui_backend.h"

#include <RmlUi/Core.h>

#include <algorithm>

// what goes on for longer (Ui::progress): a tab at the top edge, over every screen, in the toasts' document.

namespace p2sr {
	void UiBackend::show_progress( const std::string& text, float share ) {
		m_progress       = text;
		m_progress_share = std::clamp( share, 0.0f, 1.0f );

		// one that ends keeps its last text while it fades.
		if( m_progress_shown && !text.empty( ) )
			fill_progress( true );
	}

	// it comes with the first screen, and leaves with the last.
	void UiBackend::follow_progress( ) {
		const bool wanted = !m_progress.empty( ) && wants_input( );
		if( wanted == m_progress_shown || !m_toast_document )
			return;

		if( wanted )
			fill_progress( false );

		m_toast_document->GetElementById( "progress" )->SetClass( "shown", wanted );
		m_progress_shown = wanted;
	}

	void UiBackend::fill_progress( bool glide ) {
		Rml::Element* text = m_toast_document->GetElementById( "progress-text" );
		text->SetInnerRML( Rml::StringUtilities::EncodeRml( m_progress ) );

		Rml::Element*       bar = m_toast_document->GetElementById( "progress-fill" );
		const Rml::Property width( m_progress_share * 100.0f, Rml::Unit::PERCENT );

		if( glide )
			bar->Animate( Rml::PropertyId::Width, width, toast_stack::move_seconds,
			              Rml::Tween{ Rml::Tween::Quadratic, Rml::Tween::Out } );
		else
			bar->SetProperty( Rml::PropertyId::Width, width );
	}
}
