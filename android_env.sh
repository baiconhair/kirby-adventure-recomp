# Android Development Environment
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE:-$0}")" 2>/dev/null && pwd)"
[ -d "$SCRIPT_DIR/toolchain/jdk-17" ] || SCRIPT_DIR="/home/paulo/kirby"

if [ -d "$SCRIPT_DIR/toolchain/jdk-17" ]; then
    export JAVA_HOME="$SCRIPT_DIR/toolchain/jdk-17"
    export ANDROID_HOME="$SCRIPT_DIR/toolchain/android-sdk"
    export ANDROID_SDK_ROOT="$ANDROID_HOME"
    export ANDROID_NDK_HOME="$ANDROID_HOME/ndk/26.1.10909125"
    export NDK_HOME="$ANDROID_NDK_HOME"
    export ANDROID_USER_HOME="$SCRIPT_DIR/toolchain/.android"
    export GRADLE_USER_HOME="$SCRIPT_DIR/toolchain/.gradle"
    mkdir -p "$ANDROID_USER_HOME" "$GRADLE_USER_HOME" 2>/dev/null
    export PATH="$JAVA_HOME/bin:$ANDROID_HOME/cmdline-tools/latest/bin:$ANDROID_HOME/platform-tools:$ANDROID_HOME/cmake/3.22.1/bin:$SCRIPT_DIR/toolchain/gradle-8.7/bin:$PATH"
else
    export JAVA_HOME="/home/paulo/jdk-17"
    export ANDROID_HOME="/home/paulo/android-sdk"
    export ANDROID_SDK_ROOT="/home/paulo/android-sdk"
    export ANDROID_NDK_HOME="/home/paulo/android-sdk/ndk/26.1.10909125"
    export NDK_HOME="$ANDROID_NDK_HOME"
    export PATH="$JAVA_HOME/bin:$ANDROID_HOME/cmdline-tools/latest/bin:$ANDROID_HOME/platform-tools:$ANDROID_HOME/cmake/3.22.1/bin:$PATH"
    export PATH="/home/paulo/gradle-8.7/bin:$PATH"
fi
