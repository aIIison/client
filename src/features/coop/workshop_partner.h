#pragma once

#include "component.h"

#include <cstdint>

// a coop workshop map's end and its Next map, between two players who run the client (docs/re/coop.md). only the host's
// game sees the map's end, so the host tells its guest, and asks whether the guest has the next map too. game thread
// only.
namespace p2sr::coop {
	// the kind of its lines, in both directions.
	inline constexpr const char* workshop_line_kind{ "workshop" };

	struct workshop_end_t {
		std::int32_t  m_ticks;
		std::uint32_t m_not_legal;  // what kept the host's attempt from counting, as bits of run_mode::reason_t
		bool          m_shown;      // the panel opens; not when another level loads at once
		bool          m_can_go_on;  // there is still a picture to go on with
	};

	enum class partner_map_t : std::uint8_t {
		unknown,  // it was asked, or there is no answer yet
		missing,
		here,
		no_client,  // a partner on the stock game can't be asked
	};

	class WorkshopPartner : public SelfAdding< WorkshopPartner, Component > {
	public:
		struct sources_t {
			// a line to the other player: false without a partner who runs the client.
			bool ( *m_tell_guest )( void* context, const char* message );
			bool ( *m_tell_host )( void* context, const char* message );

			// the guest: the map ended, and whether a map is on this PC.
			bool ( *m_ended )( void* context, const workshop_end_t& end );
			bool ( *m_has_map )( void* context, std::uint64_t number );

			// the host: the guest answered.
			void ( *m_answered )( void* context );
			void* m_context;
		};

		WorkshopPartner( );

		void install( ) override;
		void remove( ) override;

		// false when one is missing.
		bool install( const sources_t& sources );

		// the host's half.
		bool tell_end( const workshop_end_t& end );

		// whether the guest has the map with this number; the first call for a map asks.
		partner_map_t partner_has( std::uint64_t number );

		// the next map is asked about anew: the guest may have got it since, or be another one.
		void forget( ) noexcept {
			m_asked  = 0;
			m_answer = partner_map_t::unknown;
		}

		// the other player's words, after workshop_line_kind. false for a line that isn't whole. the guest acts on them
		// in its next frame: the game lets no command run inside one that the server sent.
		bool take_from_host( std::int32_t count, const char* const* words );
		bool take_from_guest( std::int32_t count, const char* const* words );
		void frame( );

	private:
		bool map_here( std::uint64_t number ) const;

		sources_t m_sources{ };

		// the guest: what the host said since the last frame.
		workshop_end_t m_end{ };
		bool           m_has_end{ };
		std::uint64_t  m_question{ };

		// the host: the map asked about, and the answer.
		std::uint64_t m_asked{ };
		partner_map_t m_answer{ partner_map_t::unknown };
	};
}
