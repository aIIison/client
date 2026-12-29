#pragma once

#include "component.h"
#include "events.h"
#include "screen_shared.h"
#include "ui.h"
#include "ui_bind.h"

// a screen that opens over the menu or a paused map. it is a class derived from Screen< itself >, with its document in
// ui/screens/<id>/<id>.rml; bind_values( ) names the values and events the document uses.
namespace p2sr {
	class ScreenBase : public Component {
	public:
		~ScreenBase( ) override;

		void install( ) override;
		void remove( ) override;

		// a screen is on while every feature it needs is.
		void follow( ) override;

		ScreenBase* as_screen( ) noexcept final {
			return this;
		}

		bool installed( ) const noexcept {
			return m_model != invalid_model;
		}

		// in, and on.
		bool can_open( ) const noexcept {
			return installed( ) && m_enabled;
		}

		// off: it doesn't open, and closes at its next frame if it is up.
		void set_enabled( bool enabled ) noexcept {
			m_enabled = enabled;
		}

		bool open( );
		void close( );

		bool showing( ) const noexcept {
			return m_open;
		}

		// makes room for something that needs the whole picture, and comes back when that is over, if it was open.
		void step_aside( );
		void come_back( );

		// the run badge in its corner changed.
		virtual void set_badge( const run_mode::badge_t& badge );

	protected:
		explicit ScreenBase( const char* id );

		// the values and events its document uses.
		virtual void bind_values( model_binder_t& bind ) = 0;

		// and those of the run badge, for a document that shows it.
		void bind_badge( model_binder_t& bind );

		// it is about to show: what it says is worked out now. again after it stepped aside: it stays where it was.
		virtual void prepare( bool ) {
		}

		// a frame while it is open.
		virtual void frame( const frame_event_t& ) {
		}

		// it is about to close, or couldn't show: what it holds goes back.
		virtual void closing( ) {
		}

		// the document takes over every value.
		void publish( );

		ui_model_t model( ) const noexcept {
			return m_model;
		}

		screen_badge_t m_badge;

	private:
		bool show( bool again );
		void on_frame( const frame_event_t& event );

		ui_model_t m_model{ invalid_model };
		bool       m_enabled{ true };
		bool       m_open{ };
		bool       m_aside{ };
	};

	template < typename screen_t >
	class Screen : public SelfAdding< screen_t, ScreenBase > {
	protected:
		explicit Screen( const char* id ) : SelfAdding< screen_t, ScreenBase >{ id } {
		}
	};
}
