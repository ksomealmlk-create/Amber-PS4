#!/usr/bin/env bash
# يبني eboot.bin ثم ملف PKG للـPS4 باستخدام OpenOrbis. يعمل داخل حاوية openorbisofficial/toolchain.
set -euo pipefail
cd "$(dirname "$0")"

OO="${OO_PS4_TOOLCHAIN:-}"
if [ -z "$OO" ] || [ ! -f "$OO/link.x" ]; then
  OO="$(dirname "$(find / -name link.x -not -path '/proc/*' 2>/dev/null | head -1)")"
fi
echo "== toolchain: $OO"; ls "$OO"; echo "-- bin/linux:"; ls "$OO/bin/linux" || true
echo "-- lib:"; ls "$OO/lib" | head -80 || true
for t in clang clang-12 clang-14 clang-15 clang-16 clang-17 clang-18; do command -v $t >/dev/null 2>&1 && CC=$t && break; done
for t in ld.lld ld.lld-12 ld.lld-14 ld.lld-15 ld.lld-16 ld.lld-17 ld.lld-18; do command -v $t >/dev/null 2>&1 && LD=$t && break; done
echo "== compiler: ${CC:-none}  linker: ${LD:-none}"
export DOTNET_SYSTEM_GLOBALIZATION_INVARIANT=1
BIN="$OO/bin/linux"; chmod +x "$BIN"/* 2>/dev/null || true

# ملفات ناقصة (libc.prx ...): نحاول جلبها من أحدث إصدار رسمي عبر واجهة GitHub
fetch_oo_tar() {
  [ -d /tmp/oo_x ] && return 0
  mkdir -p /tmp/oo_x
  echo "== أبحث عن إصدار OpenOrbis الرسمي ..." >&2
  local urls u
  urls="$(curl -fsSL https://api.github.com/repos/OpenOrbis/OpenOrbis-PS4-Toolchain/releases/latest 2>/dev/null | grep -o '"browser_download_url": *"[^"]*"' | cut -d'"' -f4 || true)"
  echo "$urls" >&2
  u="$(echo "$urls" | grep -E 'tar\.gz$' | head -1 || true)"
  if [ -n "$u" ]; then curl -fsSL -o /tmp/oo.tgz "$u" && tar -xzf /tmp/oo.tgz -C /tmp/oo_x || echo "!! فشل التنزيل" >&2
  else
    u="$(echo "$urls" | grep -E '\.zip$' | head -1 || true)"
    if [ -n "$u" ]; then curl -fsSL -o /tmp/oo.zip "$u" && unzip -q -o /tmp/oo.zip -d /tmp/oo_x || echo "!! فشل التنزيل" >&2; fi
  fi
}
find_in() { find "$@" 2>/dev/null | head -1 || true; }

CREATE_EBOOT="$BIN/create-eboot"; CREATE_FSELF="$BIN/create-fself"
PKGTOOL="$BIN/PkgTool.Core"
[ -x "$PKGTOOL" ] || { echo "!! PkgTool.Core غير موجود"; exit 1; }

rm -rf build pkg out; mkdir -p build pkg out

# ---------- 1) تجميع وربط
CFLAGS="--target=x86_64-pc-freebsd12-elf -fPIC -funwind-tables -O2 -std=gnu11 -isysroot $OO -isystem $OO/include"
$CC $CFLAGS -c src/game.c -o build/game.o
$CC $CFLAGS -c src/ps4.c  -o build/ps4.o
$LD -m elf_x86_64 -pie --script "$OO/link.x" --eh-frame-hdr -L"$OO/lib" \
    build/game.o build/ps4.o -lc -lkernel -lSceVideoOut -lScePad -lSceUserService -lSceAudioOut \
    "$OO/lib/crt1.o" -o build/amber.elf
echo "== الربط نجح"

# ---------- 2) eboot.bin (create-fself إن وُجد، وإلا create-eboot مع عدة صيغ)
got() { [ -s build/eboot.bin ] && return 0; local s; s="$(ls build/*.self 2>/dev/null | head -1 || true)"; [ -n "$s" ] && cp "$s" build/eboot.bin && return 0; return 1; }
PAID=0x3800000000000011
if [ -x "$CREATE_FSELF" ]; then
  ( cd build && "$CREATE_FSELF" -in=amber.elf -out=amber.oelf --eboot eboot.bin --paid $PAID ) || true
fi
if ! got && [ -x "$CREATE_EBOOT" ]; then
  echo "== أستخدم create-eboot (صيغة 1)"
  ( cd build && "$CREATE_EBOOT" -in=amber.elf -out=amber.oelf --paid $PAID ) || true
  ls -la build
fi
if ! got && [ -x "$CREATE_EBOOT" ]; then
  echo "== create-eboot (صيغة 2)"
  ( cd build && "$CREATE_EBOOT" -in=amber.elf -out=eboot.bin --paid $PAID ) || true
  ls -la build
fi
if ! got && [ -f build/amber.oelf ]; then cp build/amber.oelf build/eboot.bin; fi
if ! got; then
  echo "!! لم أحصل على eboot.bin. طريقة استخدام الأداة:"; "$CREATE_EBOOT" 2>&1 || true; "$CREATE_EBOOT" -h 2>&1 || true; exit 1
fi
echo "== eboot.bin جاهز"; ls -la build/eboot.bin

# ---------- 3) تجهيز مجلد الحزمة
cp build/eboot.bin pkg/eboot.bin
mkdir -p pkg/sce_sys pkg/sce_module pkg/assets
cp sce_sys/param.sfo sce_sys/icon0.png pkg/sce_sys/
cp -r assets/. pkg/assets/

fetch_mod() {  # $1 = اسم الملف  $2 = المجلد الهدف
  local f; f="$(find_in "$OO" /lib /usr /opt /tmp/oo_x -type f -name "$1")"
  if [ -z "$f" ]; then fetch_oo_tar; f="$(find_in /tmp/oo_x -type f -name "$1")"; fi
  if [ -n "$f" ]; then cp "$f" "$2/$(basename "$f")"; echo "== وجدت $1: $f"; else echo "-- لا يوجد $1 (قد لا يكون مطلوباً لهذا الإصدار)"; fi
}
fetch_mod libc.prx pkg/sce_module
fetch_mod libSceFios2.prx pkg/sce_module
mkdir -p pkg/sce_sys/about
fetch_mod right.sprx pkg/sce_sys/about
rmdir pkg/sce_sys/about 2>/dev/null || true
rmdir pkg/sce_module 2>/dev/null || true

python3 tools/make_gp4.py pkg
echo "== محتويات الحزمة:"; (cd pkg && find . -maxdepth 2 | head -40)

# ---------- 4) بناء PKG
"$PKGTOOL" pkg_build pkg/pkg.gp4 out
ls -la out
