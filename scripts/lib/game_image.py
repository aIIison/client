"""The game's modules as files: a 32-bit PE or ELF laid out as the loader maps it, and searches in it.

scripts/check_signatures.py and scripts/shorten_signatures.py use it. Only reads the files.
"""
import bisect
import hashlib
import re
import struct
from pathlib import Path

PE_EXECUTE = 0x20000000
PE_EXPORTS = 0x60  # DataDirectory[ IMAGE_DIRECTORY_ENTRY_EXPORT ] in the optional header
PE_RELOCATIONS = 0x88  # and [ IMAGE_DIRECTORY_ENTRY_BASERELOC ]
PE_HIGHLOW = 3
ELF_LOAD, ELF_DYNAMIC, ELF_EXECUTE = 1, 2, 1
ELF_DISTANCE, ELF_RELATIVE = 2, 8  # R_386_PC32, R_386_RELATIVE
DT_STRTAB, DT_SYMTAB, DT_REL, DT_RELSZ = 5, 6, 17, 18

# the loader puts a module at a multiple of this, so the low bits of an address in it never change.
PE_ALIGNMENT, ELF_ALIGNMENT = 0x10000, 0x1000

# characters for the bytes that the loader writes: any byte, one of an import's address, and from LOW_BITS on one whose
# low four bits are known.
ANY, IMPORT, LOW_BITS = chr(0x100), chr(0x101), 0x110

BRANCHES = (0xe8, 0xe9)
BRANCH_SIZE = 5


class Pattern:
    """A signature's bytes; None fits any."""

    def __init__(self, values):
        self.values = values

        # the longest run without a wildcard is looked for first, which is far quicker than the whole.
        runs = re.finditer(b'\x01+', bytes(value is not None for value in values))
        longest = max(runs, key=lambda run: len(run[0]), default=None)
        self.anchor = longest.start() if longest else 0
        self.run = bytes(values[longest.start():longest.end()]) if longest else b''

        expression = b''.join(b'.' if value is None else re.escape(bytes([value])) for value in values)
        self.fits = re.compile(expression, re.S).match

    def __str__(self):
        return ' '.join('?' if value is None else f'{value:02X}' for value in self.values)


