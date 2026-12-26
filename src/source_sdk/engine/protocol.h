#pragma once

#include <cstddef>
#include <cstdint>

// the messages between a server and its clients, network protocol 2001 (the Alien Swarm SDK's protocol.h;
// docs/re/coop.md, "Reading a coop demo's messages").
namespace p2sr::sdk {

	// the bits of a message's type. the name isn't in the public header.
	inline constexpr std::size_t NETMSG_TYPE_BITS{ 6 };

	// what a message is: the net_ ones go both ways, the svc_ ones from the server to a client.
	enum : std::uint32_t {
		net_NOP             = 0,
		net_Disconnect      = 1,
		net_File            = 2,
		net_SplitScreenUser = 3,
		net_Tick            = 4,
		net_StringCmd       = 5,
		net_SetConVar       = 6,
		net_SignonState     = 7,

		svc_ServerInfo        = 8,
		svc_SendTable         = 9,
		svc_ClassInfo         = 10,
		svc_SetPause          = 11,
		svc_CreateStringTable = 12,
		svc_UpdateStringTable = 13,
		svc_VoiceInit         = 14,
		svc_VoiceData         = 15,
		svc_Print             = 16,
		svc_Sounds            = 17,
		svc_SetView           = 18,
		svc_FixAngle          = 19,
		svc_CrosshairAngle    = 20,
		svc_BSPDecal          = 21,
		svc_SplitScreen       = 22,
		svc_UserMessage       = 23,
		svc_EntityMessage     = 24,
		svc_GameEvent         = 25,
		svc_PacketEntities    = 26,
		svc_TempEntities      = 27,
		svc_Prefetch          = 28,
		svc_Menu              = 29,
		svc_GameEventList     = 30,
		svc_GetCvarValue      = 31,
		svc_CmdKeyValues      = 32,

		// Portal 2's own, the paint map. the name is ours.
		svc_PaintmapData = 33,
	};

	// the bits of the length of an svc_PacketEntities' data.
	inline constexpr std::size_t DELTASIZE_BITS{ 20 };

	// and of a string table's. the name is ours.
	inline constexpr std::size_t string_table_length_bits{ 20 };

}
