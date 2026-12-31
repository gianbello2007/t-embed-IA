buildscript {
    repositories {
        google()
        mavenCentral()
    }
    dependencies {
        classpath(libs.plugin.kotlin)
        if (!providers.gradleProperty("onlyProtocol").isPresent) {
            classpath(libs.plugin.android)
            classpath(libs.plugin.compose)
        }
    }
}
