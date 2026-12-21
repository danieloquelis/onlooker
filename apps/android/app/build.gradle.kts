import java.util.Properties

plugins {
    alias(libs.plugins.android.application)
    alias(libs.plugins.kotlin.android)
    alias(libs.plugins.kotlin.compose)
}

// Windows: a long path to the repository breaks the native build. Then set
// onlooker.cxxDir in local.properties to a short folder for its files.
val cxxDir: String? = rootProject.file("local.properties").takeIf { it.exists() }
    ?.let { file -> Properties().apply { file.inputStream().use(::load) } }
    ?.getProperty("onlooker.cxxDir")

android {
    namespace = "dev.onlooker.app"
    compileSdk = 36
    buildToolsVersion = "36.0.0"
    // r27c, the NDK the core is built with for the Quest.
    ndkVersion = "27.2.12479018"

    defaultConfig {
        applicationId = "dev.onlooker.app"
        minSdk = 29
        targetSdk = 36
        versionCode = 1
        versionName = "0.1"

        ndk {
            abiFilters += "arm64-v8a"
        }
        externalNativeBuild {
            cmake {
                // Android 15 and later run on 16 KB pages too; NDK r27 aligns for them only when asked.
                arguments += listOf("-DANDROID_STL=c++_static", "-DANDROID_SUPPORT_FLEXIBLE_PAGE_SIZES=ON")
            }
        }
    }

    externalNativeBuild {
        cmake {
            path = file("src/main/cpp/CMakeLists.txt")
            version = "3.22.1"
            cxxDir?.let { buildStagingDirectory = file(it) }
        }
    }

    buildFeatures {
        compose = true
    }

    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }
}

kotlin {
    jvmToolchain(17)
}

dependencies {
    implementation(platform(libs.androidx.compose.bom))
    implementation(libs.androidx.activity.compose)
    implementation(libs.androidx.compose.material3)
    implementation(libs.androidx.compose.ui)
    implementation(libs.arcore)
    implementation(libs.zxing.core)
    implementation(libs.media3.muxer)
    // The people masks (picture/PersonSegmenter.kt).
    implementation(libs.mediapipe.tasks.vision)
    testImplementation(libs.junit)
}
