#pragma once

#include "component.h"
#include "console_commands.h"

namespace p2sr {

	// the game's own `noclip` flies wherever cheats are on, and a Solo Co-op run keeps them on for the robot switch. so
	// this wraps the command, and in Run mode only `noclip 0` goes through. game thread only.
	class NoclipGuard : public SelfAdding< NoclipGuard, Component > {
	public:
		NoclipGuard( );

		void first_frame( ) override;
		void remove( ) override;

	private:
		static NoclipGuard* m_instance;
		static void         noclip( const sdk::CCommand& command );

		CommandWrap m_noclip;
	};

}
