#!/usr/bin/env python3
"""Verify SYSINIT's resident bootstrap file attributes in a real QEMU guest."""
import shutil
import struct
import subprocess
import sys
import tempfile
import time
from pathlib import Path

from qemu_sysboot_m217 import ROOT, add_sysinit_alias_fixture


def main():
    qemu = shutil.which('qemu-system-i386')
    nm = shutil.which('i686-elf-nm') or shutil.which('nm')
    if not qemu or not nm:
        print('QEMU and an ELF-capable nm are required', file=sys.stderr)
        return 77
    symbols = subprocess.check_output([nm, '-S', str(ROOT/'build/sys.exe')], text=True)
    match = next((line.split() for line in symbols.splitlines()
                  if line.endswith(' executive_sysinit_file_attributes')), None)
    if not match:
        raise RuntimeError('resident SYSINIT attribute symbol is missing')
    address, size = int(match[0], 16), int(match[1], 16)
    if size != 3 * 532:
        raise RuntimeError('unexpected SYSINIT attribute record size')
    with tempfile.TemporaryDirectory(prefix='sysinit-attributes-', dir=ROOT/'build') as temp:
        directory = Path(temp)
        for present in (False, True, "fragmented", "independent", "invalid"):
            disk, serial, dump = (directory/'disk.img', directory/'serial.log',
                                  directory/'memory.bin')
            serial.unlink(missing_ok=True)
            dump.unlink(missing_ok=True)
            shutil.copyfile(ROOT/'portdisk.img', disk)
            if present:
                add_sysinit_alias_fixture(disk, True)
            if present == 'independent':
                # Install a separate synthetic ELF image in a scratch FH2/FID.
                with disk.open('r+b') as stream:
                    stream.seek(473*512)
                    if any(stream.read(512)):
                        raise RuntimeError('fixture FID 14 already allocated')
                    stream.seek(12*512)
                    index_bitmap = bytearray(stream.read(512))
                    if index_bitmap[13//8] & (1 << (13%8)):
                        raise RuntimeError('fixture FID 14 is marked in use')
                    stream.seek(25*512)
                    bitmap = bytearray(stream.read(512))
                    bit = 2100//3
                    if not bitmap[bit//8] & (1 << (bit%8)):
                        raise RuntimeError('fixture RMS cluster already allocated')
                    stream.seek(23*512)
                    header = bytearray(stream.read(512))
                    struct.pack_into('<HH',header,8,14,14)
                    header[14:20] = bytes(6)
                    struct.pack_into('<IIH',header,24,3<<16,4<<16,0)
                    header[52] |= 0x80
                    header[58] = 2
                    header[76:96] = b'RMS.EXE;1'.ljust(20,b' ')
                    header[130:510] = bytes(380)
                    struct.pack_into('<HH',header,130,0x4002,2100)
                    struct.pack_into('<H',header,510,sum(struct.unpack_from('<255H',header))&0xffff)
                    stream.seek(473*512)
                    stream.write(header)
                    index_bitmap[13//8] |= 1 << (13%8)
                    stream.seek(12*512)
                    stream.write(index_bitmap)
                    bitmap[bit//8] &= ~(1 << (bit%8))
                    stream.seek(25*512)
                    stream.write(bitmap)
                    image = bytearray(3*512)
                    image[:7] = b'\x7fELF\x01\x01\x01'
                    struct.pack_into('<HHII',image,16,2,3,1,0x1000)
                    struct.pack_into('<I',image,28,52)
                    struct.pack_into('<HHH',image,40,52,32,2)
                    struct.pack_into('<8I',image,52,1,512,0x1000,0x1000,400,400,5,512)
                    struct.pack_into('<8I',image,84,1,1024,0x2000,0x2000,100,200,6,512)
                    stream.seek(2100*512)
                    stream.write(image)
                    stream.seek(31*512)
                    directory_block = bytearray(stream.read(512))
                    offset = directory_block.find(b'RMS.EXE')
                    if offset < 6:
                        raise RuntimeError('missing RMS fixture entry')
                    versions = offset+((len(b'RMS.EXE')+1)&~1)
                    struct.pack_into('<HH',directory_block,versions+2,14,14)
                    stream.seek(31*512)
                    stream.write(directory_block)
            if present == 'invalid':
                # Point the RMS name to the valid SYSEXE directory FH2, whose
                # first block is directory data rather than an ELF image.
                with disk.open('r+b') as stream:
                    stream.seek(31*512)
                    directory_block = bytearray(stream.read(512))
                    offset = directory_block.find(b'RMS.EXE')
                    if offset < 6:
                        raise RuntimeError('missing RMS fixture entry')
                    entry = offset-6
                    versions = entry+6+((len(b'RMS.EXE')+1)&~1)
                    struct.pack_into('<HH', directory_block, versions+2, 10, 10)
                    stream.seek(31*512)
                    stream.write(directory_block)
            if present == "fragmented":
                with disk.open('r+b') as stream:
                    stream.seek(23*512)
                    header = bytearray(stream.read(512))
                    word = struct.unpack_from('<H', header, 130)[0]
                    if word >> 14 != 2:
                        raise RuntimeError('unexpected FH2 retrieval format')
                    blocks = (word & 0x3fff)+1
                    start = struct.unpack_from('<I', header, 132)[0]
                    if blocks <= 99:
                        raise RuntimeError('fixture image too small')
                    with disk.open('rb') as home_stream:
                        home_stream.seek(512+14)
                        cluster = struct.unpack('<H', home_stream.read(2))[0]
                    destination = 2100
                    if cluster != 3 or start%cluster or destination%cluster:
                        raise RuntimeError('unexpected fixture cluster allocation')
                    stream.seek(25*512)
                    bitmap = bytearray(stream.read(512))
                    for block in range(destination//cluster, (destination+blocks-99+cluster-1)//cluster):
                        if not bitmap[block//8] & (1 << (block%8)):
                            raise RuntimeError('fragment destination already allocated')
                    stream.seek((start+99)*512)
                    tail = stream.read((blocks-99)*512)
                    if len(tail) != (blocks-99)*512:
                        raise RuntimeError('short fragment data')
                    stream.seek(destination*512)
                    stream.write(tail)
                    for block in range(destination//cluster, (destination+blocks-99+cluster-1)//cluster):
                        bitmap[block//8] &= ~(1 << (block%8))
                    for block in range((start+99)//cluster, (start+blocks+cluster-1)//cluster):
                        bitmap[block//8] |= 1 << (block%8)
                    stream.seek(25*512)
                    stream.write(bitmap)
                    header[52] &= 0x7f
                    header[58] = 6
                    struct.pack_into('<HIHI', header, 130, 0x8000|98, start,
                                     0x8000|(blocks-100), destination)
                    struct.pack_into('<H', header, 510,
                                     sum(struct.unpack_from('<255H', header))&0xffff)
                    stream.seek(23*512)
                    stream.write(header)
            with disk.open('rb') as stream:
                stream.seek(23*512)
                header = stream.read(512)
            word = struct.unpack_from('<H', header, 130)[0]
            if len(header) != 512 or word >> 14 != 2:
                raise RuntimeError('unexpected SYS.EXE fixture retrieval map')
            blocks = ((word & 0x3fff) + 1 if present != 'fragmented' else
                      (word & 0x3fff) + 1 + (struct.unpack_from('<H',header,136)[0] & 0x3fff) + 1)
            first_lbn = struct.unpack_from('<I', header, 132)[0]
            contiguous_lbn = first_lbn if header[52] & 0x80 else 0
            pointer_bytes = 16 if present == 'fragmented' else 8
            with disk.open('rb') as stream:
                stream.seek(first_lbn*512)
                elf = stream.read(512)
            table = struct.unpack_from('<I', elf, 28)[0]
            count = struct.unpack_from('<H', elf, 44)[0]
            segments = [struct.unpack_from('<8I', elf, table+i*32)
                        for i in range(count)]
            loads = [segment for segment in segments if segment[0]==1 and segment[4]]
            first_block = min(segment[1] for segment in loads)//512
            last_block = max((segment[1]+segment[4]+511)//512 for segment in loads)
            command = [qemu, '-machine', 'pc', '-cpu', 'pentium2', '-vga', 'std',
                       '-display', 'none', '-monitor', 'stdio', '-serial', 'file:'+str(serial),
                       '-m', '128', '-boot', 'a', '-no-reboot', '-accel', 'tcg',
                       '-drive', 'if=floppy,format=raw,file='+str(ROOT/'vms37lab.ima')+',snapshot=on',
                       '-drive', 'if=ide,index=0,media=disk,format=raw,file='+str(disk)+',snapshot=on']
            process = subprocess.Popen(command, stdin=subprocess.PIPE,
                                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
            try:
                deadline = time.monotonic()+80
                while time.monotonic()<deadline:
                    if serial.exists():
                        output = serial.read_bytes()
                        if present == 'invalid':
                            if b'SYSINIT: native RMS image attributes failed.' in output:
                                break
                        else:
                            ready = b'SYSINIT: bootstrap file lookup and retrieval maps completed;'
                            if ready in output and output.find(b'SCH$WAITK blocked', output.find(ready)) >= 0:
                                break
                    if process.poll() is not None:
                        raise RuntimeError('QEMU exited before SYSINIT waited')
                    time.sleep(.1)
                else:
                    raise RuntimeError('SYSINIT wait timed out')
                if present == 'invalid':
                    if b'lookup and retrieval maps completed' in output:
                        raise RuntimeError('invalid RMS image was accepted')
                    print('SYSINIT invalid RMS image rejected PASS')
                    continue
                process.stdin.write(f'pmemsave {address:#x} {size} "{dump}"\n'.encode())
                process.stdin.flush()
                deadline = time.monotonic()+5
                while time.monotonic()<deadline:
                    if dump.exists() and dump.stat().st_size==size:
                        break
                    time.sleep(.05)
                if not dump.exists() or dump.stat().st_size!=size:
                    raise RuntimeError('QEMU did not save resident attributes')
            finally:
                process.terminate()
                try:
                    process.wait(timeout=3)
                except subprocess.TimeoutExpired:
                    process.kill()
                    process.wait()
            data = dump.read_bytes()
            if len(data) != size:
                raise RuntimeError('incomplete resident attribute dump')
            for index in range(3):
                offset = index*532
                values = struct.unpack_from('<5I', data, offset)
                if present == 'independent' and index == 2:
                    expected = (2100, 3, 2, 2, 8)
                elif present and index == 2:
                    expected = (contiguous_lbn, blocks, first_block+1,
                                last_block-first_block, pointer_bytes)
                elif present:
                    expected = (contiguous_lbn, blocks, 1, blocks, pointer_bytes)
                else:
                    expected = (0xffffffff, 0, 1, 0, 0)
                if values != expected:
                    raise RuntimeError(f'file {index} attributes {values}, expected {expected}')
                if present:
                    first_count, expected_lbn = blocks, first_lbn
                    if present == 'independent' and index == 2:
                        first_count, expected_lbn = 3, 2100
                    elif present == 'fragmented':
                        first_count = 99
                    if struct.unpack_from('<2I', data, offset+20) != (first_count, expected_lbn):
                        raise RuntimeError(f'file {index} first retrieval pointer mismatch')
                    if present == 'fragmented' and struct.unpack_from('<2I', data, offset+28) != (blocks-99, 2100):
                        raise RuntimeError(f'file {index} second retrieval pointer mismatch')
            print('SYSINIT '+('independent RMS' if present == 'independent' else 'fragmented' if present == 'fragmented' else 'found' if present else 'missing')+' attributes PASS')
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
