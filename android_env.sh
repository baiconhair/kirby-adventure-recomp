# Android Development Environment
# Uses local ./toolchain/ if present, otherwise respects existing environment
# variables (JAVA_HOME, ANDROID_HOME, ANDROID_NDK_HOME) or standard $HOME paths.
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE:-$0}")" 2>/dev/null && pwd)"

if [ -d "$SCRIPT_DIR/toolchain/jdk-17" ]; then
    export JAVA_HOME="$SCRIPT_DIR/toolchain/jdk-17"
    export ANDROID_HOME="$SCRIPT_DIR/toolchain/android-sdk"
    export ANDROID_SDK_ROOT="$ANDROID_HOME"
    export ANDROID_NDK_HOME="$ANDROID_HOME/ndk/26.1.10909125"
    export NDK_HOME="$ANDROID_NDK_HOME"
    export ANDROID_USER_HOME="$SCRIPT_DIR/toolchain/.android"
    export GRADLE_USER_HOME="$SCRIPT_DIR/toolchain/.gradle"
    mkdir -p "$ANDROID_USER_HOME" "$GRADLE_USER_HOME" 2>/dev/null || true
    export PATH="$JAVA_HOME/bin:$ANDROID_HOME/cmdline-tools/latest/bin:$ANDROID_HOME/platform-tools:$ANDROID_HOME/cmake/3.22.1/bin:$SCRIPT_DIR/toolchain/gradle-8.7/bin:$PATH"
else
    export JAVA_HOME="${JAVA_HOME:-$HOME/jdk-17}"
    export ANDROID_HOME="${ANDROID_HOME:-${ANDROID_SDK_ROOT:-$HOME/Android/Sdk}}"
    export ANDROID_SDK_ROOT="${ANDROID_SDK_ROOT:-$ANDROID_HOME}"
    export ANDROID_NDK_HOME="${ANDROID_NDK_HOME:-$ANDROID_HOME/ndk/26.1.10909125}"
    export NDK_HOME="${NDK_HOME:-$ANDROID_NDK_HOME}"
    export PATH="$JAVA_HOME/bin:$ANDROID_HOME/cmdline-tools/latest/bin:$ANDROID_HOME/platform-tools:$ANDROID_HOME/cmake/3.22.1/bin:$PATH"
fi
