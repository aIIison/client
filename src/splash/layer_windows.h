#pragma once

#include "layer.h"
#include "windows_headers.h"

#include <d3d11.h>
#include <dcomp.h>

// where Windows shows a layer: a picture of its own above the film.
namespace p2sr::splash {
	class Layer {
	public:
		// above another visual, and not to be seen yet. false where it can't be made.
		bool make( IDCompositionDevice* composition, IDCompositionVisual* all, IDCompositionVisual* below );

		// takes the picture and its place. false for an empty one, and when it can't.
		bool place( ID3D11DeviceContext* context, const layer_t& layer );

		// from 0 to 1. it is on screen with the composition's next commit; false when there is nothing to commit.
		bool show( float shown );

		IDCompositionVisual* visual( ) const noexcept {
			return m_visual.Get( );
		}

	private:
		ComPtr< IDCompositionDevice >      m_composition;
		ComPtr< IDCompositionVisual >      m_visual;
		ComPtr< IDCompositionEffectGroup > m_look;
		float                              m_shown{ };
	};
}
