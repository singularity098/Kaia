# Called from native code
-keep class io.github.singularity098.kaia.engine.Native { *; }
-keep class com.rmsl.juce.** { *; }
-keepclasseswithmembernames class * { native <methods>; }
