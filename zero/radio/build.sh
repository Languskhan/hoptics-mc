#!/usr/bin/env bash
# Builds Hoptics Radio, MeshCore's companion radio for the Cap LoRa-1262 on the Cardputer Zero.
#   zero/radio/build.sh                 -> zero/radio/build-arm64/hoptics-radio      (for the Zero)
#   ARCH=host zero/radio/build.sh       -> zero/radio/build-host/hoptics-radio       (this PC: compile check)
#   ARCH=sim zero/radio/build.sh        -> zero/radio/build-sim/hoptics-radio-sim    (this PC: pretend radio, for tests)
#   ARCH=asan zero/radio/build.sh       -> zero/radio/build-asan/hoptics-radio-sim   (the same, AddressSanitizer + UBSan)
# Every dependency is fetched once at a fixed commit: MeshCore at the repo's MESHCORE_PIN, and the libraries at the
# commits MeshCore's own build uses.
set -euo pipefail
RD="$(cd "$(dirname "$0")" && pwd)"; Z="$(dirname "$RD")"; R="$(dirname "$Z")"
ARCH=${ARCH:-arm64}
D="$Z/build-deps"; mkdir -p "$D"
fetch() { # dir url commit
  local dir="$1" url="$2" rev="$3"
  if [ ! -d "$dir/.git" ] || [ "$(git -C "$dir" rev-parse HEAD 2>/dev/null)" != "$rev" ]; then
    rm -rf "$dir"; git init -q "$dir"; git -C "$dir" remote add origin "$url"
    git -C "$dir" fetch -q --depth 1 origin "$rev"; git -C "$dir" checkout -q FETCH_HEAD
  fi
  [ "$(git -C "$dir" rev-parse HEAD)" = "$rev" ] || { echo "$dir is not at $rev"; exit 1; }
}
MC_PIN=$(tr -d '[:space:]' < "$R/MESHCORE_PIN")
MC="$D/meshcore-linux"; RL="$D/RadioLib"; CR="$D/arduinolibs"; LPP="$D/CayenneLPP"; B64="$D/base64_arduino"
fetch "$MC" https://github.com/meshcore-dev/MeshCore "$MC_PIN"
fetch "$RL" https://github.com/jgromes/RadioLib 6d8934836678d8894e3d556550475b37dce3e2b6
fetch "$CR" https://github.com/rweather/arduinolibs 37a76b8f7516568e1c575b6dc9268da1ccaac6b6
fetch "$LPP" https://github.com/ElectronicCats/CayenneLPP 8ac5a60863c396fd412e68a64f7f935b7422ddd7
fetch "$B64" https://github.com/Densaugeo/base64_arduino ac168f5fa2865de855384f6a2d61444ce7d92c27 # 1.4.0
# the one MeshCore change the Linux build needs (DataStore's format() for this platform), applied once
if ! git -C "$MC" diff --quiet; then git -C "$MC" checkout -q -- .; fi
git -C "$MC" apply "$RD/meshcore-linux.patch"
[ "${FETCH_ONLY:-0}" = 1 ] && { echo "-> dependencies in $D"; exit 0; }

case "$ARCH" in
  arm64) CC=aarch64-linux-gnu-gcc; CXX=aarch64-linux-gnu-g++; STRIP=aarch64-linux-gnu-strip; CPU="-mcpu=cortex-a53"; SIM=0; OUTN=hoptics-radio ;;
  host)  CC=gcc; CXX=g++; STRIP=strip; CPU=""; SIM=0; OUTN=hoptics-radio ;;
  sim)   CC=gcc; CXX=g++; STRIP=strip; CPU=""; SIM=1; OUTN=hoptics-radio-sim ;;
  asan)  CC=gcc; CXX=g++; STRIP=true; CPU="-g -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer"; SIM=1; OUTN=hoptics-radio-sim ;;
  *) echo "ARCH must be arm64, host, sim or asan"; exit 2 ;;
esac
B="$RD/build-$ARCH"; rm -rf "$B"; mkdir -p "$B/obj"
VER=$(sed -n 's/^#define HZ_VERSION "\([^"]*\)".*/\1/p' "$Z/zero_model.h" | head -1)
# radio settings for the Cap LoRa-1262 (TCXO on DIO3 at 3.0 V, RF switch on DIO2), MeshCore's companion defaults
# otherwise. Private-key export and import stay off: the radio's key never leaves the Zero over the link.
DEFS="-DHOPTICS_LINUX=1 -DNDEBUG -DRADIOLIB_STATIC_ONLY=1 -DRADIOLIB_GODMODE=1 \
 -DLORA_FREQ=869.618 -DLORA_BW=62.5 -DLORA_SF=8 -DLORA_TX_POWER=22 \
 -DSX126X_DIO3_TCXO_VOLTAGE=3.0f -DSX126X_DIO2_AS_RF_SWITCH=true -DSX126X_CURRENT_LIMIT=140 \
 -DMAX_CONTACTS=350 -DMAX_GROUP_CHANNELS=40 -DOFFLINE_QUEUE_SIZE=64 \
 -DHR_VERSION=\"$VER\" \
 -DRADIOLIB_EXCLUDE_CC1101=1 -DRADIOLIB_EXCLUDE_RF69=1 -DRADIOLIB_EXCLUDE_SX1231=1 -DRADIOLIB_EXCLUDE_SI443X=1 \
 -DRADIOLIB_EXCLUDE_RFM2X=1 -DRADIOLIB_EXCLUDE_SX128X=1 -DRADIOLIB_EXCLUDE_AFSK=1 -DRADIOLIB_EXCLUDE_AX25=1 \
 -DRADIOLIB_EXCLUDE_HELLSCHREIBER=1 -DRADIOLIB_EXCLUDE_MORSE=1 -DRADIOLIB_EXCLUDE_APRS=1 -DRADIOLIB_EXCLUDE_BELL=1 \
 -DRADIOLIB_EXCLUDE_RTTY=1 -DRADIOLIB_EXCLUDE_SSTV=1"
