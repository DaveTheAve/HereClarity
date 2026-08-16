#!/usr/bin/env python3
"""Validate a HereClarity .sig profile against a locally owned Shipping EXE."""
from __future__ import annotations
import argparse, configparser, hashlib, pathlib, re, struct

TARGET_SECTIONS = (
    "MediaTextureRender",
    "ConvertMedia",
    "AlternateConvert",
    "ExternalConvert",
    "ConvertCore",
)

def parse_pe_text(data: bytes):
    if data[:2] != b'MZ': raise ValueError('not PE')
    pe=struct.unpack_from('<I',data,0x3C)[0]
    if data[pe:pe+4] != b'PE\0\0': raise ValueError('bad PE signature')
    sections=struct.unpack_from('<H',data,pe+6)[0]
    opt=struct.unpack_from('<H',data,pe+20)[0]
    sec=pe+24+opt
    for i in range(sections):
        off=sec+i*40; name=data[off:off+8].rstrip(b'\0')
        vsize,vaddr,rsize,rptr=struct.unpack_from('<IIII',data,off+8)
        if name==b'.text': return data[rptr:rptr+rsize], vaddr
    raise ValueError('.text not found')

def find_pattern(buf: bytes, pattern_text: str):
    parts=pattern_text.split()
    regex=b''.join(b'.' if x in ('?','??') else re.escape(bytes([int(x,16)])) for x in parts)
    return [m.start() for m in re.finditer(regex, buf, flags=re.S)]

def main():
    ap=argparse.ArgumentParser()
    ap.add_argument('exe',type=pathlib.Path)
    ap.add_argument('sig',type=pathlib.Path)
    args=ap.parse_args()
    data=args.exe.read_bytes()
    cfg=configparser.ConfigParser(); cfg.read(args.sig,encoding='utf-8')
    sha=hashlib.sha256(data).hexdigest(); expected=cfg['Build']['SHA256'].lower(); size=int(cfg['Build']['FileSize'])
    print('sha256',sha); print('size',len(data))
    if sha!=expected or len(data)!=size:
        print('ERROR: build identity mismatch'); return 2
    text,text_rva=parse_pe_text(data)
    failed=False
    for section in TARGET_SECTIONS:
        if section not in cfg or 'Pattern' not in cfg[section]:
            print(f'ERROR: missing signature section {section}')
            failed=True; continue
        hits=find_pattern(text,cfg[section]['Pattern'])
        print(f'{section} hits',len(hits),hits[:8],
              'rva', [hex(text_rva+x) for x in hits[:8]])
        if len(hits)!=1:
            print(f'ERROR: {section} pattern must resolve exactly once')
            failed=True
    if failed: return 3
    print('OK: build identity and all media-conversion signatures validated')
    return 0

if __name__=='__main__': raise SystemExit(main())
