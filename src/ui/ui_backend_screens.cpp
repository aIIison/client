#include "ui_backend.h"

#include "elements/commit_field.h"
#include "elements/number_slider.h"
#include "ui_backend_documents.h"

#include <RmlUi/Core.h>

#include <algorithm>
#include <memory>
#include <utility>

// the UiBackend's screens: loading their documents, showing and hiding them,
// their fades (and when the HUD's end), who gets the pointer, and the
// stylesheets mods add.

namespace p2sr {
	UiBackend::screen_t* UiBackend::find_screen( const std::string& id ) noexcept {
		for( screen_t& screen : m_screens ) {
			if( screen.m_id == id )
				return &screen;
		}

		return nullptr;
	}

	// a screen's document loads the first time it opens and stays loaded,
	// hidden, once it closes (RmlUi leaves hidden documents alone).
	void UiBackend::load( screen_t& screen ) {
		if( screen.m_document )
			return;

		push_all_rows( );
		screen.m_document = m_context->LoadDocument( screen.m_path );

		// its screen's id, so a document added as several screens (the game
		// options pages) can style each one: body[p2sr-screen=...].
		if( screen.m_document )
			screen.m_document->SetAttribute( "p2sr-screen", screen.m_id );

		screen.m_style = adopt( screen.m_document );
		watch_commit_fields( screen.m_document );
		watch_field_keys( screen.m_document );
		watch_slider_wheel( screen.m_document );
	}

	void UiBackend::open_screen( const std::string& id ) {
		screen_t* screen = find_screen( id );
		if( screen )
			load( *screen );

		if( screen && screen->m_document && !screen->m_open ) {
			show_screen( *screen );
			return;
		}

		// unknown, unloadable or open already: queue( ) counted it too early.
		m_open_screens.fetch_sub( 1, std::memory_order_relaxed );
	}

	// -- loading ahead --

	void UiBackend::preload( const char* screen ) {
		ui_command_t command{ };
		command.m_kind = ui_command_t::kind_t::preload;
		command.m_name = screen ? screen : "";
		queue( std::move( command ) );
	}

	bool UiBackend::picture_ready( const char* file ) {
		// RmlUi asks for a file without the path's first slash.
		return !attached( ) || m_render->reader( ).ready( file[ 0 ] == '/' ? file + 1 : file );
	}

	// one queued document at a time, only while open screens sit still, so a load never lands on a frame the
	// player is watching change. with nothing open the UI doesn't draw at all, and a level is never slowed.
	void UiBackend::preload_next( bool busy, double now ) {
		if( busy || m_fading > 0 )
			m_busy_at = now;

		const bool done = m_preload.empty( ) && m_preloaded.empty( );
		if( done || m_open_screens.load( std::memory_order_relaxed ) == 0 )
			return;

		// nothing for a quarter of a second, and the last document's rows are made (a few each frame).
		if( now - m_busy_at < 0.25 || Rml::HiddenRowsPending( ) )
			return;

		// the last one is styled and laid out before its first opening, which would take tens of milliseconds for it.
		screen_t* preloaded = find_screen( m_preloaded );
		m_preloaded.clear( );

		if( preloaded && preloaded->m_document ) {
			preloaded->m_document->UpdateDocument( );
			return;
		}

		// the first one that is known and not loaded yet.
		while( !m_preload.empty( ) ) {
			const std::string id = std::move( m_preload.front( ) );
			m_preload.erase( m_preload.begin( ) );

			screen_t* screen = find_screen( id );
			if( screen && !screen->m_document ) {
				load( *screen );
				m_preloaded = id;
				return;
			}
		}
	}

	// -- fades --

	// a fading screen's document carries the render interface's fade filter: RmlUi draws it into a layer, which
	// is composited with the screen's opacity of the moment. nothing is restyled or rebuilt while it fades.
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

	bool UiBackend::covers_load( const screen_t& screen ) const {
		return screen.m_document->GetAttribute< Rml::String >( "p2sr-open", "" ) == "still";
	}

