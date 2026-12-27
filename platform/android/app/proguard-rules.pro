# The engine and SDL call these classes by name from C, so their names and members stay.
-keep,includedescriptorclasses class org.libsdl.app.** { *; }
# Lines of a Java crash stay readable.
-keepattributes SourceFile,LineNumberTable
