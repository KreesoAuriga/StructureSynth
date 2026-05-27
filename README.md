This version of the Structure Synth codebase has been updated to build in Visual Studio 2022.
The 4.8.7 version of the Qt framework can be downloaded from https://download.qt.io/archive/qt/4.8/4.8.7/
`qt-opensource-windows-x86-vs2010-4.8.7.exe` is the file for use on Windows systems.

The Qt dlls used are prebuilt for Visual Studio 2010, and usage in Visual Studio 2022 is technically unsupported. If odd heap corruption issues occur this is a possible cause, though issues are probably unlikely, and the application built from this source works seems to without issue on Windows 10.


Freeglut 2.8.1 from sourceforge also contains freeglut dependencies that work with this codebase. 
`https://sourceforge.net/projects/freeglut/files/freeglut/2.8.1/freeglut-2.8.1.tar.gz/download`

An environment variable `FREEGLUT281DIR` must be set with the path the root folder of this archive (the `lib` and `include` folders being at this path).