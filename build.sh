#!/usr/bin/env bash
# يبني eboot.bin ثم ملف PKG للـPS4 باستخدام OpenOrbis. يعمل داخل حاوية openorbisofficial/toolchain.
set -euo pipefail
cd "$(dirname "$0")"

OO="${OO_PS4_TOOLCHAIN:-}"
if [ -z "$OO" ] || [ ! -f "$OO/link.x" ]; then
  OO="$(dirname "$(find / -name link.x -not -path '/proc/*' 2>/dev/null | head -1)")"
fi
echo "== toolchain: $OO"; ls "$OO"; ls "$OO/bin" || true; ls "$OO/bin/linux" 2>/dev/null || true
for t in clang clang-12 clang-14 clang-15 clang-16 clang-17 clang-18; do command -v $t >/dev/null 2>&1 && CC=$t && break; done
for t in ld.lld ld.lld-12 ld.lld-14 ld.lld-15 ld.lld-16 ld.lld-17 ld.lld-18; do command -v $t >/dev/null 2>&1 && LD=$t && break; done
echo "== compiler: ${CC:-none}  linker: ${LD:-none}"
export DOTNET_SYSTEM_GLOBALIZATION_INVARIANT=1

# إصدار الأدوات الرسمي: نحمّله مرة واحدة عند الحاجة (للأدوات أو الملفات الناقصة في الحاوية)
OO_TAR_URL="https://github.com/OpenOrbis/OpenOrbis-PS4-Toolchain/releases/download/v0.5.4/v0.5.4.tar.gz"
fetch_oo_tar() {
  if [ ! -d /tmp/oo_x ]; then
    echo "== أنزّل إصدار OpenOrbis v0.5.4 للأدوات الناقصة ..."
    mkdir -p /tmp/oo_x
    curl -fsSL -o /tmp/oo.tgz "$OO_TAR_URL" && tar -xzf /tmp/oo.tgz -C /tmp/oo_x || echo "!! فشل تنزيل الإصدار"
  fi
}
find_in() { find "$@" 2>/dev/null | head -1 || true; }
find_tool() {  # $1 = اسم الأداة (ملف تنفيذي)
  local f; f="$(find_in "$OO" /usr /opt /lib /root /home /tmp/oo_x -type f -name "$1")"
  if [ -z "$f" ]; then fetch_oo_tar; f="$(find_in /tmp/oo_x -type f -name "$1" -path '*linux*')"; fi
  [ -n "$f" ] && chmod +x "$f" || true
  echo "$f"
}
FSELF="$(find_tool create-fself)"; PKGTOOL="$(find_tool PkgTool.Core)"
echo "== create-fself: ${FSELF:-غير موجود}"; echo "== PkgTool.Core: ${PKGTOOL:-غير موجود}"
[ -n "$FSELF" ] && [ -n "$PKGTOOL" ] || { echo "!! أدوات ناقصة"; exit 1; }

rm -rf build pkg out; mkdir -p build pkg out

# ---------- 1) تجميع وربط
CFLAGS="--target=x86_64-pc-freebsd12-elf -fPIC -funwind-tables -O2 -std=gnu11 -isysroot $OO -isystem $OO/include"
$CC $CFLAGS -c src/game.c -o build/game.o
$CC $CFLAGS -c src/ps4.c  -o build/ps4.o
$LD -m elf_x86_64 -pie --script "$OO/link.x" --eh-frame-hdr -L"$OO/lib" \
    build/game.o build/ps4.o -lc -lkernel -lSceVideoOut -lScePad -lSceUserService -lSceAudioOut \
    "$OO/lib/crt1.o" -o build/amber.elf
echo "== الربط نجح"

# ---------- 2) eboot.bin
( cd build && "$FSELF" -in=amber.elf -out=amber.oelf --eboot eboot.bin --paid 0x3800000000000011 ) \
  || { echo "!! create-fself فشل"; "$FSELF" -h || true; exit 1; }
test -f build/eboot.bin
echo "== eboot.bin جاهز"

# ---------- 3) تجهيز مجلد الحزمة
cp build/eboot.bin pkg/eboot.bin
mkdir -p pkg/sce_sys pkg/sce_module pkg/assets
cp sce_sys/param.sfo sce_sys/icon0.png pkg/sce_sys/
cp -r assets/. pkg/assets/

fetch_mod() {  # $1 = اسم الملف  $2 = المجلد الهدف
  local f; f="$(find_in "$OO" /lib /usr /opt /tmp/oo_x -type f -name "$1")"
  if [ -z "$f" ]; then fetch_oo_tar; f="$(find_in /tmp/oo_x -type f -name "$1")"; fi
  if [ -n "$f" ]; then cp "$f" "$2/$(basename "$f")"; echo "== وجدت $1: $f"; else echo "!! لم أجد $1"; fi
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