	// a screen takes input the moment it opens, even while it fades in, and loses it the moment it closes.
	void UiBackend::show_screen( screen_t& screen ) {
		// Show brings the document up to date at once, tens of milliseconds for a big page: the pages it
		// crosses over with are read as they were before.
		const double before = ui_clock( );
		screen.m_document->Show( );
		screen.m_open         = true;
		screen.m_stepped_back = false;

		// a load is silent, also one that a key started.
		if( !covers_load( screen ) )
			m_sounds.request( ui_sound_t::open, ui_clock( ) );

		cross_over( screen, before );
		route_pointer( );

		// p2sr-open="still" (the loading screen) fades in over a still of the frame before it, since the
		// frames under it then aren't the game's: a load's first ones show the stock loading screen. the
		// next draw takes it, before anything of ours.
		const Rml::String open = screen.m_document->GetAttribute< Rml::String >( "p2sr-open", "" );
		if( open == "still" ) {
			m_still_document = screen.m_document;
			m_still_wanted   = true;
		}

		if( open != "instant" ) {
			start_fade( screen, 1.0f );
			return;
		}

		// "instant" (the boot screen) is fully opaque on the frame it opens.
		m_fade_now = ui_clock( );
		screen.m_fade.settle( 1.0f, m_fade_now );

		if( screen.m_fading )
			end_fade( screen );
	}

	// pages of one screen (Settings' categories: the body's screen-group attribute) cross over in place, so
	// nothing behind them shows through. before: when the page began to open.
	void UiBackend::cross_over( const screen_t& screen, double before ) {
		const double      now   = ui_clock( );
		const Rml::String group = screen.m_document->GetAttribute< Rml::String >( "screen-group", "" );
		if( group.empty( ) )
			return;

		// one that lets the game through can't cover the one that closes: they fade in and out as any two screens do.
		if( screen.m_document->QuerySelector( ".over-game" ) )
			return;

		// is the page that opens still whole, under the ones that covered it?
		const bool whole = screen.m_fading && screen.m_fade.opacity( before ) >= 1.0f;

		for( screen_t& other : m_screens ) {
			if( &other == &screen )
				continue;

			// only one that is closing, and a page of the same screen.
			if( other.m_open || !other.m_fading || !other.m_document )
				continue;

			if( other.m_document->GetAttribute< Rml::String >( "screen-group", "" ) != group )
				continue;

			// then the pages over it fade out.
			if( whole ) {
				other.m_document->PullToFront( );
				other.m_fade.start( 0.0f, now );
			}

			// otherwise the page that closes stays as it is while the new one fades in over it.
			else
				other.m_fade.hold( other.m_fade.opacity( before ), now );
		}
	}

	// the pause menu while Settings is open over it: the body's steps-back-for names the screen-group whose pages show
	// the game behind them, and would show this screen too. it stays open, and is back when they close.
	void UiBackend::step_back( ) {
		for( screen_t& screen : m_screens ) {
			if( !screen.m_open || !screen.m_document )
				continue;

			// is one of those pages open?
			const Rml::String group = screen.m_document->GetAttribute< Rml::String >( "steps-back-for", "" );
			const bool        back  = !group.empty( ) && group_open( group );
			if( back == screen.m_stepped_back )
				continue;

			screen.m_stepped_back = back;

			if( !back )
				screen.m_document->SetProperty( Rml::PropertyId::Visibility, Rml::Property( Rml::Style::Visibility::Visible ) );

			start_fade( screen, back ? 0.0f : 1.0f );
		}
	}

	bool UiBackend::group_open( const Rml::String& group ) const {
		for( const screen_t& screen : m_screens ) {
			if( screen.m_open && screen.m_document &&
			    screen.m_document->GetAttribute< Rml::String >( "screen-group", "" ) == group )
				return true;
		}

		return false;
	}

