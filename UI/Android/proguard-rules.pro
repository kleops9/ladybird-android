# R8 removes the code of libraries that the app doesn't use, which is most of it.

# The native code finds these by their names.
-keep class org.serenityos.ladybird.** { *; }

# Shorter names would only make stack traces unreadable, as the app's source is public.
-dontobfuscate
-keepattributes SourceFile,LineNumberTable
