#!/usr/bin/env python3
"""Decrypt + decompress an Xbox 360 XEX into a flat PE image (for gap analysis).

Supports basic-compressed (compression type 1) and uncompressed images,
encrypted with the retail or devkit key. LZX-compressed XEXs (type 2) are not
supported - for those, take the image another way (e.g. a ReXGlue/Xenia memory
dump) and check `assert comp==1` failures first.

Usage: python xex_extract.py game/default.xex artifacts/gaps/default_image.pe
Needs: pip install cryptography
The output is the game's own code: keep it out of any public repo.
"""
import struct, sys
from cryptography.hazmat.primitives.ciphers import Cipher, algorithms, modes

RETAIL_KEY = bytes.fromhex('20B185A59D28FDC340583FBB0896BF91')
DEVKIT_KEY = b'\0' * 16

def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    src, dst = sys.argv[1], sys.argv[2]
    d = open(src, 'rb').read()
    magic, flags, pe_off, res, sec_off, cnt = struct.unpack('>4sIIIII', d[:24])
    if magic != b'XEX2':
        sys.exit('not an XEX2 file (magic %r)' % magic)
    hdr = {}
    for i in range(cnt):
        k, v = struct.unpack('>II', d[24 + 8 * i:32 + 8 * i]); hdr[k] = v
    ffi = hdr[0x3FF]  # file format info
    info_size, enc, comp = struct.unpack('>IHH', d[ffi:ffi + 8])
    image_size = struct.unpack('>I', d[sec_off + 4:sec_off + 8])[0]
    filekey = d[sec_off + 0x150:sec_off + 0x160]
    payload = d[pe_off:]
    if comp == 1:
        blocks = [struct.unpack('>II', d[ffi + 8 + 8 * i:ffi + 16 + 8 * i]) for i in range((info_size - 8) // 8)]
    elif comp == 0:
        blocks = [(len(payload), 0)]
    else:
        sys.exit('compression type %d not supported (2 = LZX)' % comp)
    def decrypt(k):
        sk = Cipher(algorithms.AES(k), modes.ECB()).decryptor().update(filekey)
        dec = Cipher(algorithms.AES(sk), modes.CBC(b'\0' * 16)).decryptor()
        tot = sum(b[0] for b in blocks); tot16 = (tot + 15) // 16 * 16
        return dec.update(payload[:tot16])
    out = None
    for name, k in (('retail', RETAIL_KEY), ('devkit', DEVKIT_KEY)):
        plain = payload if enc == 0 else decrypt(k)
        if enc == 0:
            name = 'none'
        img = bytearray(); p = 0
        for ds, zs in blocks:
            img += plain[p:p + ds]; p += ds; img += b'\0' * zs
        if img[:2] == b'MZ':
            out = img
            print('key', name, 'blocks', len(blocks), 'image', len(img), 'expected', hex(image_size))
            break
        if enc == 0:
            break
    if out is None:
        sys.exit('MZ header not found after decryption - unsupported XEX variant')
    open(dst, 'wb').write(out)

if __name__ == '__main__':
    main()
