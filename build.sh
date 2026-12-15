#!/usr/bin/env bash
# يبني eboot.bin ثم ملف PKG للـPS4 باستخدام OpenOrbis. يعمل داخل حاوية openorbisofficial/toolchain.
set -euo pipefail
cd "$(dirname "$0")"

OO="${OO_PS4_TOOLCHAIN:-}"
if [ -z "$OO" ] || [ ! -f "$OO/link.x" ]; then
  OO="$(dirname "$(find / -name link.x -not -path '*/proc/*' 2>/dev/null | head -1)")"
fi
echo "== toolchain: $OO"; ls "$OO" || true
for t in clang clang-12 clang-14 clang-15 clang-16 clang-17 clang-18; do command -v $t >/dev/null 2>&1 && CC=$t && break; done
for t in ld.lld ld.lld-12 ld.lld-14 ld.lld-15 ld.lld-16 ld.lld-17 ld.lld-18; do command -v $t >/dev/null 2>&1 && LD=$t && break; done
echo "== compiler: ${CC:-none}  linker: ${LD:-none}"
BIN="$OO/bin/linux"; chmod +x "$BIN"/* 2>/dev/null || true
export DOTNET_SYSTEM_GLOBALIZATION_INVARIANT=1

rm -rf build pkg out; mkdir -p build pkg out

# ---------- 1) تجميع وربط
CFLAGS="--target=x86_64-pc-freebsd12-elf -fPIC -funwind-tables -O2 -std=gnu11 -isysroot $OO -isystem $OO/include"
$CC $CFLAGS -c src/game.c -o build/game.o
$CC $CFLAGS -c src/ps4.c  -o build/ps4.o
for l in SceVideoOut ScePad SceUserService SceAudioOut kernel c; do
  ls "$OO"/lib/lib$l.* >/dev/null 2>&1 || echo "!! تحذير: لم أجد مكتبة lib$l في $OO/lib"
done
$LD -m elf_x86_64 -pie --script "$OO/link.x" --eh-frame-hdr -L"$OO/lib" \
    build/game.o build/ps4.o -lc -lkernel -lSceVideoOut -lScePad -lSceUserService -lSceAudioOut \
    "$OO/lib/crt1.o" -o build/amber.elf

# ---------- 2) eboot.bin
( cd build && "$BIN/create-fself" -in=amber.elf -out=amber.oelf --eboot eboot.bin --paid 0x3800000000000011 ) \
  || { echo "!! create-fself فشل"; "$BIN/create-fself" -h || true; exit 1; }
test -f build/eboot.bin

# ---------- 3) تجهيز مجلد الحزمة
cp build/eboot.bin pkg/eboot.bin
mkdir -p pkg/sce_sys pkg/sce_module pkg/assets
cp sce_sys/param.sfo sce_sys/icon0.png pkg/sce_sys/
cp -r assets/. pkg/assets/

fetch_mod() {  # $1 = اسم الملف المطلوب  $2 = المجلد الهدف
  local name="$1" dest="$2" f
  f="$(find "$OO" / -name "$name" -not -path '/proc/*' -not -path '/work/*' -not -path '/__w/*' 2>/dev/null | head -1 || true)"
  if [ -z "$f" ]; then
    if [ ! -f /tmp/oo.tgz ]; then
      curl -fsSL -o /tmp/oo.tgz "https://github.com/OpenOrbis/OpenOrbis-PS4-Toolchain/releases/download/v0.5.4/v0.5.4.tar.gz" || true
    fi
    if [ -f /tmp/oo.tgz ]; then
      local member; member="$(tar -tzf /tmp/oo.tgz | grep -E "/$name\$" | head -1 || true)"
      if [ -n "$member" ]; then mkdir -p /tmp/oo_x && tar -xzf /tmp/oo.tgz -C /tmp/oo_x "$member" && f="/tmp/oo_x/$member"; fi
    fi
  fi
  if [ -n "$f" ]; then cp "$f" "$dest/$(basename "$f")"; echo "== وجدت $name: $f"; else echo "!! لم أجد $name (قد لا تعمل الحزمة على الجهاز)"; fi
}
fetch_mod libc.prx pkg/sce_module
fetch_mod libSceFios2.prx pkg/sce_module
mkdir -p pkg/sce_sys/about
fetch_mod right.sprx pkg/sce_sys/about || true
rmdir pkg/sce_sys/about 2>/dev/null || true
rmdir pkg/sce_module 2>/dev/null || true

python3 tools/make_gp4.py pkg
echo "== محتويات الحزمة:"; (cd pkg && find . -maxdepth 2 | head -40)

# ---------- 4) بناء PKG
"$BIN/PkgTool.Core" pkg_build pkg/pkg.gp4 out
ls -la out
