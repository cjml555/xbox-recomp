import java.io.FileInputStream
import java.util.Properties

plugins {
    id("com.android.application")
    id("org.jetbrains.kotlin.android")
}

android {
    namespace = "com.mcla.recomp"
    compileSdk = 34

    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_11
        targetCompatibility = JavaVersion.VERSION_11
    }

    defaultConfig {
        applicationId = "com.mcla.recomp"
        minSdk = 24
        targetSdk = 34
        versionCode = 1
        versionName = "1.0.0"
        ndkVersion = "26.1.10909125"
        // Native library integration
        ndk {
            abiFilters.add("arm64-v8a")
        }
        externalNativeBuild {
            cmake {
                // The C++ standard is owned by jni/CMakeLists.txt (CMAKE_CXX_STANDARD 23).
                // Do not pass -std here: AGP would prepend it to every target and
                // fight the CMake setting (C++20 vs C++23).
                cppFlags.add("-fno-strict-aliasing")
                cppFlags.add("-fPIC")
                cppFlags.add("-O2")
                arguments.add("-DANDROID_PLATFORM=24")
                arguments.add("-DANDROID_ABI=arm64-v8a")
                arguments.add("-DANDROID_STL=c++_shared")
            }
        }
    }

    // Firma release: keystore + contraseñas en m3-android/key.properties (fuera de git).
    val keyProperties = Properties()
    val keyPropertiesFile = rootProject.file("key.properties")
    if (keyPropertiesFile.exists()) {
        keyProperties.load(FileInputStream(keyPropertiesFile))
    }
    signingConfigs {
        create("release") {
            storeFile = file(keyProperties.getProperty("storeFile", "/home/jhon/keystores/mcla-release.jks"))
            storePassword = keyProperties.getProperty("storePassword", "")
            keyAlias = keyProperties.getProperty("keyAlias", "mcla")
            keyPassword = keyProperties.getProperty("keyPassword", "")
        }
    }

    buildTypes {
        release {
            // Firma release: keystore local + m3-android/key.properties (fuera de git).
            isMinifyEnabled = false
            isShrinkResources = false
            proguardFiles(getDefaultProguardFile("proguard-android-optimize.txt"), "proguard-rules.pro")
            signingConfig = signingConfigs.getByName("release")
        }
        debug {
            isMinifyEnabled = false
            isShrinkResources = false
            isDebuggable = true
        }
    }

    externalNativeBuild {
        cmake {
            path = file("jni/CMakeLists.txt")
            version = "3.22.1"
        }
    }

    // Package options
    packaging {
        jniLibs {
            useLegacyPackaging = true
        }
        // Exclude the AOSP libc++_shared that ships with the NDK; we bundle
        // our own copy built against the same STL.
        pickFirsts += "lib/arm64-v8a/libc++_shared.so"
    }

    // For native debugging
    buildFeatures {
    }
}

dependencies {
    implementation("androidx.core:core-ktx:1.12.0")
    implementation("androidx.appcompat:appcompat:1.6.1")
    implementation("com.google.android.material:material:1.11.0")
    implementation("androidx.constraintlayout:constraintlayout:2.1.4")
    // For testing
    testImplementation("junit:junit:4.13.2")
    androidTestImplementation("androidx.test.ext:junit:1.1.5")
    androidTestImplementation("androidx.test.espresso:espresso-core:3.5.1")
}