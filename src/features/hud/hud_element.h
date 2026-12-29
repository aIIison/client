#pragma once

#include "component.h"
#include "game_state.h"
#include "hud.h"
#include "hud_options.h"
#include "hud_registry.h"
#include "ui.h"

#include <cstddef>
#include <cstdint>
#include <deque>
#include <string>
#include <vector>

// an element of the HUD. it is a class derived from HudElement< itself >, with its document in
// ui/screens/hud/<id>.rml; its constructor says where it sits, what its options are and which values the document
// shows, and update( ) works the values out. what changed reaches the document by itself.
namespace p2sr::hud {
	class HudElementBase : public Component {
	public:
		~HudElementBase( ) override;

		void install( ) override;
		void remove( ) override;

		HudElementBase* as_hud_element( ) noexcept final {
			return this;
		}

		// joins the HUD: false when the UI refused its document or its values.
		bool join( Ui& ui, Hud& hud );

		// the HUD's: one frame, while the HUD shows or its editor is open, and the HUD went away.
		void frame( const hud_frame_t& frame );
		void rest( ) noexcept {
			m_live = false;
		}

		// values pushed to its document so far, to check that unchanged ones cost nothing.
		std::uint64_t pushes( ) const noexcept {
			return m_pushes;
		}

	protected:
		// id is its document's and its data model's name, and its key in the saved layouts.
		HudElementBase( const char* id, const char* label );

		// works its values out. called only while it shows.
		virtual void update( const hud_frame_t& frame ) = 0;

		// -- said in the constructor --

		// where it sits until the player moves it.
		void place( anchor_t anchor, float x, float y ) noexcept;

		// where it sat before elements were anchored: a config that still says so gets the new place.
		void placed_before( float x, float y ) noexcept;

		void off_by_default( ) noexcept {
			m_element.m_visible = false;
		}

		// an option the player sets, which the document reads by its id.
		void option( const option_t& option, std::int32_t& value );

		// a value the document reads by this name.
		void value( const char* name, bool& value );
		void value( const char* name, std::int32_t& value );

		template < std::size_t size >
		void value( const char* name, char ( &text )[ size ] ) {
			m_values.push_back( { name, ui_value_t::text, text, size } );
		}

		// a whole number that tells the document its width too, <name>_width in characters. it reads as one dash
		// while the player isn't known.
		void number( const char* name, std::int32_t& value );

	private:
		struct value_t {
			std::string m_name;
			ui_value_t  m_type;
			void*       m_data;
			std::size_t m_size;
			std::size_t m_place{ };  // in m_pushed
		};

		struct number_t {
			const std::int32_t* m_value;
			fit_t               m_fit{ };
		};

		bool bind( Ui& ui );
		bool shown( );
		void fit_numbers( double now, bool at_once );
		void push_changes( );
		void take_options( const char* id, const option_values_t& values );

		hud_element_t m_element;
		layout_t      m_placed_before{ };

		std::vector< option_t >      m_options;
		std::vector< std::int32_t* > m_option_values;
		std::vector< value_t >       m_values;
		std::deque< number_t >       m_numbers;  // the UI keeps pointers into it
		std::vector< std::uint8_t >  m_pushed;   // every value's bytes as the document has them
		bool                         m_player_known{ };

		Ui*         m_joined_ui{ };
		Hud*        m_hud{ };
		ui_model_t  m_model{ invalid_model };
		std::size_t m_index{ };  // in the registry, as last found
		bool        m_live{ };   // it showed in the last frame

		std::uint64_t m_pushes{ };
	};

	template < typename element_t >
	class HudElement : public SelfAdding< element_t, HudElementBase > {
	protected:
		HudElement( const char* id, const char* label ) : SelfAdding< element_t, HudElementBase >{ id, label } {
		}
	};
}
