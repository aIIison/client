#include "fixes_signatures.h"

namespace p2sr::game {

	namespace {
		fixes_signatures_t make_signatures( ) noexcept {
			fixes_signatures_t signatures{ };

			// hold_fov (#232, docs/re/fov.md): client.so keeps the layout
			// update as one function, so there is no second copy. three lazy
			// ConVarRefs are built in it; the one named "cl_fov" is used. the
			// SetValue is a cdecl call whose caller pops the arguments, so
			// skipping it is three nops. the cl_viewmodelfov ConVarRef is built
			// 0x410 bytes in, so the search reaches 0x500.
			signatures.fov_layout_add     = "55 89 E5 57 56 8D 75 D4 53 83 EC 58 C7 45 D4 00 00 00 00 56 C7 45 D8 00 00 00 00 C7 45 DC 00 00 00 00 C7 45 E0 00 00 00 00 C7 45 E4 00 00 00 00 E8 ? ? ? ? A1";
			signatures.fov_search_length  = 0x500;
			signatures.fov_cvar_ref       = "83 EC 08 68 ? ? ? ? 68 ? ? ? ? E8";
			signatures.xref_fov_cvar_name = 4;
			signatures.xref_fov_cvar_ref  = 9;
			signatures.fov_write          = "A1 ? ? ? ? 83 C4 18 8B 10 FF 75 BC 50 FF 52 04";
			signatures.xref_fov_write_ref = 1;
			signatures.fov_write_call     = 14;
			signatures.fov_write_skip     = "90 90 90";

			// the cl_viewmodelfov write right after it (#248): built the same
			// way, a cdecl call too.
			signatures.viewmodel_fov_cvar_ref       = signatures.fov_cvar_ref;
			signatures.xref_viewmodel_fov_cvar_name = signatures.xref_fov_cvar_name;
			signatures.xref_viewmodel_fov_cvar_ref  = signatures.xref_fov_cvar_ref;
			signatures.viewmodel_fov_write          = "A1 ? ? ? ? 59 5B 8B 10 FF 75 C0 50 FF 52 04";
			signatures.xref_viewmodel_fov_write_ref = 1;
			signatures.viewmodel_fov_write_call     = 13;
			signatures.viewmodel_fov_write_skip     = "90 90 90";
			return signatures;
		}
	}

	// Portal 2 on Linux. only hold_fov has Linux signatures so far; the
	// performance fixes wait for #100, so their fields stay null or 0, they
	// fail closed and p2sr_status lists their rows as unavailable.
	const fixes_signatures_t& portal2_fixes_signatures( ) noexcept {
		static const fixes_signatures_t signatures = make_signatures( );
		return signatures;
	}

}
