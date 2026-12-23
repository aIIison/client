#include "ui_backend.h"

#include "elements/commit_field.h"
#include "ui_backend_documents.h"

#include <RmlUi/Core.h>

#include <algorithm>
#include <memory>
#include <utility>

// the UiBackend's screens: loading their documents, showing and hiding them,
// their fades (and when the HUD's end), who gets the pointer, and the
// stylesheets mods add.

namespace p2sr {
	// a screen's document loads the first time it opens and stays loaded,
	// hidden, once it closes (RmlUi leaves hidden documents alone).
	void UiBackend::load( screen_t& screen ) {
		if( screen.m_document )
			return;

		screen.m_document = m_context->LoadDocument( screen.m_path );

		// its screen's id, so a document added as several screens (the game
		// options pages) can style each one: body[p2sr-screen=...].
		if( screen.m_document )
			screen.m_document->SetAttribute( "p2sr-screen", screen.m_id );

		screen.m_style = adopt( screen.m_document );
		watch_commit_fields( screen.m_document );
	}

	void UiBackend::open_screen( const std::string& id ) {
		for( screen_t& screen : m_screens ) {
			if( screen.m_id != id )
				continue;

			load( screen );

			if( screen.m_document && !screen.m_open ) {
				show_screen( screen );
				return;
			}

			break;
		}

		// unknown or unloadable: undo the optimistic count.
		m_open_screens.fetch_sub( 1, std::memory_order_relaxed );
	}

	// --- screen fades ---
	// a fading screen's document carries the render interface's fade filter:
	// RmlUi draws it into a layer, which is composited with the screen's
	// opacity of the moment. nothing is restyled or rebuilt while it fades,
	// and a screen that isn't fading carries no filter and costs nothing.
	namespace {
		class FadeFilter final : public Rml::Filter {
		public:
			Rml::CompiledFilter CompileFilter( Rml::Element* element ) const override {
				return element->GetRenderManager( )->CompileFilter(
				    D3d9RenderInterface::fade_filter,
				    Rml::Dictionary{ { "document", Rml::Variant( static_cast< void* >( element ) ) } } );
			}
		};

		class FadeFilterInstancer final : public Rml::FilterInstancer {
		public:
			Rml::SharedPtr< Rml::Filter > InstanceFilter( const Rml::String&,
			                                              const Rml::PropertyDictionary& ) override {
				static const Rml::SharedPtr< Rml::Filter > filter = std::make_shared< FadeFilter >( );
				return filter;
			}
		};
	}

	// the filter property, made once.
	const Rml::Property& fade_property( ) {
		static FadeFilterInstancer instancer;
		static const Rml::Property property{
		    Rml::FiltersPtr{ std::make_shared< const Rml::FilterDeclarationList >( Rml::FilterDeclarationList{
		        { { D3d9RenderInterface::fade_filter, &instancer, {} } }, D3d9RenderInterface::fade_filter } ) },
		    Rml::Unit::FILTER };

		return property;
	}

	// input: a screen takes it the moment it opens, even while it fades in,
	// and is closed the moment it closes: RmlUi hides it, so its hide
	// handlers run and focus moves on as before. only then is it drawn
	// again to fade out, out of the mouse's reach. this is all the input
	// handling fades add.
	//
	// pages of one screen (Settings' categories: the body's screen-group
	// attribute) cross over in place: the page that closes stays as
	// it is underneath while the one that opens fades in over it, so nothing
	// behind them shows through. switching back to a page that is still whole
	// underneath fades out the pages over it instead.
	void UiBackend::show_screen( screen_t& screen ) {
		// the pages as they are on screen now: Show brings the document up to
		// date at once, tens of milliseconds for a big page, and a page held
		// at what it reached after that would have faded part way already,
		// showing what is behind. the hold starts after it.
		const double before = ui_clock( );
		screen.m_document->Show( );
		screen.m_open     = true;
		m_backdrop_wanted = true;
		m_sounds.request( ui_sound_t::open, ui_clock( ) );

		const double      now   = ui_clock( );
		const Rml::String group = screen.m_document->GetAttribute< Rml::String >( "screen-group", "" );
		const bool        whole = screen.m_fading && screen.m_fade.opacity( before ) >= 1.0f;

		for( screen_t& other : m_screens ) {
			if( group.empty( ) || &other == &screen || other.m_open || !other.m_fading || !other.m_document ||
			    other.m_document->GetAttribute< Rml::String >( "screen-group", "" ) != group )
				continue;

			if( whole ) {
				other.m_document->PullToFront( );
				other.m_fade.start( 0.0f, now );
			}
			else {
				other.m_fade.hold( other.m_fade.opacity( before ), now );
			}
		}

		route_pointer( );

		// a document whose body says p2sr-open="instant" (the boot screen)
		// is fully opaque on the frame it opens. one that says "still" (the
		// loading screen) fades in over a still of the frame that was
		// on screen when it opened, since the frames under it then aren't
		// the game's (a load's first ones show the stock loading screen): the still is taken at the next draw, before
		// anything of ours. without one it opens as "instant" does. both fade out.
		const Rml::String open = screen.m_document->GetAttribute< Rml::String >( "p2sr-open", "" );
		if( open == "still" ) {
			m_still_document = screen.m_document;
			m_still_wanted   = true;
		}

		if( open != "instant" ) {
			start_fade( screen, 1.0f );
			return;
		}

		m_fade_now = ui_clock( );
		screen.m_fade.settle( 1.0f, m_fade_now );

		if( screen.m_fading )
			end_fade( screen );
	}

