#!/usr/bin/env python3
"""
generate_memcard.py - Creates standard 128 KB PlayStation 1 Memory Card images (.mcr)
PS1 Memory Card format:
- Total size: 131,072 bytes (128 KB)
- 16 frames of 8 KB (total 1024 frames of 128 bytes)
- Frame 0 (Sector 0): Header with 'MC' signature (0x4D, 0x43) and XOR checksum
- Frames 1-15: Directory entries for 15 save blocks (0xA0 = Free block)
- Frames 16-1023: Data storage blocks
"""

import sys
import os

def create_formatted_memcard(filepath: str):
    data = bytearray(131072)
    
    # Frame 0: Header frame
    data[0] = 0x4D  # 'M'
    data[1] = 0x43  # 'C'
    
    # Calculate Frame 0 checksum (XOR of bytes 0..126)
    chk = 0
    for i in range(127):
        chk ^= data[i]
    data[127] = chk
    
    # Frames 1 to 15: Directory entries (15 blocks, each 128 bytes)
    for block in range(1, 16):
        offset = block * 128
        # Block allocation status: 0xA0 = free block (unallocated)
        data[offset + 0] = 0xA0
        data[offset + 1] = 0x00
        data[offset + 2] = 0x00
        data[offset + 3] = 0x00
        # Calculate XOR checksum for directory frame
        dchk = 0
        for i in range(127):
            dchk ^= data[offset + i]
        data[offset + 127] = dchk
        
    os.makedirs(os.path.dirname(os.path.abspath(filepath)), exist_ok=True)
    with open(filepath, 'wb') as f:
        f.write(data)
    print(f"[+] Successfully generated formatted PS1 Memory Card (128 KB): {filepath}")

if __name__ == '__main__':
    target_dir = sys.argv[1] if len(sys.argv) > 1 else '.'
    create_formatted_memcard(os.path.join(target_dir, 'memcard1.mcr'))
    create_formatted_memcard(os.path.join(target_dir, 'memcard2.mcr'))
