#!/bin/sh
if [ -x "/opt/antigem/android-sdk/ndk/28.2.13676358/ndk-build" ]; then
    /opt/antigem/android-sdk/ndk/28.2.13676358/ndk-build -j4 "$@"
else
    /data/user/0/com.itsaky.androidide/files/home/android-sdk/ndk/24.0.8215888/build/ndk-build -j4 "$@"
fi
