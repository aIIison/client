#pragma once

#include <Windows.h>

// ntdll's module load notifications (documented as LdrRegisterDllNotification), for
// the *_windows.cpp files only.
namespace p2sr::os {
	struct unicode_string_t {
		USHORT m_length;  // in bytes
		USHORT m_maximum_length;
		PWSTR  m_buffer;
	};

	// what the callback gets for a loaded and for an unloaded module.
	struct dll_notification_t {
		ULONG                   m_flags;
		const unicode_string_t* m_full_name;
		const unicode_string_t* m_base_name;
		PVOID                   m_base;
		ULONG                   m_size;
	};

	inline constexpr ULONG dll_loaded{ 1 };

	// runs under the loader lock: it must not load a module or wait for another thread.
	using dll_notification_fn_t = VOID( CALLBACK* )( ULONG reason, const dll_notification_t* data, PVOID context );

	// for the life of the process. false when this Windows has no such notifications.
	inline bool register_dll_notification( dll_notification_fn_t callback ) noexcept {
		using register_fn_t = LONG( NTAPI* )( ULONG flags, dll_notification_fn_t callback, PVOID context,
		                                      PVOID * cookie );

		const auto register_callback = reinterpret_cast< register_fn_t >(
		    GetProcAddress( GetModuleHandleA( "ntdll.dll" ), "LdrRegisterDllNotification" ) );

		PVOID cookie{ };
		return register_callback && register_callback( 0, callback, nullptr, &cookie ) == 0;
	}
}
