#pragma once

#include "component.h"
#include "console_commands.h"
#include "portal2_context.h"

namespace p2sr {

	// what the fixes share: the game's modules and interfaces, and the console commands they add. each fix is a class of
	// its own (component.h) that needs this one, so it goes in before them and out after them.
	class Fixes : public SelfAdding< Fixes, Component > {
	public:
		Fixes( );
		~Fixes( ) override;

		void install( ) override;
		void remove( ) override;
		void report( Report& report ) const override;

		const portal2_modules_t& modules( ) const noexcept {
			return m_modules;
		}

		const Portal2Interfaces& interfaces( ) const noexcept {
			return m_interfaces;
		}

		// where a fix finds the game's variables and adds commands of its own, which go with this. without the game's
		// console it finds and adds nothing.
		ConsoleCommandRegistry& commands( ) noexcept {
			return m_commands;
		}

	private:
		portal2_modules_t      m_modules;
		Portal2Interfaces      m_interfaces;
		ConsoleCommandRegistry m_commands;
	};

}
