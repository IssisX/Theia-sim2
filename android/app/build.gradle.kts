import org.jetbrains.kotlin.gradle.dsl.JvmTarget

plugins {
    alias(libs.plugins.android.application)
    alias(libs.plugins.kotlin.android)
    alias(libs.plugins.kotlin.compose)
    alias(libs.plugins.ksp)
}

android {
    namespace = "com.issisx.theia"
    compileSdk = 36
    ndkVersion = "30.0.16248370"

    defaultConfig {
        applicationId = "com.issisx.theiaimpact3d"
        minSdk = 33
        targetSdk = 36
        // Counts up with every workflow run: Android refuses to put an older build over a newer one.
        versionCode = providers.environmentVariable("GITHUB_RUN_NUMBER").getOrElse("1").toInt()
        // With the commit, so that a report says which build it comes from.
        versionName = "1.0 " + providers.environmentVariable("GITHUB_SHA").getOrElse("local").take(7)
        // Phones need only arm64-v8a. For an emulator on a PC, build with -Pabis=x86_64.
        ndk { abiFilters += providers.gradleProperty("abis").getOrElse("arm64-v8a").split(",") }
        externalNativeBuild {
            // The solver is unusable without optimization, so debug builds get it too.
            cmake { arguments += "-DCMAKE_BUILD_TYPE=RelWithDebInfo" }
        }
    }

    buildTypes {
        release {
            // Unsigned, so that nobody installs a build whose key the next one does not have: tools/sign_apk.py signs
            // what is handed out. -Psign=debug takes this machine's own key, for an app that is only ever built here.
            if (providers.gradleProperty("sign").orNull == "debug") signingConfig = signingConfigs.getByName("debug")
            isMinifyEnabled = true
            isShrinkResources = true
            proguardFiles(getDefaultProguardFile("proguard-android-optimize.txt"), "proguard-rules.pro")
        }
    }

    externalNativeBuild {
        cmake {
            path = file("src/main/cpp/CMakeLists.txt")
            version = "3.31.5+"
        }
    }

    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }

    // lintDebug checks the same code, so the release build does not do it again.
    lint { checkReleaseBuilds = false }

    buildFeatures {
        compose = true
        // CMake compiles src/main/shaders into the library; Gradle must not package them again.
        shaders = false
    }
}

kotlin {
    compilerOptions { jvmTarget = JvmTarget.JVM_17 }
}

ksp {
    arg("room.schemaLocation", "$projectDir/schemas")
}

dependencies {
    implementation(platform(libs.compose.bom))
    implementation(libs.compose.foundation)
    implementation(libs.compose.ui)
    implementation(libs.compose.animation)
    implementation(libs.activity.compose)
    implementation(libs.lifecycle.runtime.compose)
    implementation(libs.lifecycle.viewmodel.compose)
    implementation(libs.window)
    implementation(libs.room.runtime)
    implementation(libs.room.ktx)
    ksp(libs.room.compiler)
    implementation(libs.datastore.preferences)
    implementation(libs.coroutines.android)
    testImplementation(libs.junit)
}