class Image:
    """A module as the loader maps it. Places in it are offsets from its start; base is what a tool adds to them."""

    def __init__(self, path):
        self.path = Path(path)
        self.name = self.path.name
        raw = self.path.read_bytes()
        self.sha256 = hashlib.sha256(raw).hexdigest()

        self.ranges = []      # what the client searches (src/util/memory/pattern.h)
        self.code = []        # the parts that can run
        self.relocated = {}   # where the loader writes an address, and the import's name when it is one
        self.symbols = {}     # an ELF's places that a symbol fills in, and where that symbol is
        self.calls = set()    # those that get how far away it is, as in a call
        self.exports = set()  # the names it exports
        self._loaded = None
        self._functions = None

        if raw[:2] == b'MZ':
            self._map_pe(raw)
        elif raw[:5] == b'\x7fELF\x01':
            self._map_elf(raw)
        else:
            raise ValueError(f'{path} is neither a 32-bit PE nor a 32-bit ELF')

    def _map_pe(self, raw):
        header, = struct.unpack_from('<I', raw, 0x3c)
        count, = struct.unpack_from('<H', raw, header + 6)
        optional_size, = struct.unpack_from('<H', raw, header + 20)
        optional = header + 24
        self.base, = struct.unpack_from('<I', raw, optional + 28)
        self.alignment = PE_ALIGNMENT
        size, headers_size = struct.unpack_from('<II', raw, optional + 56)

        # the headers and each section to its place.
        mapped = bytearray(size)
        mapped[:headers_size] = raw[:headers_size]
        for index in range(count):
            section = optional + optional_size + 40 * index
            virtual_size, start, raw_size, raw_start = struct.unpack_from('<IIII', raw, section + 8)
            flags, = struct.unpack_from('<I', raw, section + 36)
            used = min(raw_size, virtual_size or raw_size)
            mapped[start:start + used] = raw[raw_start:raw_start + used]
            if flags & PE_EXECUTE:
                self.code.append((start, start + (virtual_size or raw_size)))

        self.data = bytes(mapped[:size])
        self.ranges = [(0, size)]

        # the addresses that change when the module isn't at its own base, a page a block.
        at, table_size = struct.unpack_from('<II', raw, optional + PE_RELOCATIONS)
        end = at + table_size
        while at < end:
            page, block = struct.unpack_from('<II', self.data, at)
            if block < 8:
                break

            for entry, in struct.iter_unpack('<H', self.data[at + 8:at + block]):
                if entry >> 12 == PE_HIGHLOW:
                    self.relocated[page + (entry & 0xfff)] = None

            at += block

        exports, = struct.unpack_from('<I', raw, optional + PE_EXPORTS)
        if exports:
            count, _, names = struct.unpack_from('<III', self.data, exports + 24)
            self.exports = {self.text(self.u32(names + 4 * index)) for index in range(count)}

    def _map_elf(self, raw):
        table, = struct.unpack_from('<I', raw, 28)
        entry_size, count = struct.unpack_from('<HH', raw, 42)
        segments = [struct.unpack_from('<IIIIIII', raw, table + entry_size * index) for index in range(count)]

        # each loaded segment to its place.
        self.base = 0
        self.alignment = ELF_ALIGNMENT
        loaded = [segment for segment in segments if segment[0] == ELF_LOAD]
        mapped = bytearray(max(start + memory_size for _, _, start, _, _, memory_size, _ in loaded))
        for _, offset, start, _, file_size, memory_size, flags in loaded:
            mapped[start:start + file_size] = raw[offset:offset + file_size]
            self.ranges.append((start, start + memory_size))
            if flags & ELF_EXECUTE:
                self.code.append((start, start + memory_size))

        self.data = bytes(mapped)

        dynamic = next((segment for segment in segments if segment[0] == ELF_DYNAMIC), None)
        if dynamic:
            entries = struct.iter_unpack('<II', self.data[dynamic[2]:dynamic[2] + dynamic[5] // 8 * 8])
            self._read_elf_symbols(dict(entries))

    def _read_elf_symbols(self, dynamic):
        symbols, names = dynamic.get(DT_SYMTAB, 0), dynamic.get(DT_STRTAB, 0)
        start = dynamic.get(DT_REL, 0)

        # the names come right after the symbols. one without an address is an import.
        for name, address in struct.iter_unpack('<II8x', self.data[symbols:symbols + (names - symbols) // 16 * 16]):
            if address:
                self.exports.add(self.text(names + name))

        for place, info in struct.iter_unpack('<II', self.data[start:start + dynamic.get(DT_RELSZ, 0)]):
            if info & 0xff == ELF_RELATIVE or not info >> 8:
                self.relocated[place] = None
                continue

            # a symbol of this module has an address; any other is an import.
            name, address = struct.unpack_from('<II', self.data, symbols + 16 * (info >> 8))
            self.symbols[place] = address
            self.relocated[place] = None if address else self.text(names + name)
            if info & 0xff == ELF_DISTANCE:
                self.calls.add(place)

    def text(self, start):
        return self.data[start:self.data.index(0, start)].decode('ascii', 'replace')

    def u32(self, place):
        return struct.unpack_from('<I', self.data, place)[0]

    def address(self, place):
        return f'0x{self.base + place:08X}'

    def is_code(self, place):
        return any(start <= place < end for start, end in self.code)

    def contains(self, place):
        return any(start <= place < end for start, end in self.ranges)

    def find(self, pattern, most=2):
        """Where a pattern fits, at most so many."""
        found = []
        if not pattern.run:
            return found

        for start, end in self.ranges:
            at = self.data.find(pattern.run, start + pattern.anchor, end)
            while at >= 0 and len(found) < most:
                place = at - pattern.anchor
                if place + len(pattern.values) <= end and pattern.fits(self.data, place):
                    found.append(place)

                at = self.data.find(pattern.run, at + 1, end)

        return found

    def _loaded_address(self, place):
        """The characters for the four bytes that the loader writes at a place."""
        symbol = self.symbols.get(place)
        if symbol == 0:
            return IMPORT * 4

        # how far a symbol of this module is from here is the same at each start.
        value = self.u32(place) + (symbol or 0)
        if place in self.calls:
            return struct.pack('<I', (value - place) % 2 ** 32).decode('latin-1')

        first, second = value % 0x100, value // 0x100 % 0x100
        known = chr(second) if self.alignment == PE_ALIGNMENT else chr(LOW_BITS + second % 16)
        return chr(first) + known + ANY * 2

    def _as_loaded(self):
        """The module as a text with a character for each byte. The addresses in it aren't the same at each start, so
        their bytes have characters of their own."""
        pieces, end = [], 0
        for place in sorted(self.relocated):
            pieces += [self.data[end:place].decode('latin-1'), self._loaded_address(place)]
            end = place + 4

        return ''.join(pieces) + self.data[end:].decode('latin-1')

    def fits_once(self, pattern):
        """Whether a pattern fits in one place, and only there, whatever address the module is loaded at."""
        # quick, and most patterns fail here already.
        places = self.find(pattern)
        if len(places) != 1:
            return False

        if self._loaded is None:
            self._loaded = self._as_loaded()

        # a byte that the loader changes must not be written out.
        here = self._loaded[places[0]:places[0] + len(pattern.values)]
        if any(value is not None and character >= ANY for value, character in zip(pattern.values, here)):
            return False

        # the pattern's byte, or one that the loader can make the same.
        def fitting(value):
            return '.' if value is None else f'[\\x{value:02x}{chr(LOW_BITS + value % 16)}{ANY}{IMPORT}]'

        search = re.compile(''.join(map(fitting, pattern.values)), re.S).search
        count, match = 0, search(self._loaded)
        while match and count < 2:
            imported = [value is not None and character == IMPORT for value, character in zip(pattern.values, match[0])]

            # an import can be anywhere, but three bytes of its address are never the pattern's by chance.
            if sum(imported) < 3:
                count += 1

            match = search(self._loaded, match.start() + 1)

        return count == 1

    def branch_target(self, place):
        """Where the call or jump at a place goes, or None when it is neither."""
        if self.data[place] not in BRANCHES:
            return None

        symbol = self.symbols.get(place + 1)
        if symbol:
            return symbol

        displacement, = struct.unpack_from('<i', self.data, place + 1)
        return place + BRANCH_SIZE + displacement

    def leads_to(self, place, size):
        """What marked bytes lead to: a place, an import's name, or None when they are no call, jump or address."""
        operand = place + 1 if size == BRANCH_SIZE else place
        name = self.relocated.get(operand)
        if name:
            return name

        if size == BRANCH_SIZE:
            return self.branch_target(place)

        if size != 4 or operand not in self.relocated:
            return None

        return self.symbols.get(operand) or self.u32(operand) - self.base

    # -- functions, for the closest one in another build --

    def functions(self):
        """Where the functions start: what is called or has its address taken, at the alignment compilers use."""
        if self._functions is None:
            called = set()
            for start, end in self.code:
                for match in re.finditer(b'\xe8', self.data[start:end - BRANCH_SIZE]):
                    called.add(self.branch_target(start + match.start()))

            for place in self.relocated:
                if place + 4 <= len(self.data):
                    called.add(self.symbols.get(place) or self.u32(place) - self.base)

            self._functions = sorted(place for place in called if place % 16 == 0 and self.is_code(place))

        return self._functions

    def function_at(self, place):
        """Where the function a place is in starts and ends."""
        functions = self.functions()
        index = bisect.bisect_right(functions, place) - 1
        if index < 0:
            return place, place

        end = functions[index + 1] if index + 1 < len(functions) else len(self.data)
        return functions[index], end

    def _operand(self, place):
        """Where the four bytes start that a build has of its own, when the instruction at a place has them."""
        if place in self.relocated:
            return place

        # a call, a jump, and a jump on a condition (0F 80 to 0F 8F), when it goes to code or to an import.
        first = self.data[place]
        operand = place + 2 if first == 0x0f else place + 1
        conditional = first == 0x0f and self.data[place + 1] & 0xf0 == 0x80
        if first not in BRANCHES and not conditional:
            return None

        target = operand + 4 + struct.unpack_from('<i', self.data, operand)[0]
        return operand if operand in self.relocated or self.is_code(target) else None

    def masked(self, start, end):
        """The bytes from start to end; None where a build has its own addresses."""
        end = min(end, len(self.data) - BRANCH_SIZE - 1)
        values = list(self.data[start:end])

        for place in range(start, end):
            operand = self._operand(place)
            if operand is None:
                continue

            for index in range(operand - start, min(operand - start + 4, len(values))):
                values[index] = None

        return values
