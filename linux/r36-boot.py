#!/usr/bin/env python3
"""Boot partition helper for stage.sh (no dtc needed).

  r36-boot.py dtb <in.dtb> <out.dtb> [otg]   our device tree: the vendor's, with
    - the SD slot (dwmmc@ff370000) in plain high-speed mode (50 MHz, 3.3 V): the sd-uhs-* properties are removed.
      In SDR104 (100 MHz, 1.8 V) the kernel's tuning failed at random on this board (`mmc1: tuning execution
      failed`), and with no card the boot stopped in the initramfs's (invisible) debug shell.
    - with "otg": the OTG controller (usb@ff300000) able to be a USB device: dr_mode "host" -> "otg" (USB modes).
"""
import struct
import sys

NOP = struct.pack('>I', 4)
SD_UHS = {'sd-uhs-sdr104', 'sd-uhs-sdr50', 'sd-uhs-sdr25', 'sd-uhs-sdr12'}


def dtb(src, dst, otg):
    blob = bytearray(open(src, 'rb').read())
    magic, _, off_struct, off_strings = struct.unpack_from('>IIII', blob, 0)
    assert magic == 0xd00dfeed, 'not a device tree'
    path, pos, removed, otg_done = [], off_struct, set(), False
    while True:
        token, = struct.unpack_from('>I', blob, pos)
        start = pos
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
            data_end = (pos + size + 3) & ~3
            if path[-1:] == ['dwmmc@ff370000'] and name in SD_UHS:
                blob[start:data_end] = NOP * ((data_end - start) // 4)   # same length: the property is gone
                removed.add(name)
            if otg and path[-1:] == ['usb@ff300000'] and name == 'dr_mode':
                assert blob[pos:pos + size] == b'host\0', bytes(blob[pos:pos + size])
                blob[pos:pos + size] = b'otg\0\0'       # same length: the string reads "otg"
                otg_done = True
            pos = data_end
        elif token == 4:                                # nop
            pass
        elif token == 9:                                # end
            break
        else:
            raise SystemExit(f'bad device tree token {token}')
    assert removed == SD_UHS, f'dwmmc@ff370000 sd-uhs-* not all found: {sorted(removed)}'
    assert otg_done or not otg, 'usb@ff300000 dr_mode not found'
    open(dst, 'wb').write(blob)


if __name__ == '__main__':
    args = sys.argv[1:]
    if len(args) not in (3, 4) or args[0] != 'dtb' or args[3:] not in ([], ['otg']):
        raise SystemExit(__doc__)
    dtb(args[1], args[2], otg=args[3:] == ['otg'])
