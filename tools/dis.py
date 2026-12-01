"""python tools/dis.py <vram hex> [count]: disassemble the Glover ROM (VRAM = ROM + 0x800FF000)."""
import sys, rabbitizer
ROM = open(r'C:\Users\Administrator\Documents\Glover (USA).z64', 'rb').read()
a = int(sys.argv[1], 16); n = int(sys.argv[2]) if len(sys.argv) > 2 else 40
for i in range(n):
    v = a + i * 4; o = v - 0x800FF000
    w = int.from_bytes(ROM[o:o + 4], 'big')
    print(f'{v:08X} {w:08X} {rabbitizer.Instruction(w, v).disassemble()}')
