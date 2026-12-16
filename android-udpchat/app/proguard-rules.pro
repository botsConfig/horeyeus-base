# The WebView calls HoreyeusAndroid.postMessage by name.
-keepclassmembers class com.horeyeus.udpchat.MainActivity$Bridge {
    @android.webkit.JavascriptInterface <methods>;
}
