import com.android.build.api.dsl.AaptOptions
import com.android.build.api.dsl.AndroidResources

plugins {
    alias(libs.plugins.android.application)
    alias(libs.plugins.kotlin.android)
    id("org.jetbrains.kotlin.plugin.compose") version "2.0.21"
}

val enableVulkanValidation = providers.gradleProperty("zenithvkVulkanValidation").orNull == "true"
val enableGpuTiming = providers.gradleProperty("zenithvkGpuTiming").orNull == "true"
val enableBenchmark = providers.gradleProperty("zenithvkBenchmark").orNull == "true"

android {
    ndkVersion = "30.0.16248370"
    namespace = "com.mcdev.zenithengine"
    compileSdk {
        version = release(36)
    }

    defaultConfig {
        applicationId = "com.mcdev.zenithengine"
        minSdk = 24
        targetSdk = 36
        versionCode = 1
        versionName = "1.0"

        testInstrumentationRunner = "androidx.test.runner.AndroidJUnitRunner"

        ndk {
            abiFilters += listOf("armeabi-v7a", "arm64-v8a")
        }
    }

    buildTypes {
        getByName("debug") {
            externalNativeBuild {
                cmake {
                    val validationOption = if (enableVulkanValidation) "ON" else "OFF"
                    arguments += "-DZENITHVK_ENABLE_VULKAN_VALIDATION=$validationOption"
                    arguments += "-DZENITHVK_GPU_TIMING=${if (enableGpuTiming) "ON" else "OFF"}"
                    arguments += "-DZENITHVK_BENCHMARK=${if (enableBenchmark) "ON" else "OFF"}"
                }
            }
        }

        release {
            externalNativeBuild {
                cmake {
                    arguments += "-DZENITHVK_ENABLE_VULKAN_VALIDATION=OFF"
                    arguments += "-DZENITHVK_GPU_TIMING=${if (enableGpuTiming) "ON" else "OFF"}"
                    arguments += "-DZENITHVK_BENCHMARK=${if (enableBenchmark) "ON" else "OFF"}"
                }
            }
            isMinifyEnabled = false
            proguardFiles(
                getDefaultProguardFile("proguard-android-optimize.txt"),
                "proguard-rules.pro"
            )
        }
    }

    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_11
        targetCompatibility = JavaVersion.VERSION_11
    }

    aaptOptions {
        noCompress += "spv"
    }

    androidResources
    kotlinOptions {
        jvmTarget = "11"
    }

    externalNativeBuild {
        cmake {
            path = file("src/main/cpp/CMakeLists.txt")
            version = "4.1.2"
        }
    }

    buildFeatures {
        // The editor indicates the installed variant; AGP 8 disables generation by default.
        buildConfig = true
        compose = true
    }
}

dependencies {
    val composeBom = platform("androidx.compose:compose-bom:2024.09.00")
    implementation(composeBom)
    implementation("androidx.compose.ui:ui")
    implementation("androidx.compose.foundation:foundation")
    implementation("androidx.compose.material3:material3")
    implementation("androidx.compose.material:material-icons-core")
    implementation("androidx.compose.ui:ui-tooling-preview")
    debugImplementation("androidx.compose.ui:ui-tooling")
    implementation(libs.androidx.core.ktx)
    implementation(libs.androidx.lifecycle.viewmodel.compose)
    implementation(libs.androidx.lifecycle.runtime.compose)
    implementation(libs.androidx.activity.compose)
    implementation(libs.androidx.activity.ktx)
    testImplementation(libs.junit)
    androidTestImplementation(libs.androidx.junit)
    androidTestImplementation(libs.androidx.espresso.core)
}
