import org.jetbrains.kotlin.gradle.dsl.JvmTarget

plugins {
    id("com.android.application")
    id("org.jetbrains.kotlin.android")
    id("org.jetbrains.kotlin.plugin.compose")
}

android {
    namespace = "com.gabrielnunes.vocal"
    compileSdk = 35

    defaultConfig {
        applicationId = "com.gabrielnunes.vocal"
        minSdk = 26
        targetSdk = 35
        versionCode = 1
        versionName = "0.1"
    }

    // A mesma chave fixa do Piano MIDI: cada APK instala por cima do anterior.
    signingConfigs {
        create("shared") {
            storeFile = file("../../app/piano.keystore")
            storePassword = "pianomidi"
            keyAlias = "piano"
            keyPassword = "pianomidi"
        }
    }
    buildTypes {
        release { isMinifyEnabled = false; signingConfig = signingConfigs.getByName("shared") }
        debug { signingConfig = signingConfigs.getByName("shared") }
    }

    sourceSets["main"].java.srcDirs("src/main/java", "../comum/src")
    buildFeatures { compose = true }
    compileOptions { sourceCompatibility = JavaVersion.VERSION_17; targetCompatibility = JavaVersion.VERSION_17 }
}

kotlin { compilerOptions { jvmTarget.set(JvmTarget.JVM_17) } }

dependencies {
    implementation(platform("androidx.compose:compose-bom:2025.05.00"))
    implementation("androidx.compose.material3:material3")
    implementation("androidx.compose.ui:ui")
    implementation("androidx.activity:activity-compose:1.10.1")
    implementation("androidx.core:core-ktx:1.16.0")
}
