plugins {
    id("com.android.application")
    id("org.jetbrains.kotlin.android")
}

android {
    namespace = "com.horeyeus.udpchat"
    compileSdk = 35

    defaultConfig {
        applicationId = "com.horeyeus.udpchat"
        minSdk = 26
        targetSdk = 35
        versionCode = 3
        versionName = "1.2.0"
    }

    // Same release key as the HEYES browser (build_android.sh reads the passwords from ~/.horeyeus/keys/release.env).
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

    // The Go helper is an executable, shipped as a "library" so Android installs it executable.
    packaging {
        jniLibs { useLegacyPackaging = true }
    }

    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }
    kotlinOptions { jvmTarget = "17" }
    dependenciesInfo {
        includeInApk = false  // F-Droid: no Google-encrypted dependency blob
        includeInBundle = false
    }
}

dependencies {
    testImplementation("junit:junit:4.13.2")
}
