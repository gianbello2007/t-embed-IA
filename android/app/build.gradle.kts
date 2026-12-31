import org.jetbrains.kotlin.gradle.dsl.JvmTarget

plugins {
    id("com.android.application")
    id("org.jetbrains.kotlin.android")
    id("org.jetbrains.kotlin.plugin.compose")
}

// The key that signs what people install: a new version only installs over
// the old one with the same key.  It lives in the secrets of the repository
// (.github/workflows/android.yml); without it, the build uses the debug key.
val signingFile = providers.environmentVariable("TEMBED_KEYSTORE").orNull?.takeIf { it.isNotEmpty() }

android {
    namespace = "io.github.gianbello2007.tembed"
    compileSdk = 36

    defaultConfig {
        applicationId = "io.github.gianbello2007.tembed"
        minSdk = 29
        targetSdk = 36
        versionCode = providers.environmentVariable("TEMBED_VERSION_CODE").orElse("1").get().toInt()
        versionName = "1.0.0"
    }

    signingConfigs {
        if (signingFile != null) {
            create("release") {
                storeFile = file(signingFile)
                storePassword = System.getenv("TEMBED_KEYSTORE_PASSWORD")
                keyAlias = System.getenv("TEMBED_KEY_ALIAS")
                keyPassword = System.getenv("TEMBED_KEYSTORE_PASSWORD")
            }
        }
    }

    androidResources { localeFilters += "pt-rBR" }

    buildTypes {
        debug { applicationIdSuffix = ".teste" }
        release {
            isMinifyEnabled = true
            isShrinkResources = true
            proguardFiles(getDefaultProguardFile("proguard-android-optimize.txt"), "proguard.pro")
            signingConfig = signingConfigs.getByName(if (signingFile != null) "release" else "debug")
        }
    }

    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }

    buildFeatures {
        compose = true
        buildConfig = true
    }

    // Which libraries are inside goes encrypted to Google otherwise.
    dependenciesInfo {
        includeInApk = false
        includeInBundle = false
    }

    lint { disable += setOf("GradleDependency", "NewerVersionAvailable", "AndroidGradlePluginVersion", "OldTargetApi") }
}

kotlin { compilerOptions { jvmTarget.set(JvmTarget.JVM_17) } }

dependencies {
    implementation(project(":protocol"))
    implementation(libs.coroutines.android)
    implementation(platform(libs.compose.bom))
    implementation(libs.compose.ui)
    implementation(libs.compose.material3)
    implementation(libs.activity.compose)
    implementation(libs.core.ktx)
    implementation(libs.lifecycle.compose)
    implementation(libs.lifecycle.process)
}
