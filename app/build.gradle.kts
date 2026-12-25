plugins {
    id("com.android.application")
    id("org.jetbrains.kotlin.android")
}

val editionDir = rootProject.file("editions/open")
val editionDirCmake = editionDir.absolutePath.replace("\\", "/")

android {
    namespace = "com.vdl.kong520"
    compileSdk = 35
    ndkVersion = "26.1.10909125"

    defaultConfig {
        applicationId = "com.vdl.kong520"
        minSdk = 28
        targetSdk = 35
        versionCode = 1
        versionName = "4.2.1"
        ndk { abiFilters += "arm64-v8a" }
        externalNativeBuild {
            cmake {
                arguments += listOf(
                    "-DANDROID_STL=c++_static",
                    "-DINFINITE_EDITION_DIR=$editionDirCmake"
                )
            }
        }
    }

    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_11
        targetCompatibility = JavaVersion.VERSION_11
    }
    externalNativeBuild {
        cmake {
            path = file("src/main/cpp/CMakeLists.txt")
            version = "3.22.1"
        }
    }
    packaging { jniLibs.useLegacyPackaging = true }
    sourceSets.getByName("main").apply {
        java.srcDir(rootProject.file("third_party/xcrash/java"))
        java.srcDir(editionDir.resolve("kotlin"))
        assets.srcDir(editionDir.resolve("assets"))
    }
}

kotlin {
    compilerOptions {
        jvmTarget.set(org.jetbrains.kotlin.gradle.dsl.JvmTarget.JVM_11)
    }
}

dependencies {
    compileOnly("de.robv.android.xposed:api:82")
}
