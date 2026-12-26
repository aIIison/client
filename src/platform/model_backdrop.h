#pragma once

namespace p2sr {

	// draws a model partly see-through whatever its materials do: keep( ) copies the picture before the model is drawn
	// solid, cover( ) lays that copy over it again. what the engine bridge needs of SceneBackdrop, without Direct3D.
	class ModelBackdrop {
	public:
		// whether a picture can be kept. any thread; the others are the render thread's.
		virtual bool ready( ) const noexcept = 0;

		// copies what is drawn so far to the current render target.
		virtual void keep( ) noexcept = 0;

		// lays the copy over the current view: 1 hides all that was drawn since, 0 nothing. once per keep( ).
		virtual void cover( float amount ) noexcept = 0;

		// lets go of the copy.
		virtual void release( ) noexcept = 0;

	protected:
		~ModelBackdrop( ) = default;
	};

}