	void UiBackend::hide_screen( screen_t& screen ) {
		// RmlUi gives the focus to the screen behind and pulls that one to the
		// front, over the screen that has yet to fade out.
		const Rml::Element* focused = m_context->GetFocusElement( );
		screen.m_document->Hide( );

		if( m_context->GetFocusElement( ) != focused )
			screen.m_document->PullToFront( );

		screen.m_open = false;
		m_sounds.request( ui_sound_t::close, ui_clock( ) );
		screen.m_document->SetProperty( Rml::PropertyId::Visibility, Rml::Property( Rml::Style::Visibility::Visible ) );
		route_pointer( );
		start_fade( screen, 0.0f );
	}

	// a screen going away: out of the open count and the fades, its
	// document closed (RmlUi unloads it at its next update).
	void UiBackend::drop_screen( screen_t& screen ) {
		if( screen.m_open )
			m_open_screens.fetch_sub( 1, std::memory_order_relaxed );

		if( screen.m_fading )
			--m_fading;

		if( screen.m_document )
			screen.m_document->Close( );

		screen.m_document = nullptr;
		screen.m_open     = false;
		screen.m_fading   = false;
	}

	// the pointer reaches only the top open screen. a screen under
	// another (the main menu under Settings) shows around it, and a click
	// there would focus it, which pulls it in front of the open screen
	// with no fade: the screen on top would seem gone, though still open,
	// drawn and taking the keys. a closing screen takes none either.
	//
	// a drawer over another screen (the Session settings panel over the
	// pause menu) says so with a pass-under attribute on its body:
	// its own body takes no pointer (its RCSS), and the open screen under it
	// takes the pointer too, so a click beside the drawer acts there at once.
	void UiBackend::route_pointer( ) {
		const screen_t* top   = top_screen( );
		const screen_t* under = top && top->m_document->HasAttribute( "pass-under" ) ? top_screen( top ) : nullptr;

		// pointer-events is inherited: setting it, even to the value it has,
		// restyles every element of the document, and a hidden one updates
		// in full on its next frame. Only a change is made.
		for( screen_t& screen : m_screens ) {
			if( !screen.m_document )
				continue;

			const bool takes   = &screen == top || &screen == under;
			const bool blocked = screen.m_document->GetLocalProperty( Rml::PropertyId::PointerEvents ) != nullptr;
			if( takes && blocked )
				screen.m_document->RemoveProperty( Rml::PropertyId::PointerEvents );
			else if( !takes && !blocked )
				screen.m_document->SetProperty( Rml::PropertyId::PointerEvents,
				                                Rml::Property( Rml::Style::PointerEvents::None ) );
		}
	}

	// the open screen in front of the others, or of the ones behind below;
	// null with none open.
	UiBackend::screen_t* UiBackend::top_screen( const screen_t* below ) {
		bool passed = below == nullptr;

		for( int index = m_context->GetNumDocuments( ) - 1; index >= 0; --index ) {
			const Rml::ElementDocument* document = m_context->GetDocument( index );

			for( screen_t& screen : m_screens ) {
				if( !screen.m_open || screen.m_document != document )
					continue;

				if( passed )
					return &screen;

				passed = &screen == below;
			}
		}

		return nullptr;
	}

