#pragma once

// what a program that the game starts gets of the game, for the *_linux.cpp files only.
namespace p2sr::os {
	// in the child of a fork, right before it becomes the program: what the game has open closes then, except 0 to 2,
	// where it prints to. otherwise the program would have the game's files and ports, too, and hand them on.
	void close_files_on_exec( ) noexcept;
}
