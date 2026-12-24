#pragma once

#include "engine_signatures.h"
#include "interface.h"
#include "linux_build.h"
#include "virtual.h"

#include <cstddef>
#include <cstdint>

namespace p2sr::sdk {

	// the client's networked-variable tables, as the public SDK's dt_recv.h and client_class.h lay them out and Portal
	// 2's constructors write them (docs/re/coop.md, "Client entities"). plain data with no virtuals, so the same on
	// both compilers.
	struct RecvTable;

	// what a networked variable is sent as. a flag, a handle and a colour are integers.
	enum class SendPropType : std::int32_t {
		integer    = 0,
		real       = 1,
		vector     = 2,
		vector_xy  = 3,
		string     = 4,
		array      = 5,
		data_table = 6,
	};

	struct RecvProp {
		const char*  m_pVarName;
		SendPropType m_RecvType;
		std::int32_t m_Flags;
		std::int32_t m_StringBufferSize;
		bool         m_bInsideArray;
		const void*  m_pExtraData;
		RecvProp*    m_pArrayProp;
		void*        m_ArrayLengthProxy;
		void*        m_ProxyFn;
		void*        m_DataTableProxyFn;
		RecvTable*   m_pDataTable;  // a nested table (a base class or an embedded struct); null for a value
		std::int32_t m_Offset;      // bytes from the start of the enclosing object
		std::int32_t m_ElementStride;
		std::int32_t m_nElements;
		const char*  m_pParentArrayPropName;
	};

	struct RecvTable {
		RecvProp*    m_pProps;
		std::int32_t m_nProps;
		void*        m_pDecoder;
		const char*  m_pNetTableName;
		bool         m_bInitialized;
		bool         m_bInMainList;
	};

	struct ClientClass {
		void*        m_pCreateFn;
		void*        m_pCreateEventFn;
		const char*  m_pNetworkName;  // the server class name, e.g. "CPortal_Player"
		RecvTable*   m_pRecvTable;
		ClientClass* m_pNext;
		std::int32_t m_ClassID;
	};

	static_assert( sizeof( RecvProp ) == 0x3c, "Portal 2 RecvProp ABI changed" );
	static_assert( offsetof( RecvProp, m_pDataTable ) == 0x28, "Portal 2 RecvProp ABI changed" );
	static_assert( offsetof( RecvProp, m_Offset ) == 0x2c, "Portal 2 RecvProp ABI changed" );
	static_assert( offsetof( RecvTable, m_pNetTableName ) == 0x0c, "Portal 2 RecvTable ABI changed" );
	static_assert( offsetof( ClientClass, m_pNext ) == 0x10, "Portal 2 ClientClass ABI changed" );

	// bf_read, under the public SDK's field names (bitbuf.h). the engine hands DispatchUserMessage one that has
	// just started on the message's own bytes (docs/re/coop.md).
	struct bf_read {
		const char*          m_pDebugName;
		bool                 m_bOverflow;
		std::int32_t         m_nDataBits;
		std::uint32_t        m_nDataBytes;
		std::uint32_t        m_nInBufWord;  // the unread bits are at its bottom
		std::int32_t         m_nBitsAvail;
		const std::uint32_t* m_pDataIn;
		const std::uint32_t* m_pBufferEnd;
		const std::uint8_t*  m_pData;
	};

	static_assert( offsetof( bf_read, m_nDataBytes ) == 0x0c, "bf_read ABI changed" );
	static_assert( offsetof( bf_read, m_nInBufWord ) == 0x10, "bf_read ABI changed" );
	static_assert( offsetof( bf_read, m_nBitsAvail ) == 0x14, "bf_read ABI changed" );
	static_assert( offsetof( bf_read, m_pDataIn ) == 0x18, "bf_read ABI changed" );
	static_assert( offsetof( bf_read, m_pBufferEnd ) == 0x1c, "bf_read ABI changed" );
	static_assert( offsetof( bf_read, m_pData ) == 0x20, "bf_read ABI changed" );

	class C_BaseEntity;

	class IClientNetworkable final : public Interface {
	public:
		static constexpr std::size_t get_client_class_slot{ 2 };

		const ClientClass* GetClientClass( ) {
			return call_virtual< const ClientClass* >( this, get_client_class_slot );
		}
	};

	// VClientEntityList003: the client's entities by index. the interface has no destructor, so the slots are
	// the same on both compilers.
	class IClientEntityList final : public Interface {
	public:
		static constexpr const char* version{ "VClientEntityList003" };
		static constexpr std::size_t get_client_networkable_slot{ 0 };
		static constexpr std::size_t get_client_entity_slot{ 3 };
		static constexpr std::size_t get_highest_entity_index_slot{ 6 };

		// null for a free index.
		IClientNetworkable* GetClientNetworkable( int index ) {
			return call_virtual< IClientNetworkable*, int >( this, get_client_networkable_slot, index );
		}

		// the entity itself, where the networked fields are.
		C_BaseEntity* GetClientEntity( int index ) {
			return call_virtual< C_BaseEntity*, int >( this, get_client_entity_slot, index );
		}

		int GetHighestEntityIndex( ) {
			return call_virtual< int >( this, get_highest_entity_index_slot );
		}
	};

	// what the client draws an entity through. its slots are the same on both compilers (docs/re/viewmodel.md).
	class IClientRenderable final : public Interface {
	public:
		static constexpr std::size_t slot_count{ 45 };

		// what stands in front of its method table: MSVC's type data, or GCC's and the way to the whole object.
		static constexpr std::size_t words_before_table{ os::linux_build ? 2 : 1 };

		union {
			// the engine's model_t; null without one.
			Virtual< const void*( ), 8 > GetModel;

			Virtual< int( int flags, const void* instance ), 9 > DrawModel;

			// with one the game draws the model in a batch of models, and never calls its DrawModel.
			Virtual< void*( ), 44 > GetClientModelRenderable;
		};
	};
	static_assert( sizeof( IClientRenderable ) == 1, "nothing may stand before a Virtual" );

	// VClient016: what the engine tells the client, on a host and on a guest: its entities' stages, its levels
	// and the messages the server sends.
	class IBaseClientDLL final : public Interface {
	public:
		static constexpr const char* version{ "VClient016" };

		// Portal 2 has one slot more than the Alien Swarm SDK after Connect, and another before FrameStageNotify
		// (docs/re/engine_events.md).
		union {
			Virtual< void( ), 4 > Shutdown;
			Virtual< void( ), 6 > LevelInitPostEntity;
			Virtual< void( ), 7 > LevelShutdown;

			// the head of the client's list of networked classes.
			Virtual< ClientClass*( ), 8 > GetAllClasses;

			Virtual< void( bool active ), 11 > HudUpdate;

			// lets go of every held button, and the mouse starts afresh (docs/re/savestates.md).
			Virtual< void( ), 18 > IN_ClearStates;

			Virtual< void( int stage ), 35 > FrameStageNotify;

			// every user message the server sends reaches the client here (docs/re/coop.md). data is a bf_read.
			Virtual< bool( int type, void* data ), 36 > DispatchUserMessage;

			// what the engine's record command asks the client first (docs/re/engine_events.md, "Recording a demo to a
			// path"). false, with the reason in error, when the client won't record now.
			Virtual< bool( char* error, int size ), 50 > CanRecordDemo;
			Virtual< void( const char* name ), 51 >      OnDemoRecordStart;
		};
	};
	static_assert( sizeof( IBaseClientDLL ) == 1, "nothing may stand before a Virtual" );

}