	// RmlUi hides a closed screen at once, so its hide handlers run and the focus moves on; then it is drawn
	// again to fade out, out of the mouse's reach.
	void UiBackend::hide_screen( screen_t& screen ) {
		const bool covered = behind_loading( screen );

		// RmlUi gives the focus to the screen behind and pulls that one to the
		// front, over the screen that has yet to fade out.
		const Rml::Element* focused = m_context->GetFocusElement( );
		screen.m_document->Hide( );

		if( m_context->GetFocusElement( ) != focused )
			screen.m_document->PullToFront( );

		// closed from here on, though still drawn.
		screen.m_open = false;

		if( !covered && !covers_load( screen ) )
			m_sounds.request( ui_sound_t::close, ui_clock( ) );

		screen.m_document->SetProperty( Rml::PropertyId::Visibility, Rml::Property( Rml::Style::Visibility::Visible ) );

		// visible from now, not from the next update: what a crossing page's shared part does is seen (FoldMotion).
		screen.m_document->UpdateDocument( );
		route_pointer( );
		start_fade( screen, 0.0f );

		// nobody saw it, and a loading screen that fades out right now would let it through: it goes at once.
		if( covered )
			screen.m_fade.settle( 0.0f, m_fade_now );
	}

	// is a screen that covers a load in front of it, or one that is just fading out?
	bool UiBackend::behind_loading( const screen_t& screen ) const {
		for( int index = m_context->GetNumDocuments( ) - 1; index >= 0; --index ) {
			const Rml::ElementDocument* document = m_context->GetDocument( index );
			if( document == screen.m_document )
				return false;

			for( const screen_t& other : m_screens ) {
				const bool drawn = other.m_document == document && ( other.m_open || other.m_fading );
				if( drawn && covers_load( other ) )
					return true;
			}
		}

		return false;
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

	// the pointer reaches only the top open screen: a click on one under it would focus that one and pull it in front.
	// a drawer (the Session settings panel over the pause menu) says pass-under on its body: the open screen under it
	// takes the pointer too, so a click beside the drawer acts there at once.
	void UiBackend::route_pointer( ) {
		const screen_t* top   = top_screen( );
		const screen_t* under = top && top->m_document->HasAttribute( "pass-under" ) ? top_screen( top ) : nullptr;

		// pointer-events is inherited: setting it, even to the value it has, restyles every element of the
		// document, and a hidden one updates in full on its next frame. only a change is made.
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

	// the filter goes, and a closed screen, or one that stepped back, is hidden.
	void UiBackend::end_fade( screen_t& screen ) {
		screen.m_document->RemoveProperty( Rml::PropertyId::Filter );

		if( !screen.m_open || screen.m_stepped_back ) {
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
		m_fade_now = ui_clock( );

		for( screen_t& screen : m_screens ) {
			if( screen.m_fading && screen.m_fade.done( m_fade_now ) )
				end_fade( screen );
		}

		for( hud_t& element : m_hud ) {
			if( !element.m_fading )
				continue;

			const bool scaled = element.m_scale.done( m_fade_now );
			if( scaled && element.m_fade.done( m_fade_now ) && element.m_opacity.done( m_fade_now ) )
				end_fade( element );
			else if( !scaled )
				scale_hud( element );
		}
	}

	bool UiBackend::steady( const Rml::ElementDocument* document ) const {
		for( const screen_t& screen : m_screens ) {
			if( screen.m_document == document )
				return !screen.m_fading;
		}

		for( const hud_t& element : m_hud ) {
			if( element.m_document == document )
				return element.m_visible && element.m_fade.done( m_fade_now );
		}

		return true;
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

	// -- stylesheets --

	// a copy of the document's own stylesheets, with the added ones put on it.
	UiBackend::style_t UiBackend::adopt( Rml::ElementDocument* document ) const {
		if( !document )
			return nullptr;

		// its own, as they came with the document.
		auto own = std::make_shared< Rml::StyleSheetContainer >( );

		if( const Rml::StyleSheetContainer* style = document->GetStyleSheetContainer( ) )
			own->MergeStyleSheetContainer( *style );

		// the added ones over them.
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

		// an id that is there gets the new one.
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
