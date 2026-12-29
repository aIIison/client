#pragma once

#include "component.h"
#include "events.h"
#include "ui.h"
#include "ui_bind.h"

#include <string>

// a screen that opens over the menu or a paused map. it is a class derived from Screen< itself >, with its document in
// ui/screens/<id>/<id>.rml; bind_values( ) names the values and events the document uses.
namespace p2sr {
	class ScreenBase : public Component {
	public:
		~ScreenBase( ) override;

		void install( ) override;
		void remove( ) override;

		ScreenBase* as_screen( ) noexcept final {
			return this;
		}

		bool open( );
		void close( );

		bool showing( ) const noexcept {
			return m_open;
		}

		// makes room for something that needs the whole picture, and comes back when that is over, if it was open.
		void step_aside( );
		void come_back( );

	protected:
		// id is its document's and its data model's name.
		explicit ScreenBase( const char* id );

		// the values and events its document uses.
		virtual void bind_values( model_binder_t& bind ) = 0;

		// it is about to show: what it says is worked out now. again after it stepped aside: it stays where it was.
		virtual void prepare( bool ) {
		}

		// a frame while it is open.
		virtual void frame( const frame_event_t& ) {
		}

		// the document takes over every value.
		void publish( );

	private:
		bool show( bool again );
		void on_frame( const frame_event_t& event );

		ui_model_t m_model{ invalid_model };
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
