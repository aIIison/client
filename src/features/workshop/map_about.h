#pragma once

#include "ui_bind.h"
#include "workshop/map_details.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// the part of the Workshop page's card that Steam is asked for: the map's facts, its description and its comments, as
// the document binds them. It keeps the last few maps' answers, so going back to one asks nothing again. Game thread
// only.
namespace p2sr::workshop {
	class MapAbout {
	public:
		// the maps whose answers are kept.
		static constexpr std::size_t kept_maps{ 16 };

		// a comment as the document binds it. Steam takes a thousand characters.
		struct row_t {
			char m_author[ 128 ];
			char m_written[ 32 ];
			char m_text[ 4096 ];
		};

		// what the document binds. a fact that isn't known is display::missing_text.
		struct shown_t {
			char                                m_rating[ 16 ]{ };  // "96%" of the votes are thumbs up
			char                                m_votes[ 24 ]{ };
			char                                m_subscribers[ 24 ]{ };
			char                                m_updated[ 32 ]{ };
			char                                m_description[ 8192 ]{ };  // or why there is none
			bool                                m_described{ };            // m_description is the author's
			bool                                m_waiting{ };              // m_description says that it is on its way
			bool                                m_commented{ };            // the comments came, or that there are none
			char                                m_comments[ 64 ]{ };       // how many there are
			std::array< row_t, shown_comments > m_rows{ };
			std::size_t                         m_row_count{ };
			std::int32_t                        m_turn{ };  // counts up when all of it is another map's
		};

		void bind( model_binder_t& bind );

		// the map the card shows: its page on the Workshop, 0 while that isn't known. true when it is another one now that
		// Steam has to be asked about.
		bool show( std::uint64_t item, bool offline );

		// whether something of the map shown is still missing, and could come.
		bool lacks_answers( ) const noexcept;

		// what Steam answered. one for another map than the card's is only kept.
		void set_details( map_details_t details );
		void set_comments( map_comments_t comments );
		void set_author( std::uint64_t author, const std::string& name );

		// Steam didn't answer.
		void fail( std::uint64_t item );

		// forgets every answer.
		void clear( );

		const shown_t& shown( ) const noexcept {
			return m_shown;
		}

	private:
		struct answers_t {
			std::uint64_t  m_item{ };
			bool           m_detailed{ };
			bool           m_commented{ };
			map_details_t  m_details;
			map_comments_t m_comments;
		};

		const answers_t* find( std::uint64_t item ) const noexcept;
		answers_t&       keep( std::uint64_t item );

		// the bound values.
		void write( );
		void write_note( const char* note );
		void write_details( const map_details_t& details );
		void write_comments( const map_comments_t& comments );

		std::vector< answers_t > m_answers;  // the one asked for last at the end

		// the map the card shows.
		bool          m_any{ };
		std::uint64_t m_item{ };
		bool          m_offline{ };
		bool          m_failed{ };

		shown_t m_shown;
	};
}
