#pragma once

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

}
