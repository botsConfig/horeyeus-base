# Prowseir for Android. by roman a. s. arco
-dontwarn org.jetbrains.annotations.**

# Tor: JNI entry points and the control library are looked up by name.
-keep class org.torproject.jni.** { *; }
-keep class net.freehaven.tor.control.** { *; }
-dontwarn kotlin.**
