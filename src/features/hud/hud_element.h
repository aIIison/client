#pragma once

#include "component.h"
#include "game_state.h"
#include "hud.h"
#include "hud_options.h"
#include "hud_readouts.h"
#include "hud_registry.h"
#include "screen_fade.h"
#include "ui.h"

#include <array>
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
		void report( Report& report ) const override;

		HudElementBase* as_hud_element( ) noexcept final {
			return this;
		}

		// joins the HUD: false when the UI refused its document or its values.
		virtual bool join( Ui& ui, Hud& hud );

		// -- the HUD's --

		void frame( const hud_frame_t& frame );

		// a map is there, or it started over; the element may be hidden.
		virtual void level_started( const char* ) {
		}

		// it is in a HUD: without one it stays out, which is no fault of its own.
		bool joined( ) const noexcept {
			return m_hud != nullptr;
		}

		// the layout shown has it, though it may have nothing to show now.
		bool in_layout( ) const noexcept {
			return m_hud && m_hud->registry( ).layout_shows( m_element.m_id.c_str( ) );
		}

		// values pushed to its document so far, to check that unchanged ones cost nothing.
		std::uint64_t pushes( ) const noexcept {
			return m_pushes;
		}

	protected:
		// id is its document's and its data model's name, and its key in the saved layouts.
		HudElementBase( const char* id, const char* label );

		// -- what an element does --

		// works its values out. called only while it shows.
		virtual void update( const hud_frame_t& frame ) = 0;

		// it has nothing to show now, so it stays hidden wherever the layout has it. the editor shows it even so.
		virtual bool held( const hud_frame_t& ) const {
			return false;
		}

		// something else shows its values now, so they stay right while it is hidden itself.
		virtual bool read_elsewhere( ) const {
			return false;
		}

		// it shows again: nothing carries over from before. and it doesn't show any more.
		virtual void comes_on( ) {
		}

		virtual void goes_off( ) {
		}

		// in update( ): everything has to be worked out again, as it just came on, one of its options changed, or the
		// editor opened or closed.
		bool fresh( ) const noexcept {
			return m_fresh;
		}

		// -- said in the constructor --

		// where it sits until the player moves it.
		void place( anchor_t anchor, float x, float y ) noexcept;

		// where it sat before elements were anchored: a config that still says so gets the new place.
		void placed_before( float x, float y ) noexcept;

		void off_by_default( ) noexcept {
			m_element.m_visible = false;
		}

		// it is wrong for this layout: hidden there until the player shows it.
		void hidden_in( layout_id_t layout ) noexcept {
			m_element.m_hidden_in |= layout_bit( layout );
		}

		// only the practice layout can have it, so it never shows in a run.
		void practice_only( ) noexcept {
			m_element.m_practice_only = true;
		}

		// mods' documents read its values too, from a data model of this name: they stay right while one of those shows.
		void shared_with_mods( const char* model );

		// an option the player sets, which the document reads as option_<id>; without a variable only the document does.
		void option( const option_t& option, std::int32_t& value );
		void option( const option_t& option );

		// a value the document reads by this name.
		void value( const char* name, bool& value );
		void value( const char* name, std::int32_t& value );
		void value( const char* name, float& value );

		template < std::size_t size >
		void value( const char* name, char ( &text )[ size ] ) {
			m_values.push_back( { name, ui_value_t::text, text, size } );
		}

		// a number that tells the document its width too, as <name>_width in characters. when its text gets longer or
		// shorter, <name>_lead tweens the room it takes there, from the same frame on. a whole number reads as one dash while the player isn't known; a text has
		// room for least characters at least.
		void number( const char* name, std::int32_t& value );

		template < std::size_t size >
		void number( const char* name, char ( &text )[ size ], std::size_t least = 1 ) {
			value( name, text );
			fitted( name, { nullptr, text, least } );
		}

		// a list the document goes through: the first count of these rows.
		template < typename row_t, std::size_t size, std::size_t field_count >
		void rows( const char* name, const ui_field_t ( &fields )[ field_count ], std::array< row_t, size >& rows,
		           std::size_t& count ) {
			value_t& list   = m_values.emplace_back( value_t{ name, ui_value_t::text, rows.data( ), sizeof( rows ) } );
			list.m_fields   = { fields, fields + field_count };
			list.m_row_size = sizeof( row_t );
			list.m_rows     = &count;
		}

	private:
		struct value_t {
			std::string m_name;
			ui_value_t  m_type;
			void*       m_data;
			std::size_t m_size;
			std::size_t m_place{ };   // in m_pushed
			bool        m_option{ };  // it changes only with the registry's say, so a frame needn't look

			// a list's; without fields it is a single value.
			std::vector< ui_field_t > m_fields{ };
			std::size_t               m_row_size{ };
			const std::size_t*        m_rows{ };
			std::size_t               m_pushed_rows{ };

			// what counts of its data now.
			std::size_t used( ) const noexcept {
				return m_rows ? *m_rows * m_row_size : m_size;
			}
		};

		struct number_t {
			const std::int32_t* m_value;  // else a text
			const char*         m_text;
			std::size_t         m_least;
			std::int32_t        m_width{ };  // of its text, in characters. the document reads both
			float               m_lead{ };   // the room before it: what is missing to the width it tweens to
			screen_fade_t       m_tween{ };
		};

		void        fitted( const char* name, const number_t& number );
		std::size_t length( const number_t& number ) const noexcept;

		bool bind( Ui& ui );
		bool bind( Ui& ui, value_t& value );
		void hold( bool held );
		bool shown( const hud_frame_t& frame );
		void fit_numbers( double now );
		void push_changes( );
		void take_options( const char* id, const option_values_t& values );

		hud_element_t m_element;
		std::string   m_state_name;  // in the demos: "hud_<id>"
		layout_t      m_placed_before{ };
		std::string   m_model_name;
		bool          m_mods_read_it{ };

		std::vector< option_t >      m_options;
		std::vector< std::int32_t* > m_option_values;
		std::deque< std::int32_t >   m_own_values;  // of the options only the document reads
		std::vector< value_t >       m_values;
		std::deque< number_t >       m_numbers;  // the UI keeps pointers into it
		std::vector< std::uint8_t >  m_pushed;   // every value's bytes as the document has them
		bool                         m_player_known{ };

		Ui*         m_joined_ui{ };
		Hud*        m_hud{ };
		ui_model_t  m_model{ invalid_model };
		std::size_t m_index{ };    // in the registry, as last found
		bool        m_live{ };     // it showed in the last frame
		bool        m_held{ };     // as the registry has it
		bool        m_editing{ };  // the editor was open then
		bool        m_fresh{ };

		std::uint64_t m_pushes{ };
	};

	// base is one of an element's own, for elements that share their code.
	template < typename element_t, typename base_t = HudElementBase >
	class HudElement : public SelfAdding< element_t, base_t > {
	protected:
		HudElement( const char* id, const char* label ) : SelfAdding< element_t, base_t >{ id, label } {
		}
	};
}
