Prism 0.18.4: speech through the screen readers.

- include: the release's headers for C and C++.
- windows-x64: prism.dll and prism.lib, for Windows on a 64-bit Intel or AMD processor.
- LICENSES and NOTICE: the licences of Prism and of the libraries in it. The build puts them beside the program.

The files are the release's own, unchanged. In its zips the ready-made library is in dynamic\release\bin and
dynamic\release\lib. Prism is under the Mozilla Public License 2.0. Its source code is at
https://github.com/ethindp/prism.

Where it is from: https://github.com/ethindp/prism/releases/tag/v0.18.4, file prism-windows-x64.zip.

For Windows on an ARM processor and for Linux, the build still downloads Prism by itself.

To update it: replace the files with the ones in the new zip, and change the version and the checksums in
CMakeLists.txt at the top of the project.
