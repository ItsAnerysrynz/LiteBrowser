plugins {
    id("com.android.application")
    id("org.jetbrains.kotlin.android")
    id("org.jetbrains.kotlin.plugin.compose")
}
kotlin {
    jvmToolchain(21)
}
android {
    namespace = "id.litebrowser"
    compileSdk = 36
    defaultConfig {
        applicationId = "id.litebrowser"
        minSdk = 23
        targetSdk = 36
        versionCode = 10000
        versionName = "0.1.0"
        externalNativeBuild {
            cmake {
                cppFlags += "-std=c11"
                arguments("-DLITE_WITH_QUICKJS=ON", "-DLITE_WITH_FREETYPE=ON")
            }
        }
    }
    buildFeatures { compose = true }
    externalNativeBuild { cmake { path = file("src/main/cpp/CMakeLists.txt") } }
}
dependencies {
    implementation(platform("androidx.compose:compose-bom:2024.12.01"))
    implementation("androidx.activity:activity-compose:1.10.0")
    implementation("androidx.compose.ui:ui")
    implementation("androidx.compose.ui:ui-tooling-preview")
    implementation("androidx.compose.material3:material3")
    implementation("androidx.compose.material:material-icons-extended")
    implementation("androidx.lifecycle:lifecycle-runtime-ktx:2.8.7")
}
