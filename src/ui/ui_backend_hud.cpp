#include "ui_backend.h"

#include "ui_backend_documents.h"

#include <RmlUi/Core.h>

#include <algorithm>
#include <utility>

// the UiBackend's HUD elements: adding, showing, styling, placing and
// measuring them.

namespace p2sr {
	void UiBackend::add_hud( const std::string& id, const std::string& path ) {
		push_all_rows( );

		hud_t element{ };
		element.m_id       = id;
		element.m_path     = path;
		element.m_document = m_hud_context->LoadDocument( path );
		element.m_style    = adopt( element.m_document );

		// shown as it is, without a fade.
		const double now = ui_clock( );
		element.m_fade.settle( 1.0f, now );
		element.m_scale.settle( 1.0f, now );
		element.m_opacity.settle( 1.0f, now );

		// it only shows things (the HUD editor finds the one under the pointer itself). its body fills the
		// window, and a click it took would focus it and pull it in front of the screens.
		if( element.m_document ) {
			element.m_document->SetProperty( Rml::PropertyId::PointerEvents,
			                                 Rml::Property( Rml::Style::PointerEvents::None ) );

			// only once: setting it lays the element out again, moving it (place_hud) doesn't.
			element.m_document->SetProperty( Rml::PropertyId::Position,
			                                 Rml::Property( Rml::Style::Position::Absolute ) );
			element.m_document->Show( Rml::ModalFlag::None, Rml::FocusFlag::None );
		}

		m_hud.push_back( std::move( element ) );
	}

	void UiBackend::remove_hud( const std::string& id ) {
		for( auto it = m_hud.begin( ); it != m_hud.end( ); ++it ) {
			if( it->m_id != id )
				continue;

			// out of the screen, the fades and the sizes.
			if( it->m_document )
				it->m_document->Close( );

			if( it->m_fading )
				--m_hud_fading;

			m_hud.erase( it );
			m_sizes_stale = true;

			return;
		}
	}

	void UiBackend::change_hud( hud_t& element, const ui_command_t& command ) {
		switch( command.m_kind ) {
		case ui_command_t::kind_t::hud_visible:
			show_hud( element, command.m_value != 0 );
			break;
		case ui_command_t::kind_t::hud_position:
			element.m_x = command.m_x;
			element.m_y = command.m_y;
			place_hud( element );
			break;
		case ui_command_t::kind_t::hud_anchor:
			element.m_anchor_x = command.m_x;
			element.m_anchor_y = command.m_y;
			place_hud( element );
			break;
		case ui_command_t::kind_t::hud_style:
			style_hud( element, command.m_x, command.m_y, command.m_value != 0 );
			break;
		default:
			break;
		}
	}

	// a HUD element fades like a screen: shown at once and faded in, or faded out and only then hidden.
	void UiBackend::show_hud( hud_t& element, bool visible ) {
		if( visible == element.m_visible )
			return;

		// counts as shown or hidden from here on, even while it still fades.
		element.m_visible = visible;
		m_fade_now        = ui_clock( );

		if( visible )
			element.m_document->Show( Rml::ModalFlag::None, Rml::FocusFlag::None );

		// nobody sees the HUD: it changes at once.
		if( !m_hud_visible.load( std::memory_order_relaxed ) ) {
			element.m_fade.settle( visible ? 1.0f : 0.0f, m_fade_now );

			if( element.m_fading )
				end_fade( element );
			else if( !visible )
				element.m_document->Hide( );

			return;
		}

		element.m_fade.start( visible ? 1.0f : 0.0f, m_fade_now );
		start_fade( element, true );
	}

