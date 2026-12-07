#!/usr/bin/env bash
# Tests the JNI bridge and the game logic of the app on a desktop JVM, without
# the Android SDK. Needs a JDK (17 or newer), CMake and a C++17 compiler.
#
#   android/hosttest/run.sh [output directory]
set -euo pipefail

here=$(cd "$(dirname "$0")" && pwd)
android=$(dirname "$here")
out=${1:-"$android/build-host"}
sources="$android/app/src/main/java/io/github/hotege/cells"

cmake -S "$android/app/src/main/cpp" -B "$out/native" -DCMAKE_BUILD_TYPE=Release
cmake --build "$out/native" --parallel

rm -rf "$out/classes"
mkdir -p "$out/classes"
javac -d "$out/classes" "$sources"/engine/*.java "$sources"/render/*.java "$here/HostTest.java"

# -Xcheck:jni reports misuse of JNI; any report fails the run.
log="$out/hosttest.log"
java -Xcheck:jni -Djava.library.path="$out/native" -cp "$out/classes" HostTest 2>&1 | tee "$log"
if grep -qE "WARNING in native method|FATAL ERROR in native method" "$log"; then
    echo "JNI check reported problems" >&2
    exit 1
fi
