#!/usr/bin/env python3
"""Boot partition helper for stage.sh (no dtc needed).

  r36-boot.py dtb-otg <in.dtb> <out.dtb>     the same device tree with the OTG controller (usb@ff300000)
                                             able to be a USB device: dr_mode "host" -> "otg"
"""
import struct
import sys


def dtb_otg(src, dst):
    blob = bytearray(open(src, 'rb').read())
    magic, _, off_struct, off_strings = struct.unpack_from('>IIII', blob, 0)
    assert magic == 0xd00dfeed, 'not a device tree'
    path, pos, done = [], off_struct, False
    while True:
        token, = struct.unpack_from('>I', blob, pos)
        pos += 4
        if token == 1:                                  # begin node
            end = blob.index(b'\0', pos)
            path.append(blob[pos:end].decode())
            pos = (end + 4) & ~3
        elif token == 2:                                # end node
            path.pop()
        elif token == 3:                                # property
            size, name_off = struct.unpack_from('>II', blob, pos)
            pos += 8
            name = blob[off_strings + name_off:blob.index(b'\0', off_strings + name_off)].decode()
            if path[-1:] == ['usb@ff300000'] and name == 'dr_mode':
                assert blob[pos:pos + size] == b'host\0', bytes(blob[pos:pos + size])
                blob[pos:pos + size] = b'otg\0\0'       # same length: the string reads "otg"
                done = True
            pos = (pos + size + 3) & ~3
        elif token == 4:                                # nop
            pass
        elif token == 9:                                # end
            break
        else:
            raise SystemExit(f'bad device tree token {token}')
    assert done, 'usb@ff300000 dr_mode not found'
    open(dst, 'wb').write(blob)


if __name__ == '__main__':
    if len(sys.argv) != 4 or sys.argv[1] != 'dtb-otg':
        raise SystemExit(__doc__)
    dtb_otg(sys.argv[2], sys.argv[3])
