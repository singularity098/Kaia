import java.util.Properties

plugins {
    id("com.android.application")
    id("org.jetbrains.kotlin.android")
    id("org.jetbrains.kotlin.plugin.compose")
    id("io.github.takahirom.roborazzi")
}

// The version comes from the desktop project (CMakeLists.txt), so every platform's packages agree.
// CI passes -PkaiaVersion=<tag or version-commit> for the file name.
val projectVersion: String = Regex("""project\(Kaia VERSION ([0-9.]+)""")
    .find(rootProject.file("../CMakeLists.txt").readText())?.groupValues?.get(1) ?: "1.0.0"
val kaiaVersion: String = (findProperty("kaiaVersion") as String?) ?: projectVersion
val versionParts = projectVersion.split(".").map { it.toIntOrNull() ?: 0 } + listOf(0, 0, 0)
// Must only grow, or Android refuses the update: CI builds use the workflow's run number (above every
// local build), local builds the version (1.2.3 -> 10203).
val kaiaVersionCode: Int = (findProperty("kaiaBuildNumber") as String?)?.toIntOrNull()?.let { 10_000_000 + it }
    ?: (versionParts[0] * 10_000 + versionParts[1] * 100 + versionParts[2])

// Release signing: CI decodes the ANDROID_KEYSTORE_BASE64 secret to a file and passes its path in
// ANDROID_KEYSTORE_PATH, with ANDROID_KEYSTORE_PASSWORD, ANDROID_KEY_ALIAS and ANDROID_KEY_PASSWORD.
// Local release builds without them are signed with the debug key.
val keystorePath: String? = System.getenv("ANDROID_KEYSTORE_PATH")?.takeIf { it.isNotBlank() && file(it).exists() }

// Local builds can limit the ABIs: -PkaiaAbis=arm64-v8a
val abis: List<String> = ((findProperty("kaiaAbis") as String?) ?: "arm64-v8a,armeabi-v7a,x86_64")
    .split(",").map { it.trim() }.filter { it.isNotEmpty() }

// The architecture part of the APK's name: the ABI when one is built, else "universal".
val apkArch: String = abis.singleOrNull()?.let {
    mapOf("arm64-v8a" to "arm64", "armeabi-v7a" to "armv7").getOrDefault(it, it)
} ?: "universal"

android {
    namespace = "io.github.singularity098.kaia"
    compileSdk = 35
    ndkVersion = "27.2.12479018"

    defaultConfig {
        applicationId = "io.github.singularity098.kaia"
        minSdk = 29          // AMidi (native MIDI out) and AAudio
        targetSdk = 35
        versionCode = kaiaVersionCode
        versionName = kaiaVersion
        // What About says: CI's build number (APP_BUILD) and channel (APP_CHANNEL), or a local build.
        val appBuild = System.getenv("APP_BUILD")
        val devSuffix = if (System.getenv("APP_CHANNEL") == "dev") " · Dev" else ""
        val versionLine = "Version $projectVersion · " + if (appBuild.isNullOrEmpty()) "Local build" else "Build $appBuild$devSuffix"
        buildConfigField("String", "VERSION_LINE", "\"$versionLine\"")

        ndk { abiFilters += abis }
        externalNativeBuild {
            cmake {
                arguments += listOf("-DANDROID_STL=c++_shared", "-DANDROID_SUPPORT_FLEXIBLE_PAGE_SIZES=ON")
                (findProperty("kaiaJuceDir") as String?)?.let { arguments += "-DKAIA_JUCE_DIR=$it" }
            }
        }
    }

    signingConfigs {
        if (keystorePath != null) {
            create("release") {
                storeFile = file(keystorePath)
                storePassword = System.getenv("ANDROID_KEYSTORE_PASSWORD")
                keyAlias = System.getenv("ANDROID_KEY_ALIAS")
                keyPassword = System.getenv("ANDROID_KEY_PASSWORD")
            }
        }
    }

    buildTypes {
        release {
            isMinifyEnabled = true
            isShrinkResources = true
            proguardFiles(getDefaultProguardFile("proguard-android-optimize.txt"), "proguard-rules.pro")
            signingConfig = if (keystorePath != null) signingConfigs.getByName("release")
                            else signingConfigs.getByName("debug")
        }
        debug {
            applicationIdSuffix = ".debug"
        }
    }

    externalNativeBuild {
        cmake {
            path = file("src/main/cpp/CMakeLists.txt")
            version = "3.22.1"
        }
    }

    buildFeatures {
        compose = true
        prefab = true
        buildConfig = true
    }

    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }
    kotlinOptions { jvmTarget = "17" }

    packaging {
        jniLibs { useLegacyPackaging = false }
    }

    // JVM tests (Robolectric + Roborazzi) load a Linux build of libkaia: build it with
    // app/src/test/cpp/CMakeLists.txt and pass its folder as -PkaiaHostLibDir=<dir> (see android/README.md).
    // Without it the tests are skipped.
    testOptions {
        unitTests {
            isIncludeAndroidResources = true
            all { test ->
                (findProperty("kaiaHostLibDir") as String?)?.let {
                    test.systemProperty("java.library.path", it)
                    test.systemProperty("kaia.hostLib", it)
                }
                test.systemProperty("kaia.root", rootProject.file("..").absolutePath)
                // e.g. Google's Maven Central mirror when Maven Central rate-limits the Android jars
                (findProperty("robolectricRepo") as String?)?.let { test.systemProperty("robolectric.dependency.repo.url", it) }
                test.maxHeapSize = "3g"
                test.forkEvery = 1      // libkaia can load into one classloader per JVM; Robolectric makes one per device config
            }
        }
    }
}

// Kaia-<version>-android-<architecture>.apk (packages are named <App>-<version>-<platform>-<architecture>)
@Suppress("DEPRECATION")
android.applicationVariants.all {
    val variant = this
    outputs.all {
        val suffix = if (variant.buildType.name == "release") "" else "-${variant.buildType.name}"
        (this as com.android.build.gradle.internal.api.BaseVariantOutputImpl).outputFileName =
            "Kaia-${variant.versionName}-android-$apkArch$suffix.apk"
    }
}

dependencies {
    val composeBom = platform("androidx.compose:compose-bom:2025.05.00")
    implementation(composeBom)
    implementation("androidx.compose.ui:ui")
    implementation("androidx.compose.foundation:foundation")
    implementation("androidx.compose.material3:material3")
    implementation("androidx.compose.material:material-icons-extended")
    implementation("androidx.activity:activity-compose:1.10.1")
    implementation("androidx.core:core-ktx:1.16.0")
    implementation("androidx.lifecycle:lifecycle-runtime-compose:2.9.0")
    implementation("com.google.oboe:oboe:1.9.3")
    debugImplementation("androidx.compose.ui:ui-tooling")
    implementation("androidx.compose.ui:ui-tooling-preview")

    testImplementation("junit:junit:4.13.2")
    testImplementation("org.robolectric:robolectric:4.14.1")
    testImplementation("androidx.test.ext:junit:1.2.1")
    testImplementation("androidx.compose.ui:ui-test-junit4")
    testImplementation("io.github.takahirom.roborazzi:roborazzi:1.43.0")
    testImplementation("io.github.takahirom.roborazzi:roborazzi-compose:1.43.0")
    debugImplementation("androidx.compose.ui:ui-test-manifest")
}