	// set_hud_element_style: the panel switches by a class on the body, whose change the theme's .hud-panel
	// rule fades; the scale and the opacity tween here, from where they are.
	void UiBackend::style_hud( hud_t& element, float scale, float opacity, bool panel ) {
		// the panel: a class.
		if( panel != element.m_panel ) {
			element.m_panel = panel;
			element.m_document->SetClass( "hud-bare", !panel );
		}

		if( scale == element.m_scale.m_to && opacity == element.m_opacity.m_to )
			return;

		// hud_size( ) reports the scaled size.
		m_sizes_stale = m_sizes_stale || scale != element.m_scale.m_to;
		m_fade_now    = ui_clock( );

		// nobody sees it: it changes at once.
		if( !m_hud_visible.load( std::memory_order_relaxed ) || ( !element.m_visible && !element.m_fading ) ) {
			element.m_scale.settle( scale, m_fade_now );
			element.m_opacity.settle( opacity, m_fade_now );

			if( element.m_fading )
				end_fade( element );

			scale_hud( element );
			filter_hud( element, opacity < 1.0f );

			return;
		}

		// the filter only while the opacity moves or stays below 1.
		const bool filter = opacity != element.m_opacity.m_to || opacity < 1.0f;

		// tween what changed.
		if( scale != element.m_scale.m_to )
			element.m_scale.tween( scale, m_fade_now );

		if( opacity != element.m_opacity.m_to )
			element.m_opacity.tween( opacity, m_fade_now );

		start_fade( element, filter );
	}

	// counted in m_hud_fading until the fade and the style's tweens are done.
	void UiBackend::start_fade( hud_t& element, bool filter ) {
		if( filter )
			filter_hud( element, true );

		if( element.m_fading )
			return;

		element.m_fading = true;
		++m_hud_fading;
	}

	// the fade and the tweens settle where they were going, and what they no longer need goes.
	void UiBackend::end_fade( hud_t& element ) {
		element.m_fade.settle( element.m_fade.m_to, m_fade_now );
		element.m_scale.settle( element.m_scale.m_to, m_fade_now );
		element.m_opacity.settle( element.m_opacity.m_to, m_fade_now );
		scale_hud( element );
		filter_hud( element, element.m_opacity.m_to < 1.0f );

		if( !element.m_visible )
			element.m_document->Hide( );

		element.m_fading = false;
		--m_hud_fading;
	}

	void UiBackend::filter_hud( hud_t& element, bool filter ) const {
		if( filter == element.m_filtered )
			return;

		element.m_filtered = filter;

		if( filter )
			element.m_document->SetProperty( Rml::PropertyId::Filter, fade_property( ) );
		else
			element.m_document->RemoveProperty( Rml::PropertyId::Filter );
	}

	// the scale of the moment about the element's anchor point, which sits at the anchor's share of its
	// measured content. layout ignores the transform, so the content is measured and placed at its own size.
	void UiBackend::scale_hud( hud_t& element ) const {
		// at 1 the transform goes.
		const float scale = element.m_scale.opacity( m_fade_now );
		if( scale == 1.0f ) {
			if( element.m_scaled ) {
				element.m_document->RemoveProperty( Rml::PropertyId::Transform );
				element.m_document->RemoveProperty( Rml::PropertyId::TransformOriginX );
				element.m_document->RemoveProperty( Rml::PropertyId::TransformOriginY );
				element.m_scaled = false;
			}

			return;
		}

		// about the anchor point.
		element.m_document->SetProperty( Rml::PropertyId::TransformOriginX,
		                                 Rml::Property( element.m_anchor_x * element.m_width, Rml::Unit::PX ) );
		element.m_document->SetProperty( Rml::PropertyId::TransformOriginY,
		                                 Rml::Property( element.m_anchor_y * element.m_height, Rml::Unit::PX ) );
		element.m_document->SetProperty( Rml::PropertyId::Transform,
		                                 Rml::Transform::MakeProperty( { Rml::Transforms::Scale2D( scale ) } ) );
		element.m_scaled = true;
	}