[ "$SIM" = 1 ] && DEFS="$DEFS -DHR_SIM=1"
DEFS="$DEFS ${EXTRA_DEFS:-}"
INC="-I$RD/shim -I$RD -isystem $MC/src -isystem $MC/examples/companion_radio -isystem $MC/lib/ed25519 -isystem $CR/libraries/Crypto -isystem $RL/src -isystem $LPP/src -isystem $B64/src"
OPT="-O2 $CPU"
HARD="-fstack-protector-strong -D_FORTIFY_SOURCE=2 -fPIE"
CXXF="-std=gnu++17 $OPT $HARD -w $DEFS $INC -include $RD/hr_fs.h"
OURF="-std=gnu++17 $OPT $HARD -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers $DEFS $INC -include $RD/hr_fs.h"
objs=()
cxx() { local o="$B/obj/$1.o"; shift; "$CXX" $CXXF -c "$@" -o "$o"; objs+=("$o"); }
our() { local o="$B/obj/$1.o"; shift; "$CXX" $OURF -c "$@" -o "$o"; objs+=("$o"); }
# MeshCore: the core, the helpers the companion uses, and the companion itself
for f in Dispatcher Identity Mesh Packet Utils; do cxx "mc_$f" "$MC/src/$f.cpp"; done
for f in BaseChatMesh AdvertDataHelpers TxtDataHelpers IdentityStore TransportKeyStore RegionMap StaticPoolPacketManager \
         ConfigSerializer DynamicConfigSerializer CommonRadioPrefs CommonGpsPrefs; do
  [ -f "$MC/src/helpers/$f.cpp" ] && cxx "mch_$f" "$MC/src/helpers/$f.cpp"
done
cxx mc_MyMesh "$MC/examples/companion_radio/MyMesh.cpp"
cxx mc_DataStore "$MC/examples/companion_radio/DataStore.cpp"
# ed25519 (ref10) shifts negative numbers on purpose, which GCC defines; the sanitizer's shift check is off for it only
EDX=""; [ "$ARCH" = asan ] && EDX="-fno-sanitize=shift"
for f in "$MC"/lib/ed25519/*.c; do o="$B/obj/ed_$(basename "$f" .c).o"; "$CC" $OPT $EDX $HARD -w -I"$MC/lib/ed25519" -c "$f" -o "$o"; objs+=("$o"); done
for f in AES128 AESCommon BlockCipher Crypto Hash SHA256 SHA512 Ed25519 Curve25519 BigNumberUtil; do cxx "cr_$f" "$CR/libraries/Crypto/$f.cpp"; done
for f in "$LPP"/src/*.cpp; do cxx "lpp_$(basename "$f" .cpp)" "$f"; done
if [ "$SIM" = 0 ]; then
  cxx mch_RadioLibWrappers "$MC/src/helpers/radiolib/RadioLibWrappers.cpp"
  for f in "$RL"/src/*.cpp "$RL"/src/modules/SX126x/*.cpp "$RL"/src/protocols/PhysicalLayer/*.cpp "$RL"/src/utils/*.cpp; do
    cxx "rl_$(echo "$f" | md5sum | cut -c1-10)" "$f"
  done
  our hr_hal "$RD/hr_hal.cpp"; our hr_cap "$RD/hr_cap.cpp"
else
  our hr_sim "$RD/hr_sim.cpp"
fi
our hr_fs "$RD/hr_fs.cpp"; "$CXX" -std=gnu++17 $OPT $HARD -Wall -I"$RD/shim" -isystem "$CR/libraries/Crypto" -c "$RD/hr_cryptorng.cpp" -o "$B/obj/hr_cryptorng.o"; objs+=("$B/obj/hr_cryptorng.o"); our hr_tcp "$RD/hr_tcp.cpp"; our hr_board "$RD/hr_board.cpp"; our hr_main "$RD/hr_main.cpp"
LINK="-pie -Wl,-z,relro,-z,now,-z,noexecstack"
[ "$ARCH" = arm64 ] && LINK="-static-pie -Wl,-z,relro,-z,now,-z,noexecstack"
[ "$ARCH" = asan ] && LINK="-pie -fsanitize=address,undefined"
"$CXX" $OPT $LINK -o "$B/$OUTN" "${objs[@]}" -lm
[ "$ARCH" = asan ] || "$STRIP" "$B/$OUTN"
echo "-> $B/$OUTN"
