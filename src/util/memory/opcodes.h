#pragma once

#include <cstdint>

// the bytes of the x86 instructions that the client reads and writes, by name.
namespace p2sr::x86 {

	// an instruction's first byte. in the names r is a register, rm a register or memory, imm a number, rel a
	// distance from the instruction's end and moffs an absolute address. plain enums: they are compared with code bytes.
	enum opcode_t : std::uint8_t {
		// arithmetic between a register and an operand.
		add_rm_r = 0x01,
		add_r_rm = 0x03,
		or_rm_r  = 0x09,
		or_r_rm  = 0x0b,
		and_rm_r = 0x21,
		and_r_rm = 0x23,
		sub_rm_r = 0x29,
		sub_r_rm = 0x2b,
		xor_rm_r = 0x31,
		xor_r_rm = 0x33,
		cmp_rm_r = 0x39,
		cmp_r_rm = 0x3b,

		// inc, dec, push and pop, each for all eight registers in a row.
		inc_eax  = 0x40,
		push_ebx = 0x53,
		push_ebp = 0x55,
		pop_eax  = 0x58,
		pop_edi  = 0x5f,

		// these go in front of another instruction.
		fs_prefix  = 0x64,
		gs_prefix  = 0x65,
		rep_prefix = 0xf3,

		push_imm32 = 0x68,
		push_imm8  = 0x6a,

		// arithmetic with a number: the ModRM byte says which.
		arithmetic_rm8_imm8 = 0x80,
		arithmetic_rm_imm32 = 0x81,
		arithmetic_rm_imm8  = 0x83,

		test_rm_r = 0x85,
		lea_r_m   = 0x8d,

		// mov, those of a number into a register for all eight in a row.
		mov_rm_r      = 0x89,
		mov_r_rm      = 0x8b,
		mov_eax_moffs = 0xa1,
		mov_moffs_eax = 0xa3,
		mov_al_imm8   = 0xb0,
		mov_bh_imm8   = 0xb7,
		mov_eax_imm32 = 0xb8,
		mov_ecx_imm32 = 0xb9,
		mov_ebx_imm32 = 0xbb,
		mov_edi_imm32 = 0xbf,
		mov_rm8_imm8  = 0xc6,
		mov_rm_imm32  = 0xc7,

		// calls, jumps and returns.
		je_rel8    = 0x74,
		ret_imm16  = 0xc2,
		ret        = 0xc3,
		call_rel32 = 0xe8,
		jmp_rel32  = 0xe9,
		jmp_rel8   = 0xeb,

		// the instruction that does nothing, and the breakpoint that fills the space between functions.
		nop  = 0x90,
		int3 = 0xcc,

		// a float's load or store, and inc, dec, call, jmp or push of an operand: the ModRM byte says which.
		float_group   = 0xd9,
		operand_group = 0xff,
	};

	// endbr32, a mark for the calls and jumps that take their target from a register or memory. it does nothing else.
	inline constexpr std::uint8_t endbr32[]{ rep_prefix, 0x0f, 0x1e, 0xfb };

	// the byte after it, ModRM: the instruction's operands, or which one of a group it is.
	enum modrm_t : std::uint8_t {
		at_eax        = 0x00,  // [eax]
		ecx_absolute  = 0x0d,  // ecx, [address]
		edx_absolute  = 0x15,  // edx, [address]
		call_absolute = 0x15,  // call [address]
		fstp_sib      = 0x1c,  // fstp dword, to where a SIB byte says
		call_edx_disp = 0x52,  // call [edx + a byte]
		add_ebx       = 0xc3,
		add_esp       = 0xc4,
		call_eax      = 0xd0,
		sub_esp       = 0xec,
		edi_edi       = 0xff,
	};

	// and the one after that when the address needs it, SIB.
	enum sib_t : std::uint8_t {
		ebx_and_address = 0x1d,  // [ebx + address]
		at_esp          = 0x24,  // [esp]
	};

}
