#!/usr/bin/env python3
"""
cue_generator.py - Generates standard PlayStation 1 CUE sheets for BIN game dumps.
Usage:
    python3 cue_generator.py "path/to/game.bin"
"""

import sys
import os

def generate_cue(bin_path: str):
    if not os.path.exists(bin_path):
        print(f"[-] File not found: {bin_path}")
        return
        
    bin_name = os.path.basename(bin_path)
    base_name, _ = os.path.splitext(bin_path)
    cue_path = base_name + ".cue"
    
    cue_content = (
        f'FILE "{bin_name}" BINARY\n'
        f'  TRACK 01 MODE2/2352\n'
        f'    INDEX 01 00:00:00\n'
    )
    
    with open(cue_path, "w") as f:
        f.write(cue_content)
        
    print(f"[+] Successfully generated CUE sheet: {cue_path}")

if __name__ == "__main__":
    if len(sys.argv) < 2:
        print("Usage: python3 cue_generator.py <game.bin>")
    else:
        generate_cue(sys.argv[1])
