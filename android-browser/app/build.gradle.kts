// Prowseir for Android. by roman a. s. arco
plugins {
    id("com.android.application")
    id("org.jetbrains.kotlin.android")
}

android {
    namespace = "com.prowseir.browser"
    compileSdk = 35

    defaultConfig {
        applicationId = "com.prowseir.browser"
        minSdk = 26
        targetSdk = 35
        versionCode = 2
        versionName = "1.0.1"
        resourceConfigurations += listOf("en")
    }

    // Same release key as the other Prowseir Android apps (build_android.sh reads ~/.horeyeus/keys/release.env).
    val releaseStorePath = System.getenv("HOREYEUS_KEYSTORE")
        ?: "${System.getProperty("user.home")}/.horeyeus/keys/horeyeus-browser-release.jks"
    val releaseStoreFile = file(releaseStorePath)
    signingConfigs {
        if (releaseStoreFile.exists()) {
            create("release") {
                storeFile = releaseStoreFile
                storePassword = System.getenv("HOREYEUS_STORE_PASS") ?: ""
                keyAlias = System.getenv("HOREYEUS_KEY_ALIAS") ?: "horeyeus_browser"
                keyPassword = System.getenv("HOREYEUS_KEY_PASS") ?: ""
            }
        }
    }

    buildTypes {
        release {
            isMinifyEnabled = true
            isShrinkResources = true
            proguardFiles(getDefaultProguardFile("proguard-android-optimize.txt"), "proguard-rules.pro")
            if (releaseStoreFile.exists() && !System.getenv("HOREYEUS_STORE_PASS").isNullOrEmpty()) {
                signingConfig = signingConfigs.getByName("release")
            }
        }
    }

    splits {
        abi {
            isEnable = true
            reset()
            include("arm64-v8a", "armeabi-v7a", "x86_64")
            isUniversalApk = false
        }
    }

    buildFeatures { buildConfig = true }

    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }
    kotlinOptions {
        jvmTarget = "17"
        // tor-android is built with a newer Kotlin; only its Java-visible API is used.
        freeCompilerArgs += "-Xskip-metadata-version-check"
    }
    lint {
        abortOnError = true
        checkReleaseBuilds = false
        disable += listOf("SetTextI18n", "HardcodedText", "ClickableViewAccessibility", "ContentDescription", "SetJavaScriptEnabled",
            "ViewConstructor", "GradleDependency", "NotifyDataSetChanged",
            "RequiresFeature") // TorController checks PROXY_OVERRIDE once, in start()
    }
    dependenciesInfo {
        includeInApk = false
        includeInBundle = false
    }
}

dependencies {
    implementation("androidx.core:core:1.13.1")
    implementation("androidx.webkit:webkit:1.12.1")
    implementation("androidx.dynamicanimation:dynamicanimation:1.0.0")
    implementation("androidx.recyclerview:recyclerview:1.3.2")
    // Tor for the whole-browser Tor mode (libtor.so per ABI; bound service, never a foreground service).
    implementation("info.guardianproject:tor-android:0.4.9.18.1") { exclude(group = "org.jetbrains.kotlin") }
    testImplementation("junit:junit:4.13.2")
    testImplementation("org.json:json:20240303")
}

// tor-android declares minCompileSdk 37 in its AAR metadata although its code only needs API 29;
// the check would refuse the library with the installed SDK 35.
tasks.matching { it.name.startsWith("check") && it.name.endsWith("AarMetadata") }.configureEach { enabled = false }
