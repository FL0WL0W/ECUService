#!/usr/bin/env python3
"""Regenerate the embedded E78 BAM loader with the PowerPC VLE toolchain."""

from build_e39_tiny_sbl import build


if __name__ == "__main__":
    build("E78", 0x40013000, 0x40014000, 0xC000)
