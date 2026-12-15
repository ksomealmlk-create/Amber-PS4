#!/usr/bin/env bash
# بناء PKG للـPS4 بنفس خطوات قالب OpenOrbis العامل (Kravickas/PS4-apps): create-fself + PkgTool sfo + create-gp4 + pkg_build
set -euo pipefail
cd "$(dirname "$0")"
export DOTNET_SYSTEM_GLOBALIZATION_INVARIANT=1
# authinfo وCATEGORY=gde وATTRIBUTE=32 مأخوذة من تحزيم Apollo Save Tool (يعمل على الفيرموير 12.x/13.x)
AUTHINFO="000000000000000000000000001C004000FF000000000080000000000000000000000000000000000000008000400040000000000000008000000000000000080040FFFF000000F000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000"
CID="IV0000-AMBR00001_00-AMBEREMBER000000"; TITLE="The Lost Ember"; TID="AMBR00001"; VER="01.00"

# ---------- 0) أحدث إصدار من أدوات OpenOrbis
OO="${OO_PS4_TOOLCHAIN:-}"
if [ -z "$OO" ] || [ ! -f "$OO/link.x" ]; then
  mkdir -p /tmp/oo
  AUTH=(); [ -n "${GITHUB_TOKEN:-}" ] && AUTH=(-H "Authorization: Bearer $GITHUB_TOKEN")
  urls="$(curl -fsSL "${AUTH[@]}" https://api.github.com/repos/OpenOrbis/OpenOrbis-PS4-Toolchain/releases/latest | grep -o '"browser_download_url": *"[^"]*"' | cut -d'"' -f4 || true)"
  echo "== ملفات الإصدار:"; echo "$urls"
  u="$(echo "$urls" | grep -E 'llvm-18.*tar\.gz$' | head -1 || true)"
  [ -n "$u" ] || u="$(echo "$urls" | grep -E 'tar\.gz$' | head -1 || true)"
  [ -n "$u" ] || u="https://github.com/OpenOrbis/OpenOrbis-PS4-Toolchain/releases/download/v0.5.4/toolchain-llvm-18.tar.gz"
  echo "== أنزّل: $u"
  curl -fsSL -o /tmp/oo.tgz "$u"; tar -xzf /tmp/oo.tgz -C /tmp/oo
  OO="$(dirname "$(find /tmp/oo -name link.x | head -1)")"
fi
export OO_PS4_TOOLCHAIN="$OO"
BIN="$OO/bin/linux"; chmod +x "$BIN"/* 2>/dev/null || true
echo "== toolchain: $OO"; ls "$BIN"
for t in create-fself create-gp4 PkgTool.Core; do [ -x "$BIN/$t" ] || { echo "!! الأداة $t غير موجودة في $BIN"; exit 1; }; done

# ---------- 1) تجميع وربط (نفس مكتبات القالب)
rm -rf build pkg out; mkdir -p build pkg out
CFLAGS="--target=x86_64-pc-freebsd12-elf -fPIC -funwind-tables -O2 -std=gnu11 -c -isysroot $OO -isystem $OO/include"
clang $CFLAGS src/game.c -o build/game.o
clang $CFLAGS src/ps4.c  -o build/ps4.o
CORE="-lc -lkernel -lc++ -lSceLibcInternal"
EXTRA=""
for f in "$OO"/lib/lib*.so "$OO"/lib/lib*.a; do
  [ -e "$f" ] || continue; n="$(basename "$f")"; n="${n#lib}"; n="${n%.so}"; n="${n%.a}"
  case "$n" in c|kernel|c++|SceLibcInternal) continue;; esac
  EXTRA="$EXTRA -l$n"
done
EXTRA="$(echo $EXTRA | tr ' ' '\n' | sort -u | tr '\n' ' ')"
ld.lld -m elf_x86_64 -pie --script "$OO/link.x" --eh-frame-hdr -L"$OO/lib" $CORE --as-needed $EXTRA --no-as-needed \
  "$OO/lib/crt1.o" build/game.o build/ps4.o -o build/amber.elf
echo "== الربط نجح"

# ---------- 2) eboot.bin
( cd build && "$BIN/create-fself" -in=amber.elf -out=amber.oelf --eboot eboot.bin --paid 0x3800000000000011 --authinfo "$AUTHINFO" )
test -s build/eboot.bin && ls -la build/eboot.bin

# ---------- 3) تجهيز الحزمة
cp build/eboot.bin pkg/eboot.bin
mkdir -p pkg/sce_sys/about pkg/assets
cp sce_sys/icon0.png pkg/sce_sys/
cp -r assets/. pkg/assets/
RS="$(find "$OO" /tmp/oo -name right.sprx 2>/dev/null | head -1 || true)"
if [ -n "$RS" ]; then cp "$RS" pkg/sce_sys/about/right.sprx; echo "== right.sprx: $RS"; else echo "!! لم أجد right.sprx"; rmdir pkg/sce_sys/about; fi
MODS="$(find "$OO" /tmp/oo \( -name libc.prx -o -name libSceFios2.prx \) 2>/dev/null | head -2 || true)"
if [ -n "$MODS" ]; then mkdir -p pkg/sce_module; for m in $MODS; do cp "$m" pkg/sce_module/; done; ls pkg/sce_module; fi

# param.sfo بأداة PkgTool نفسها (مثل القالب العامل)
( cd pkg
  S="$BIN/PkgTool.Core"
  "$S" sfo_new sce_sys/param.sfo
  "$S" sfo_setentry sce_sys/param.sfo APP_TYPE --type Integer --maxsize 4 --value 1
  "$S" sfo_setentry sce_sys/param.sfo APP_VER --type Utf8 --maxsize 8 --value "$VER"
  "$S" sfo_setentry sce_sys/param.sfo ATTRIBUTE --type Integer --maxsize 4 --value 32
  "$S" sfo_setentry sce_sys/param.sfo CATEGORY --type Utf8 --maxsize 4 --value 'gde'
  "$S" sfo_setentry sce_sys/param.sfo CONTENT_ID --type Utf8 --maxsize 48 --value "$CID"
  "$S" sfo_setentry sce_sys/param.sfo DOWNLOAD_DATA_SIZE --type Integer --maxsize 4 --value 0
  "$S" sfo_setentry sce_sys/param.sfo FORMAT --type Utf8 --maxsize 4 --value 'obs'
  "$S" sfo_setentry sce_sys/param.sfo SYSTEM_VER --type Integer --maxsize 4 --value 0
  "$S" sfo_setentry sce_sys/param.sfo TITLE --type Utf8 --maxsize 128 --value "$TITLE"
  "$S" sfo_setentry sce_sys/param.sfo TITLE_ID --type Utf8 --maxsize 12 --value "$TID"
  "$S" sfo_setentry sce_sys/param.sfo VERSION --type Utf8 --maxsize 8 --value "$VER"
  "$S" sfo_listentries sce_sys/param.sfo || true

  FILES="$(find . -type f ! -name pkg.gp4 | sed 's#^\./##' | sort | tr '\n' ' ')"
  "$BIN/create-gp4" -out pkg.gp4 --content-id="$CID" --files "$FILES"
)
python3 tools/fix_gp4.py pkg/pkg.gp4
echo "== بداية pkg.gp4:"; head -25 pkg/pkg.gp4

# ---------- 4) PKG
"$BIN/PkgTool.Core" pkg_build pkg/pkg.gp4 out
ls -la out
"$BIN/PkgTool.Core" pkg_listentries out/*.pkg 2>&1 | head -30 || true
