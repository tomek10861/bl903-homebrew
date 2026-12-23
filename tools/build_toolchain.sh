#!/bin/bash
# Buduje csky-elf binutils 2.43 i gcc 14.2.0 (tylko C, CK803) w runs/toolchain/prefix.
# Źródła rozpakuj wcześniej do runs/toolchain/src/ (https://ftp.gnu.org/gnu/).
# macOS: brew install gmp mpfr libmpc isl
# Debian/Ubuntu: sudo apt install build-essential bison flex libgmp-dev libmpfr-dev libmpc-dev libisl-dev zlib1g-dev
set -e
cd "$(dirname "$0")/.."
T="$PWD/runs/toolchain"; P="$T/prefix"; J="$(getconf _NPROCESSORS_ONLN)"
export PATH="$P/bin:$PATH"
LIBS=()
if command -v brew >/dev/null; then
    LIBS=(--with-gmp="$(brew --prefix gmp)" --with-mpfr="$(brew --prefix mpfr)" --with-mpc="$(brew --prefix libmpc)" --with-isl="$(brew --prefix isl)")
fi
mkdir -p "$T/b-bin" "$T/b-gcc"
cd "$T/b-bin"
../src/binutils-2.43/configure --target=csky-elf --prefix="$P" --disable-nls --disable-werror --disable-gdb --disable-sim --disable-gprofng --with-system-zlib
make MAKEINFO=true -j"$J"; make MAKEINFO=true install
cd "$T/b-gcc"
../src/gcc-14.2.0/configure --target=csky-elf --prefix="$P" --disable-nls --enable-languages=c --without-headers --disable-multilib \
    --with-cpu=ck803 --with-float=soft --with-system-zlib --disable-libssp --disable-libquadmath --disable-shared --disable-threads --with-newlib "${LIBS[@]}"
make MAKEINFO=true -j"$J" all-gcc; make MAKEINFO=true -j"$J" all-target-libgcc; make MAKEINFO=true install-gcc install-target-libgcc
