"""Copies an AVI file and writes a wrong picture size into its stream header, as some cameras do."""
import sys

data = bytearray(open(sys.argv[1], "rb").read())
at = data.index(b"strf") + 8
data[at + 4:at + 12] = (320).to_bytes(4, "little") + (240).to_bytes(4, "little")
open(sys.argv[2], "wb").write(data)
