#!/usr/bin/env bash
# Build the GPU pieces for iOS 12 on a Mac (Xcode with an iPhoneOS SDK): Mesa 25.0.7 with freedreno
# (libOSMesa.8.dylib) and the OpenGL ES bridge for CoreAnimation (libredwood-gl.dylib, src/eagl.c from
# the iOS 16 port G986N-iOS, plus the "1.h" constant fix for iOS 12's shaders).
#
# usage: gpu/build.sh G986N-iOS-CHECKOUT WORKDIR
#   G986N-iOS-CHECKOUT  https://github.com/leh0726/G986N-iOS (tools/mesa/: Mesa patches, redwood-drm, air)
#   WORKDIR             build folder; results in WORKDIR/out
# Needs: python3, ninja (MacPorts), curl; meson comes into a venv, GNU bison 3.8 into WORKDIR/host
# (macOS's bison 2.3 cannot build Mesa's ir3 parser).
set -e
REF=$(cd "$1" && pwd); W=$(mkdir -p "$2" && cd "$2" && pwd); HERE=$(cd "$(dirname "$0")" && pwd)
V=25.0.7; SHA=592272df3cf01e85e7db300c449df5061092574d099da275d19e97ef0510f8a6
SDK=$(xcrun --sdk iphoneos --show-sdk-path); CC=$(xcrun -f clang); CXX=$(xcrun -f clang++)
mkdir -p "$W/out" && cd "$W"
if [ ! -x host/bin/bison ]; then
	curl -sL --fail -o bison-3.8.2.tar.xz https://ftp.gnu.org/gnu/bison/bison-3.8.2.tar.xz
	echo "9bba0214ccf7f1079c5d59210045227bcf619519840ebfa80cd3849cff5a5bf2  bison-3.8.2.tar.xz" | shasum -a 256 -c
	rm -rf bison-3.8.2 && tar xJf bison-3.8.2.tar.xz
	(cd bison-3.8.2 && ./configure -q --prefix="$W/host" && make -s -j8 && make -s install) >/dev/null
fi
[ -x venv/bin/meson ] || { python3 -m venv venv && venv/bin/pip -q install meson mako pyyaml packaging; }
export PATH=$W/host/bin:$W/venv/bin:/opt/local/bin:$PATH
if [ ! -d mesa-$V ]; then
	[ -f mesa-$V.tar.xz ] || curl -sL --fail -o mesa-$V.tar.xz https://archive.mesa3d.org/mesa-$V.tar.xz
	echo "$SHA  mesa-$V.tar.xz" | shasum -a 256 -c
	tar xJf mesa-$V.tar.xz
	# (the patches in that checkout may have Windows line endings)
	for p in "$REF"/tools/mesa/*.patch; do tr -d '\r' < "$p" | patch -s --no-backup-if-mismatch -d mesa-$V -p1; done
	cp -r "$REF/tools/mesa/redwood-drm" mesa-$V/src/redwood-drm; cp -r "$REF/tools/mesa/air" mesa-$V/src/compiler/air
	find mesa-$V/src/redwood-drm mesa-$V/src/compiler/air -type f -exec perl -pi -e 's/\r$//' {} +
fi
cat > cross.ini <<INI
[binaries]
c = ['$CC', '-target', 'arm64-apple-ios12.0', '-isysroot', '$SDK']
cpp = ['$CXX', '-target', 'arm64-apple-ios12.0', '-isysroot', '$SDK']
objc = ['$CC', '-target', 'arm64-apple-ios12.0', '-isysroot', '$SDK']
ar = '$(xcrun -f ar)'
strip = '$(xcrun -f strip)'
pkg-config = 'false'
[host_machine]
system = 'darwin'
subsystem = 'ios'
cpu_family = 'aarch64'
cpu = 'arm64'
endian = 'little'
[properties]
needs_exe_wrapper = true
INI
[ -f build/build.ninja ] || meson setup build mesa-$V --cross-file cross.ini --wrap-mode=nofallback \
	--prefix=/redwood --libdir=lib --buildtype=release -Db_ndebug=true \
	-Dplatforms= -Dgallium-drivers=softpipe,freedreno -Dfreedreno-kmds=msm -Dvulkan-drivers= -Dglx=disabled -Degl=disabled -Dgbm=disabled \
	-Dosmesa=true -Dllvm=disabled -Dshared-glapi=enabled -Dgles1=disabled -Dgles2=enabled -Dopengl=true \
	-Dzstd=disabled -Dxmlconfig=disabled -Dexpat=disabled -Dshader-cache=disabled -Dvalgrind=disabled \
	-Dlibunwind=disabled -Dglvnd=disabled -Dvideo-codecs= -Dtools= -Dgallium-vdpau=disabled -Dgallium-va=disabled \
	-Dgallium-xa=disabled -Dlmsensors=disabled -Dbuild-tests=false > meson-setup.log
ninja -C build > ninja.log
cp build/src/gallium/targets/osmesa/libOSMesa.8.dylib out/; strip -x out/libOSMesa.8.dylib
install_name_tool -id /redwood/lib/libOSMesa.8.dylib out/libOSMesa.8.dylib
nm -gU out/libOSMesa.8.dylib | awk '$3 ~ /^_gl/ { print substr($3, 2) }' > out/exported-gl.txt
cp mesa-$V/src/mapi/glapi/registry/gl.xml out/gl.xml
python3 "$HERE/mkeagl.py" "$HERE/src/eagl_slots.txt" out/gl.xml out/exported-gl.txt "$HERE/src/eagl.c" > out/eagl_gen.h
xcrun clang -target arm64-apple-ios12.0 -isysroot "$SDK" -O2 -dynamiclib -install_name /redwood/lib/libredwood-gl.dylib \
	-Iout -I"$HERE/src" -framework CoreFoundation -framework IOKit -framework IOSurface -lobjc out/libOSMesa.8.dylib \
	-o out/libredwood-gl.dylib "$HERE/src/eagl.c" "$HERE/src/gl_osmesa.c"
codesign -s - -f out/libOSMesa.8.dylib out/libredwood-gl.dylib
echo "gpu/build.sh: $W/out/libOSMesa.8.dylib and libredwood-gl.dylib (into the ramdisk's lib/)"
