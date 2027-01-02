#pragma once

#include "component.h"
#include "match_lobby_state.h"
#include "progress_reset.h"

#include <cstdint>
#include <string>
#include <vector>

namespace p2sr {
	struct console_line_t;
}

// test mode: a coop session and a finished progress of their own for two copies of the game on one computer, which share
// a Steam account (docs/testing-coop.md). the guest joins over loopback. a reset is still the game's own, which
// clears what the account has saved. game thread only.
namespace p2sr::coop_lobby {
	class TestSession : public SelfAdding< TestSession, Component > {
	public:
		TestSession( );

		// from now on the lobby and the progress are these, and the guest joins the host's server on that port. false
		// outside test mode.
		bool pair( const char* folder, int port );

		bool on( ) const noexcept {
			return !m_folder.empty( );
		}

		const lobby_state_t& state( ) const noexcept {
			return m_state;
		}

		// what MatchLobby does with a real one.
		bool host( const char* map, lobby_mode_t mode );
		bool join( );
		bool start( );
		bool leave( );

		coop_progress_t progress( ) const noexcept;

		// one line of what the game has stored, as its console says it: "MP.complete.<map> = <value>".
		void take_line( const char* line );

		// the maps the pretended progress has, all finished. later the same ones again.
		void finish_maps( std::vector< std::string > maps );
		void finish_every_map( ) noexcept;

	private:
		struct map_t {
			std::string m_name;
			bool        m_finished{ true };
		};

		// how far the host is, as its file says it.
		enum class host_stage_t : std::int32_t {
			lobby,
			starts,  // its map loads
			runs,    // and takes players
		};

		void on_frame( const frame_event_t& event );
		void look_at_partner( );
		void follow_host( const std::string& text );
		void read_console( );
		void tell( host_stage_t stage );

		std::string file_of( bool host ) const;

		std::string          m_folder;
		int                  m_port{ };
		lobby_state_t        m_state{ };
		host_stage_t         m_stage{ };
		std::vector< map_t > m_maps;
		float                m_waited{ };
		std::uint64_t        m_next_line{ };  // the console's first line that wasn't read yet
	};
}
