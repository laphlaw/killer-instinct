#!/usr/bin/env python3
"""Sanitized decision/immutability checks for exact background half-color eligibility."""

from pathlib import Path
import argparse, json, subprocess, struct, hashlib

R = Path(__file__).resolve().parents[3]
C = r"""
#include "background_half_domain.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
int main(int argc,char**argv){
 unsigned valid=0;for(unsigned p=0;p<65536;++p){uint16_t v=p;KiN64BackgroundHalfDomain d=ki_n64_background_half_domain(&v,1);unsigned expected=((p>>11)==31)||(((p>>6)&31)==31)||(((p>>1)&31)==31);assert(d.examined==1&&d.violations==expected&&v==p);valid+=!d.violations;}
 assert(valid==59582);assert(ki_n64_background_half_domain(NULL,0).examined==0);
 FILE*f=fopen(argv[1],"rb");assert(f);unsigned count;assert(fread(&count,4,1,f)==1);for(unsigned bank=0;bank<count;++bank){unsigned n;assert(fread(&n,4,1,f)==1&&n==614400);uint16_t*all=malloc((n+2)*2),*copy=malloc(n*2);assert(all&&copy);all[0]=0x1234;all[n+1]=0xabcd;assert(fread(all+1,2,n,f)==n);memcpy(copy,all+1,n*2);KiN64BackgroundHalfDomain d=ki_n64_background_half_domain(all+1,n);assert(d.examined==n&&!memcmp(copy,all+1,n*2)&&all[0]==0x1234&&all[n+1]==0xabcd);
 printf("BG_DOMAIN_HOST bank=%u examined=%zu violations=%zu eligible=%u immutable=1 guards=1\n",bank,d.examined,d.violations,!d.violations);
 all[1]=all[n]=0xffff;d=ki_n64_background_half_domain(all+1,n);assert(d.examined==n&&d.violations>=2);free(all);free(copy);}
 assert(fgetc(f)==EOF);fclose(f);puts("BG_DOMAIN_HOST_COMPLETE scalar_values=65536 firstlast_rejection=1 alpha_both=1");return argc!=2;}
"""


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--output", type=Path, required=True)
    a = p.parse_args()
    o = a.output.resolve()
    o.mkdir(parents=True, exist_ok=False)
    banks = []
    blob = bytearray()
    for p in sorted((R / "assets/generated").glob("*/cache.bin")):
        data = p.read_bytes()
        if len(data) < 64:
            continue
        h = struct.unpack_from(">16I", data)
        if h[0] != 0x4B494743 or h[1] != 2:
            continue
        keys = struct.unpack_from(">614400H", data, h[7])
        blob += struct.pack("=I614400H", 614400, *keys)
        banks.append(
            dict(
                path=str(p),
                sha256=hashlib.sha256(data).hexdigest(),
                violations=sum(
                    (v >> 11) == 31 or ((v >> 6) & 31) == 31 or ((v >> 1) & 31) == 31 for v in keys
                ),
            )
        )
    (o / "keys.bin").write_bytes(struct.pack("=I", len(banks)) + blob)
    (o / "check.c").write_text(C)
    cmd = [
        "cc",
        "-std=c11",
        "-O2",
        "-g",
        "-fsanitize=address,undefined",
        "-fno-sanitize-recover=all",
        "-I" + str(Path(__file__).parent),
        str(o / "check.c"),
        "-o",
        str(o / "check"),
    ]
    with (o / "build.log").open("w") as f:
        subprocess.run(cmd, stdout=f, stderr=subprocess.STDOUT, check=True)
    log = subprocess.check_output([str(o / "check"), str(o / "keys.bin")], text=True)
    (o / "host.log").write_text(log)
    for i, b in enumerate(banks):
        assert f"bank={i} examined=614400 violations={b['violations']} " in log
    (o / "acceptance.json").write_text(
        json.dumps(
            dict(
                passed=True,
                host_only=True,
                banks=banks,
                scalar_values=65536,
                firstlast_rejection=True,
                immutable=True,
                guards=True,
                sanitizers=["address", "undefined"],
            ),
            indent=2,
        )
        + "\n"
    )
    print(log)


if __name__ == "__main__":
    main()
