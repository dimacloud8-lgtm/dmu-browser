import java.io.File

plugins {
    id("com.android.application")
    id("org.jetbrains.kotlin.android")
    id("org.jetbrains.kotlin.plugin.compose")
}

// Версія береться з файлу VERSION у корені репозиторію (спільна з десктопною збіркою).
val dmuVersion: String = File(rootDir.parentFile, "VERSION").takeIf { it.isFile }?.readText()?.trim() ?: "0.0.0"
val dmuVersionCode: Int = dmuVersion.split('.').let { p ->
    (p.getOrNull(0)?.toIntOrNull() ?: 0) * 1_000_000 + (p.getOrNull(1)?.toIntOrNull() ?: 0) * 1_000 + (p.getOrNull(2)?.toIntOrNull() ?: 0)
}.coerceAtLeast(1) * 10 + (System.getenv("GITHUB_RUN_NUMBER")?.toIntOrNull() ?: 0).coerceIn(0, 9)

android {
    namespace = "com.dmmstudio.dmu"
    compileSdk = 35

    defaultConfig {
        applicationId = "com.dmmstudio.dmu"
        minSdk = 26
        targetSdk = 35
        versionCode = dmuVersionCode
        versionName = dmuVersion
        // Лише ресурси uk/en: менший APK.
        resourceConfigurations += listOf("uk", "en")
    }

    signingConfigs {
        // Підпис релізу береться зі змінних середовища (GitHub Secrets); без них — debug-ключ для sideload.
        val keystore = System.getenv("DMU_KEYSTORE_FILE")
        if (!keystore.isNullOrBlank() && File(keystore).isFile) {
            create("release") {
                storeFile = File(keystore)
                storePassword = System.getenv("DMU_KEYSTORE_PASSWORD")
                keyAlias = System.getenv("DMU_KEY_ALIAS")
                keyPassword = System.getenv("DMU_KEY_PASSWORD")
            }
        }
    }

    buildTypes {
        release {
            isMinifyEnabled = true
            isShrinkResources = true
            proguardFiles(getDefaultProguardFile("proguard-android-optimize.txt"), "proguard-rules.pro")
            signingConfig = signingConfigs.findByName("release") ?: signingConfigs.getByName("debug")
        }
        debug {
            applicationIdSuffix = ".debug"
            versionNameSuffix = "-debug"
        }
    }

    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }
    kotlinOptions { jvmTarget = "17" }

    buildFeatures {
        compose = true
        buildConfig = true
    }

    packaging { resources.excludes += "/META-INF/{AL2.0,LGPL2.1}" }

    lint { abortOnError = false }

    testOptions { unitTests.isReturnDefaultValues = true }
}

dependencies {
    implementation("androidx.core:core-ktx:1.15.0")
    implementation("androidx.activity:activity-compose:1.9.3")
    implementation("androidx.lifecycle:lifecycle-viewmodel-compose:2.8.7")
    implementation("androidx.lifecycle:lifecycle-runtime-compose:2.8.7")
    implementation(platform("androidx.compose:compose-bom:2024.10.01"))
    implementation("androidx.compose.ui:ui")
    implementation("androidx.compose.foundation:foundation")
    implementation("androidx.compose.material3:material3")
    implementation("androidx.webkit:webkit:1.12.1")
    implementation("org.jetbrains.kotlinx:kotlinx-coroutines-android:1.9.0")
    implementation("androidx.biometric:biometric:1.1.0")
    implementation("androidx.fragment:fragment-ktx:1.8.5")
    implementation("com.google.zxing:core:3.5.3")
    implementation("androidx.camera:camera-core:1.4.1")
    implementation("androidx.camera:camera-camera2:1.4.1")
    implementation("androidx.camera:camera-lifecycle:1.4.1")
    implementation("androidx.camera:camera-view:1.4.1")

    testImplementation("junit:junit:4.13.2")
}
