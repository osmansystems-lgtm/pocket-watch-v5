plugins {
    id("com.android.application")
    id("org.jetbrains.kotlin.android")
}

android {
    namespace = "com.notifywatch.companion"
    compileSdk = 35

    defaultConfig {
        applicationId = "com.notifywatch.companion"
        minSdk = 26
        targetSdk = 35
        versionCode = 9
        versionName = "0.6.0"
    }

    buildTypes {
        release {
            isMinifyEnabled = false
        }
    }
    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }
    kotlinOptions {
        jvmTarget = "17"
    }
}

// No extra libraries: only the Android framework and the Kotlin standard library.