	void UiBackend::start_fade( screen_t& screen, float target ) {
		m_fade_now = ui_clock( );
		screen.m_fade.start( target, m_fade_now );

		if( screen.m_fading )
			return;

		screen.m_document->SetProperty( Rml::PropertyId::Filter, fade_property( ) );
		screen.m_fading = true;
		++m_fading;
	}

	// the filter goes, and a closed screen is hidden.
	void UiBackend::end_fade( screen_t& screen ) {
		screen.m_document->RemoveProperty( Rml::PropertyId::Filter );

		if( !screen.m_open ) {
			screen.m_document->SetProperty( Rml::PropertyId::Visibility,
			                                Rml::Property( Rml::Style::Visibility::Hidden ) );
			screen.m_fade.settle( 0.0f, m_fade_now );
		}

		screen.m_fading = false;
		--m_fading;
	}

	// once a frame while a screen fades: the time its opacity is read at,
	// and the fades that are done end.
	void UiBackend::update_fades( ) {
		m_fade_now         = ui_clock( );
		const bool screens = m_fading > 0;

		for( screen_t& screen : m_screens ) {
			if( screen.m_fading && screen.m_fade.done( m_fade_now ) )
				end_fade( screen );
		}

		for( hud_t& element : m_hud ) {
			if( !element.m_fading )
				continue;

			if( element.m_fade.done( m_fade_now ) && element.m_scale.done( m_fade_now ) &&
			    element.m_opacity.done( m_fade_now ) )
				end_fade( element );
			else if( !element.m_scale.done( m_fade_now ) )
				scale_hud( element );
		}

		// the last screen has faded out: the blurred game frame goes
		// with it, not before, so a closing pause menu keeps its blur.
		if( screens && m_fading == 0 && m_open_screens.load( std::memory_order_relaxed ) == 0 ) {
			m_render->release_backdrop( );
			m_backdrop_wanted = false;
		}
	}

	float UiBackend::fade_opacity( const void* document ) const noexcept {
		for( const screen_t& screen : m_screens ) {
			if( screen.m_document == document )
				return screen.m_fade.opacity( m_fade_now );
		}

		for( const hud_t& element : m_hud ) {
			if( element.m_document == document )
				return element.m_fade.opacity( m_fade_now ) * element.m_opacity.opacity( m_fade_now );
		}

		return 1.0f;
	}

	UiBackend::style_t UiBackend::adopt( Rml::ElementDocument* document ) const {
		if( !document )
			return nullptr;

		auto own = std::make_shared< Rml::StyleSheetContainer >( );

		if( const Rml::StyleSheetContainer* style = document->GetStyleSheetContainer( ) )
			own->MergeStyleSheetContainer( *style );

		if( !m_stylesheets.empty( ) )
			restyle( document, own );

		return own;
	}

	void UiBackend::restyle( Rml::ElementDocument* document, const style_t& own ) const {
		if( !document || !own )
			return;

		// the added stylesheets come after the document's own, so they win
		// over the theme at equal specificity.
		style_t style = own;

		for( const stylesheet_t& sheet : m_stylesheets )
			style = style->CombineStyleSheetContainer( *sheet.m_sheet );

		document->SetStyleSheetContainer( std::move( style ) );
	}

	void UiBackend::restyle_all( ) const {
		for( const screen_t& screen : m_screens )
			restyle( screen.m_document, screen.m_style );

		for( const hud_t& element : m_hud )
			restyle( element.m_document, element.m_style );

		restyle( m_toast_document, m_toast_style );
	}

	// a file that won't load or parse was logged by RmlUi; the
	// documents keep what they had.
	void UiBackend::add_stylesheet( const std::string& id, const std::string& path ) {
		style_t sheet = Rml::Factory::InstanceStyleSheetFile( path );
		if( !sheet )
			return;

		const auto same = std::find_if( m_stylesheets.begin( ), m_stylesheets.end( ),
		                                [ & ]( const stylesheet_t& added ) { return added.m_id == id; } );
		if( same != m_stylesheets.end( ) )
			same->m_sheet = std::move( sheet );
		else
			m_stylesheets.push_back( { id, std::move( sheet ) } );

		restyle_all( );
	}

	void UiBackend::remove_stylesheet( const std::string& id ) {
		const auto same = std::find_if( m_stylesheets.begin( ), m_stylesheets.end( ),
		                                [ & ]( const stylesheet_t& added ) { return added.m_id == id; } );
		if( same == m_stylesheets.end( ) )
			return;

		m_stylesheets.erase( same );
		restyle_all( );
	}
}
