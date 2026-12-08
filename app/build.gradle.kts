import com.android.build.api.dsl.AaptOptions
import com.android.build.api.dsl.AndroidResources

plugins {
    alias(libs.plugins.android.application)
    alias(libs.plugins.kotlin.android)
}

val enableVulkanValidation = providers.gradleProperty("zenithvkVulkanValidation").orNull == "true"
val enableGpuTiming = providers.gradleProperty("zenithvkGpuTiming").orNull == "true"
val maxSamples = providers.gradleProperty("zenithvkMaxSamples").getOrElse("64")
val sampleShading = providers.gradleProperty("zenithvkSampleShading").getOrElse("true").toBooleanStrict()
val enableBenchmark = providers.gradleProperty("zenithvkBenchmark").orNull == "true"
val swapchainImages = providers.gradleProperty("zenithvkSwapchainImages").getOrElse("0")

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
                    arguments += "-DZENITHVK_MAX_SAMPLES=$maxSamples"
                    arguments += "-DZENITHVK_SAMPLE_SHADING=${if (sampleShading) "ON" else "OFF"}"
                    arguments += "-DZENITHVK_BENCHMARK=${if (enableBenchmark) "ON" else "OFF"}"
                    arguments += "-DZENITHVK_SWAPCHAIN_IMAGES=$swapchainImages"
                }
            }
        }

        release {
            externalNativeBuild {
                cmake {
                    arguments += "-DZENITHVK_ENABLE_VULKAN_VALIDATION=OFF"
                    arguments += "-DZENITHVK_GPU_TIMING=${if (enableGpuTiming) "ON" else "OFF"}"
                    arguments += "-DZENITHVK_MAX_SAMPLES=64"
                    arguments += "-DZENITHVK_SAMPLE_SHADING=ON"
                    arguments += "-DZENITHVK_BENCHMARK=${if (enableBenchmark) "ON" else "OFF"}"
                    arguments += "-DZENITHVK_SWAPCHAIN_IMAGES=$swapchainImages"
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
        viewBinding = true
    }
}

dependencies {
    implementation(libs.androidx.core.ktx)
    implementation(libs.filament)
    implementation(libs.filament.utils)
    implementation(libs.androidx.appcompat)
    implementation(libs.material)
    implementation(libs.androidx.constraintlayout)
    implementation(libs.androidx.navigation.fragment.ktx)
    implementation(libs.androidx.navigation.ui.ktx)
    implementation(libs.firebase.crashlytics.buildtools)
    implementation(libs.google.material)
    testImplementation(libs.junit)
    androidTestImplementation(libs.androidx.junit)
    androidTestImplementation(libs.androidx.espresso.core)
}
