#pragma once

#include "function.h"
#include "game_modules.h"
#include "interface.h"
#include "linux_build.h"
#include "method_table.h"
#include "on_linux.h"
#include "virtual.h"

#include <cstdint>

// the client's HUD panels.
namespace p2sr::sdk {

	struct bf_read;

	// coop's score panel, the portal and step counts (docs/re/coop_hud.md).
	class CHudMultiplayerBasicInfo {
	public:
		// GCC has the same body for the panel's own table right before this one, and only the next function's first
		// bytes tell the two apart.
		static inline Function< bool( CHudMultiplayerBasicInfo* panel ) > ShouldDraw{
		    client,
		    "8B 0D ? ? ? ? 85 C9 74 28 8B 01 8B 90 84 00 00 00 FF D2 84 C0 74 1A 8B 0D ? ? ? ? 8B 01 8B 90 0C 01 00 00 "
		    "FF D2 84 C0 75 06 B8 01 00 00 00 C3 33 C0 C3",
		    on_linux( "A1 ? ? ? ? 85 C0 74 3F 83 EC 18 8B 10 50 FF 92 88 00 00 00 83 C4 10 84 C0 75 0C 31 C0 83 C4 0C "
		              "C3 8D B6 00 00 00 00 A1 ? ? ? ? 83 EC 0C 8B 10 50 FF 92 10 01 00 00 83 C4 10 83 F0 01 83 C4 0C "
		              "C3 8D 74 26 00 90 31 C0 C3 8D 74 26 00 90 53 83 EC 20" ) };
	};

	// challenge mode's Portals and Time panel (docs/re/cm_hud.md).
	class CHUDChallengeStats {
	public:
		// another panel's is the same on Linux, up to the next function's first bytes.
		static inline Function< bool( CHUDChallengeStats* panel ) > ShouldDraw{
		    client, "56 8B F1 E8 ? ? ? ? 84 C0 74 08 8B CE 5E E9 ? ? ? ? 32 C0 5E C3",
		    on_linux( "53 83 EC 14 8B 5C 24 1C 53 E8 ? ? ? ? 83 C4 10 84 C0 75 0B 83 C4 08 31 C0 5B C3 8D 74 26 00 89 "
		              "5C 24 10 83 C4 08 5B E9 ? ? ? ? 66 90 90 B8" ) };
	};

	// the chat (docs/re/chat.md). GCC has three more slots before its methods.
	class CHudChat final : public Interface {
	public:
		union {
			// formats a line and adds it to the chat.
			Virtual< void( int player, int filter, const char* format, ... ), 22, on_linux( 25 ) > ChatPrintf;

			// opens the chat box, for the say and say_team binds.
			Virtual< void( int mode ), 23, on_linux( 26 ) > StartMessageMode;
		};

		// split screen has a chat for each player, but they share this one.
		static inline MethodTable< CHudChat > table{ client, class_name( ".?AVCHudChat@@" ), on_linux( "8CHudChat" ) };

		// StartMessageMode's modes, and what its box is open for: 0 while it is closed.
		static constexpr int mode_say{ 1 };
		static constexpr int mode_say_team{ 2 };

		int MessageMode( ) {
			return field< int >( os::linux_build ? 0x1f4 : 0x208 );
		}

		// a player's line came in.
		static inline Function< void( CHudChat* chat, bf_read* message ) > MsgFunc_SayText2{
		    client, "55 8B EC 81 EC 04 0F 00 00 53 56 8B 75 08 89 4D FC 8B 4E 14 57 83 F9 08 7C 60",
		    on_linux( "55 57 56 53 81 EC 1C 1B 00 00 8B 9C 24 34 1B 00 00 8B 43 14 8B 53 10 83 F8 07 89 54 24 04 0F 8F "
		              "? ? ? ? 8B 73 1C 8B 4B 18" ) };
	};
	static_assert( sizeof( CHudChat ) == 1, "nothing may stand before a Virtual" );

	// the crosshair and its portal indicator (docs/re/crosshair.md).
	class CHUDQuickInfo {
	public:
		// the HUD asks it every frame ("When the game draws its crosshair").
		static inline Function< bool( CHUDQuickInfo* panel ) > ShouldDraw{
		    client,
		    "57 8B F9 83 BF ? ? ? ? 00 74 ? 83 BF ? ? ? ? 00 74 ? 83 BF ? ? ? ? 00 74 ? 83 BF ? ? ? ? 00 74 ? E8 ? ? ? "
		    "? 8B 10 8B C8 8B 42 70 FF D0 84 C0 75 04 32 C0 5F C3 56 6A FF E8",
		    on_linux( "57 56 53 8B 5C 24 10 8B 83 ? ? ? ? 85 C0 74 ? 8B 83 ? ? ? ? 85 C0 74 ? 8B 83 ? ? ? ? 85 C0 74 ? "
		              "8B 83 ? ? ? ? 85 C0 74 ? E8 ? ? ? ? 83 EC 0C 8B 10 50 FF 52 74 83 C4 10 84 C0 75" ) };

		// it stores the crosshair's sizes: 1 is the offset of the dots' distance from the centre, 2 and 3 of the
		// brackets' width and height, 4 of their scale.
		static inline Function< void( CHUDQuickInfo* panel, void* scheme ) > ApplySchemeSettings{
		    client,
		    "55 8B EC 8B 45 08 56 50 8B F1 E8 ? ? ? ? 8B 16 F3 0F 10 05 ? ? ? ? B8 0A 00 00 00 89 86 [1: ? ? ? ?] 89 "
		    "86 [3: ? ? ? ?] 8B 82 ? ? ? ? 6A 00 8B CE C7 86 [2: ? ? ? ?] 06 00 00 00 F3 0F 11 86 [4: ? ? ? ?]",
		    on_linux( "53 83 EC 10 8B 5C 24 18 FF 74 24 1C 53 E8 ? ? ? ? 8B 03 C7 83 [1: ? ? ? ?] 0A 00 00 00 C7 83 "
		              "[2: ? ? ? ?] 06 00 00 00 C7 83 [3: ? ? ? ?] 0A 00 00 00 C7 83 [4: ? ? ? ?] 00 00 80 3F" ) };

		// draws the crosshair's four dots, or the one in its centre. the name is ours.
		static inline Function< void( CHUDQuickInfo* panel, std::uint32_t colour, float alpha ) > DrawDots{
		    client,
		    "55 8B EC 83 EC 08 | 53 56 57 8B D9 E8 ? ? ? ? 99 2B C2 8B F0 D1 FE E8 ? ? ? ? 8B 0D ? ? ? ? F3 0F 10 45 "
		    "0C",
		    on_linux( "55 57 56 53 83 EC 1C | F3 0F 10 44 24 38 8B 6C 24 30 8B 7C 24 34 F3 0F 11 44 24 0C E8 ? ? ? ? "
		              "89 C2 C1 EA 1F 8D 34 02 E8" ) };
	};

}