	void UiBackend::place_hud( hud_t& element ) const {
		element.m_placed_width  = m_width;
		element.m_placed_height = m_height;

		// a scaled element's anchor point moved with the anchor or the size.
		if( element.m_scaled )
			scale_hud( element );

		// top-left anchored, as every element was before anchors: shares of
		// the screen, which RmlUi keeps right through any resize itself.
		if( element.m_anchor_x == 0.0f && element.m_anchor_y == 0.0f ) {
			element.m_document->SetProperty( "left", Rml::ToString( element.m_x * 100.0f ) + "%" );
			element.m_document->SetProperty( "top", Rml::ToString( element.m_y * 100.0f ) + "%" );

			return;
		}

		// any other point: in pixels, from the measured size.
		const float left = element.m_x * static_cast< float >( m_width ) - element.m_anchor_x * element.m_width;
		const float top  = element.m_y * static_cast< float >( m_height ) - element.m_anchor_y * element.m_height;
		element.m_document->SetProperty( "left", Rml::ToString( left ) + "px" );
		element.m_document->SetProperty( "top", Rml::ToString( top ) + "px" );
	}

	Rml::Vector2f content_size( Rml::ElementDocument* document ) {
		const Rml::Vector2f origin = document->GetAbsoluteOffset( Rml::BoxArea::Border );
		Rml::Vector2f       extent{ 0.0f, 0.0f };

		for( int index = 0; index < document->GetNumChildren( ); ++index ) {
			Rml::Element*       child  = document->GetChild( index );
			const Rml::Vector2f offset = child->GetAbsoluteOffset( Rml::BoxArea::Border ) - origin;
			const Rml::Vector2f size   = child->GetBox( ).GetSize( Rml::BoxArea::Border );

			// how far this child reaches.
			extent.x = std::max( extent.x, offset.x + size.x );
			extent.y = std::max( extent.y, offset.y + size.y );
		}

		return extent;
	}

	// after a layout: anchored elements follow their content's size and the screen's; with a screen open (the
	// HUD editor) every element is measured and published for hud_size( ). top-left elements cost nothing
	// while no screen is open. true when an element moved.
	bool UiBackend::measure_hud( ) {
		const bool publish = m_open_screens.load( std::memory_order_relaxed ) > 0;
		bool       moved{ };

		for( hud_t& element : m_hud ) {
			const bool anchored = element.m_anchor_x != 0.0f || element.m_anchor_y != 0.0f;
			if( !element.m_document || ( !anchored && !publish ) )
				continue;

			// did its content change size?
			const Rml::Vector2f size    = content_size( element.m_document );
			const bool          resized = size.x != element.m_width || size.y != element.m_height;
			element.m_width             = size.x;
			element.m_height            = size.y;

			// one that changed while no screen was open is published once one opens: otherwise the editor would
			// read the size from its last session.
			m_sizes_stale = m_sizes_stale || resized;

			// its anchor point has to stay where it was put.
			const bool new_screen = element.m_placed_width != m_width || element.m_placed_height != m_height;
			if( anchored && ( resized || new_screen ) ) {
				place_hud( element );
				moved = true;
			}
		}

		if( publish )
			publish_sizes( );

		return moved;
	}

	// hands the sizes to hud_size( ), when one changed. the game thread may be reading: then the next frame
	// tries again.
	void UiBackend::publish_sizes( ) {
		if( m_size_width != m_width || m_size_height != m_height )
			m_sizes_stale = true;

		if( !m_sizes_stale )
			return;

		const std::unique_lock lock{ m_size_mutex, std::try_to_lock };
		if( !lock.owns_lock( ) )
			return;

		m_sizes.clear( );

		for( const hud_t& element : m_hud ) {
			const float scale = element.m_scale.m_to;
			m_sizes.push_back( { element.m_id, element.m_width * scale, element.m_height * scale } );
		}

		m_size_width  = m_width;
		m_size_height = m_height;
		m_sizes_stale = false;
	}

	bool UiBackend::hud_size( const char* id, float& width, float& height, float& screen_width,
	                          float& screen_height ) const {
		const std::lock_guard lock{ m_size_mutex };

		for( const hud_size_t& size : m_sizes ) {
			// the element, once it is measured.
			const bool measured = size.m_width > 0.0f && size.m_height > 0.0f;
			if( size.m_id != id || !measured )
				continue;

			width         = size.m_width;
			height        = size.m_height;
			screen_width  = static_cast< float >( m_size_width );
			screen_height = static_cast< float >( m_size_height );

			return true;
		}

		return false;
	}
}
