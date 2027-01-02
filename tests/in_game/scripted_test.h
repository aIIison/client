#pragma once

#include "component.h"
#include "test_mode.h"

// runs the script of -p2sr_test, and keeps what it says. a build for players is made without it, and start_core looks
// for it by its name.
namespace p2sr {
	class ScriptedTest : public SelfAdding< ScriptedTest, Component > {
	public:
		ScriptedTest( );

		void install( ) override;
		void remove( ) override;

	private:
		TestMode m_test;
	};
}
