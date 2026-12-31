#!/bin/bash
# Gate 1 of PLAN.md: from the ISO to translated C, with the checks. Linux/WSL, needs gcc, g++, python3, patch.
#   bash gate1.sh <ISO> <T3B sources folder, holds recomp/> <new empty work folder>
# Everything it writes stays in the work folder and contains the game: never publish it.
set -e -o pipefail
ISO=$(realpath "$1"); SRC=$(realpath "$2"); HERE=$(dirname "$(realpath "$0")"); mkdir -p "$3"; cd "$3"
[ -e recomp ] && { echo "$3 is not empty"; exit 1; }
cp -r "$SRC/recomp" recomp; patch -p1 -d recomp < "$HERE/recomp.patch"
B=0x08804000; T=recomp/runtime/tools; R=recomp/runtime/src/rt; ED=recomp/runtime/third_party/eboot_decrypt; mkdir obj
for f in AES SHA1 amctrl bn ec kirk_engine; do gcc -O2 -w -c $ED/libkirk/$f.c -o obj/$f.o; done
g++ -std=c++17 -O2 -w -D_stricmp=strcasecmp -D_fseeki64=fseeko64 -include strings.h -I$ED/shim -I$ED \
    $ED/eboot_decrypt.cpp $ED/PrxDecrypter.cpp obj/*.o -o eboot_decrypt
./eboot_decrypt "$ISO" EBOOT.elf; sha256sum EBOOT.elf
python3 "$HERE/scan.py" "$ISO" > disc.txt & python3 recomp/tools/iso_info.py "$ISO" > iso.txt &
python3 recomp/tools/elf_info.py EBOOT.elf --nids nids.txt > elf.txt
python3 $T/prxload.py EBOOT.elf $B --out=image.bin
python3 $T/analyze.py EBOOT.elf --base=$B --toml=functions.toml --quiet
python3 "$HERE/relcheck.py" functions.toml
python3 $T/codegen.py EBOOT.elf recomp.c --base=$B --toml=functions.toml | tail -2; cat stubs.txt
python3 "$HERE/marktrap.py"     # functions-ok.toml: for T3B's gen_stream.py + optgen_lm.py
python3 "$HERE/callers.py" ModuleMgrForUser,LoadExec,LoadModule > callers.txt
python3 recomp/tools/hle_coverage.py nids.txt $R --names $R/nid_names.h --nids | tee missing.txt
wait; echo "done: iso.txt disc.txt elf.txt callers.txt missing.txt"
